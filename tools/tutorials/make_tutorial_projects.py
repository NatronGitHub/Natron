#!/usr/bin/env python3
"""Find the tutorial project generators, run them under NatronRenderer, check and zip their projects.

Every tutorial comes with a project that the reader downloads: a zip file holding the .ntp files
(a start and an end state, or one) and the assets that the generator makes, with every path
relative to the project. A generator is a Python script, make_<name>.py, kept in git next to its
tutorial, which builds the project under NatronRenderer, headless. This script runs them:

    make_tutorial_projects.py find ROOT...
    make_tutorial_projects.py run --renderer NATRONRENDERER --out DIR [--forbid PATH]... ROOT...

find prints the generators found in the ROOT folders (a Natron or plug-in repository checkout): the
files make_*.py whose path, below ROOT, has "tutorial" in it (any case), outside hidden folders and
nested repositories (submodules). Give a folder that holds only tutorials and their sources, not
Natron's whole checkout (whose tools/tutorials/ would match): Natron's Documentation/, or a plug-in
repository.

run runs each generator, in sorted order, as

    NatronRenderer -t <generator> </dev/null

in a new empty folder, its output folder (a generator saves its files in the current folder), with a
new home and cache folder, and with SOURCE_DATE_EPOCH set, so that NatronRenderer saves the same
project file for the same project (https://reproducible-builds.org/specs/source-date-epoch/): the
value of SOURCE_DATE_EPOCH if it is set, else the time of the last commit that changed the generator
(git log -1 --format=%ct -- <generator>), or of the HEAD of its checkout if the generator is not
committed yet; a ROOT that is not in a git checkout then needs SOURCE_DATE_EPOCH (a SOURCE_DATE_EPOCH
that is not a number of seconds up to 2107-12-31 23:59:58 UTC is an error, and no generator runs). The
same generator, with the same helper and input files, and the same NatronRenderer build then give the
same zip files, after other commits too. A new build of Natron gives new ones: a project saves the
commit, branch and OS of the build. The time needs the history of the checkout: in a shallow clone, the
last commit of a file may be the one where the history was cut. What the generator leaves in its output
folder is what is published:
- the zip files it writes, each one the download of a tutorial (<tutorial>.zip);
- or, if it writes no zip file, its whole output folder, zipped as <name>.zip (make_<name>.py), in
  sorted order, every entry dated SOURCE_DATE_EPOCH, with fixed permissions, so that the same files
  give the same zip file. A generator that writes its own zip files makes them
  reproducible itself (it gets SOURCE_DATE_EPOCH).
Each zip file must hold at least one .ntp, and pass check_tutorial_project.py (no absolute path,
in particular none of the output folder, the home folder, the generator's folder or the folders of
NatronRenderer; it loads under NatronRenderer once extracted elsewhere). The zip files that pass go
to DIR, with DIR/tutorials.txt, one "<zip file> <generator>" line each (the generator's path
relative to its ROOT, after the ROOT's folder name), and the output of each generator goes to
DIR/logs/. Two generators that write zip files of the same name are an error, and so are a zip file
name that is not letters, digits, ".", "_" and "-" (it becomes a release asset name and a download
URL) and finding no generator at all (a broken checkout). The exit status is
0 if every generator passed, 1 otherwise (the zip files of those that passed are still in DIR).
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
import time
import zipfile
from typing import Sequence

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_tutorial_project  # noqa: E402  # pyright: ignore[reportMissingImports]  (next to this file, on sys.path above)

# The first line of the docstring, for --help (__doc__ may be None, as under python -OO).
DESCRIPTION = "Find the tutorial project generators, run them under NatronRenderer, check and zip their projects."

# The earliest and the last dates that a zip file entry can hold (MS-DOS dates, in even seconds).
ZIP_EPOCH = 315532800  # 1980-01-01 00:00:00 UTC
ZIP_LAST = 4354819198  # 2107-12-31 23:59:58 UTC
# The seconds that a generator may take.
GENERATOR_TIMEOUT = 1800
# The names of the zip files: release asset names and download URLs, which the publish scripts split on spaces.
ZIP_NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]*\.zip")


def find_generators(root: str) -> list[str]:
    """Finds the tutorial project generators of a repository checkout.

    Args:
        root: The checkout.

    Returns:
        The paths of the make_*.py files whose path below root has "tutorial" in it, sorted; hidden
        folders and nested repositories (folders with a .git) are not searched.
    """
    found = []
    for folder, subfolders, files in os.walk(root):
        subfolders[:] = sorted(d for d in subfolders if not d.startswith(".")
                               and not os.path.exists(os.path.join(folder, d, ".git")))
        for name in files:
            path = os.path.join(folder, name)
            if (name.startswith("make_") and name.endswith(".py")
                    and "tutorial" in os.path.relpath(path, root).lower()):
                found.append(path)
    return sorted(found)


def environment_epoch() -> int | None:
    """Returns the value of SOURCE_DATE_EPOCH.

    Returns:
        The number of seconds, or None if SOURCE_DATE_EPOCH is not set (or empty).

    Raises:
        ValueError: It is not a number of seconds (ASCII digits), or it is past the last date that a
            zip file entry can hold.
    """
    value = os.environ.get("SOURCE_DATE_EPOCH", "").strip()
    if not value:
        return None
    if not re.fullmatch(r"[0-9]+", value):
        raise ValueError("SOURCE_DATE_EPOCH=%s is not a number of seconds since 1970-01-01 00:00:00 UTC" % value)
    if int(value) > ZIP_LAST:
        raise ValueError("SOURCE_DATE_EPOCH=%s is past 2107-12-31 23:59:58 UTC, the last date of a zip file entry"
                         % value)
    return int(value)


def commit_epoch(generator: str) -> int:
    """Returns the time of the last commit that changed a generator.

    Args:
        generator: The make_*.py file, in a git checkout.

    Returns:
        The commit time, in seconds since 1970-01-01 00:00:00 UTC: that of the checkout's HEAD if no commit
        has the generator, and that of the oldest commit there is if a shallow clone lacks the one that
        changed it.

    Raises:
        ValueError: git gives no commit time (not in a git checkout, or one that git refuses).
    """
    folder, name = os.path.split(os.path.abspath(generator))
    command = ["git", "-C", folder, "log", "-1", "--format=%ct", "HEAD"]
    try:
        for args in (command + ["--", name], command):
            run = subprocess.run(args, stdin=subprocess.DEVNULL, capture_output=True, text=True, check=False)
            if run.returncode != 0 or run.stdout.strip():
                break
    except OSError as e:
        raise ValueError("%s: no git (%s): set SOURCE_DATE_EPOCH" % (generator, e)) from e
    if run.returncode != 0 or not re.fullmatch(r"[0-9]+", run.stdout.strip()):
        raise ValueError("git gives no commit time for %s (%s): set SOURCE_DATE_EPOCH"
                         % (generator, run.stderr.strip()))
    return int(run.stdout.strip())


def write_zip(folder: str, archive: str, epoch: int) -> None:
    """Zips a folder in sorted order, with fixed dates and permissions: the same files give the same zip file.

    Args:
        folder: The folder; its content goes at the top of the zip file.
        archive: The zip file to write (outside the folder).
        epoch: The date of every entry, in seconds since 1970-01-01 00:00:00 UTC (SOURCE_DATE_EPOCH),
            written in UTC, and 1980-01-01 if earlier (environment_epoch() refuses dates past ZIP_LAST).
    """
    date = time.gmtime(max(epoch, ZIP_EPOCH))[:6]
    entries = []
    for top, subfolders, files in os.walk(folder):
        subfolders.sort()
        rel = os.path.relpath(top, folder).replace(os.sep, "/")
        if rel != ".":
            entries.append((rel + "/", None))
        entries.extend(((name if rel == "." else rel + "/" + name), os.path.join(top, name)) for name in files)
    with zipfile.ZipFile(archive, "w") as out:
        for name, path in sorted(entries):
            entry = zipfile.ZipInfo(name, date)
            entry.create_system = 3  # Unix (zipfile's default is 0 on Windows), for the permissions below
            if path is None:
                entry.external_attr = (0o40755 << 16) | 0x10  # a directory, for Unix and for MS-DOS
                out.writestr(entry, b"")
            else:
                entry.compress_type = zipfile.ZIP_DEFLATED
                entry.external_attr = 0o100644 << 16
                with open(path, "rb") as f:
                    out.writestr(entry, f.read())


def tail(path: str, lines: int = 40) -> str:
    """Returns the last lines of a log file, indented.

    Args:
        path: The file.
        lines: The number of lines.

    Returns:
        The lines.
    """
    with open(path, encoding="utf-8", errors="replace") as f:
        return "\n".join("    " + line for line in f.read().splitlines()[-lines:])


def run_generator(renderer: str, generator: str, label: str, work: str, log: str, epoch: int) -> list[str]:
    """Runs a generator in its output folder, under NatronRenderer.

    Args:
        renderer: The NatronRenderer executable.
        generator: The make_*.py file.
        label: Its name in the messages.
        work: The folder for this run: its out/ subfolder is the generator's output folder, home/ its
            home folder.
        log: The file where the output of NatronRenderer goes.
        epoch: Its SOURCE_DATE_EPOCH.

    Returns:
        The problems found (empty if NatronRenderer ran it and exited with status 0).
    """
    out, home = os.path.join(work, "out"), os.path.join(work, "home")
    os.makedirs(out)
    os.makedirs(home)
    env = dict(os.environ, HOME=home, NATRON_DISK_CACHE_PATH=os.path.join(home, "cache"), PYTHONDONTWRITEBYTECODE="1",
               SOURCE_DATE_EPOCH=str(epoch))
    with open(log, "wb") as f:
        try:
            run = subprocess.run([renderer, "-t", os.path.abspath(generator)], cwd=out, env=env,
                                 stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT,
                                 timeout=GENERATOR_TIMEOUT, check=False)
        except subprocess.TimeoutExpired:
            return ["%s did not finish within %d s:\n%s" % (label, GENERATOR_TIMEOUT, tail(log))]
    if run.returncode != 0:
        return ["%s failed (NatronRenderer exit status %d):\n%s" % (label, run.returncode, tail(log))]
    return []


def project_zips(generator: str, out: str, scratch: str, epoch: int) -> list[str]:
    """Returns the zip files that a generator made, zipping its output folder if it made none.

    Args:
        generator: The make_<name>.py file.
        out: Its output folder.
        scratch: A folder for the zip file made here.
        epoch: The date of its entries (SOURCE_DATE_EPOCH).

    Returns:
        The zip files.
    """
    zips = sorted(os.path.join(out, n) for n in os.listdir(out) if n.endswith(".zip"))
    if zips:
        return zips
    name = os.path.basename(generator)[len("make_"):-len(".py")]
    archive = os.path.join(scratch, name + ".zip")
    write_zip(out, archive, epoch)
    return [archive]


def run_all(renderer: str, roots: Sequence[str], dest: str, forbid: Sequence[str]) -> list[str]:
    """Runs every generator of the roots and copies the zip files that pass to dest.

    Args:
        renderer: The NatronRenderer executable.
        roots: The repository checkouts.
        dest: The folder of the zip files, tutorials.txt and logs/.
        forbid: More folders that the projects must not hold.

    Returns:
        The problems found.
    """
    problems = []
    published: dict[str, str] = {}
    logs = os.path.join(dest, "logs")
    os.makedirs(logs, exist_ok=True)
    listing = []
    renderer_dirs = [os.path.dirname(os.path.abspath(renderer)), os.path.dirname(os.path.realpath(renderer))]
    searched = list(roots)
    try:
        fixed_epoch = environment_epoch()
    except ValueError as e:
        # reported once, not once per root, and no generator runs
        problems.append(str(e))
        fixed_epoch, searched = None, []
    with tempfile.TemporaryDirectory(prefix="tutorial-projects.") as scratch:
        n = 0
        for root in searched:
            for generator in find_generators(root):
                n += 1
                try:
                    epoch = fixed_epoch if fixed_epoch is not None else commit_epoch(generator)
                except ValueError as e:
                    problems.append(str(e))
                    continue
                rel = os.path.join(os.path.basename(os.path.abspath(root)), os.path.relpath(generator, root))
                work = os.path.join(scratch, str(n))
                log = os.path.join(logs, "%d-%s.log" % (n, os.path.basename(generator)[:-len(".py")]))
                print("%s: running" % rel, flush=True)
                found = run_generator(renderer, generator, rel, work, log, epoch)
                if not found:
                    zips = project_zips(generator, os.path.join(work, "out"), work, epoch)
                    folders = (list(forbid) + [work, os.path.dirname(os.path.abspath(generator)), os.path.abspath(root),
                                               os.path.abspath(dest), os.getcwd()] + renderer_dirs
                               + os.environ.get("OFX_PLUGIN_PATH", "").split(os.pathsep)
                               + [os.path.dirname(os.environ.get("OCIO", "")), os.path.expanduser("~")])
                    found = ["%s: %s" % (rel, p) for p in check_tutorial_project.check_files(zips, folders, renderer)]
                    for z in zips:
                        name = os.path.basename(z)
                        if not ZIP_NAME.fullmatch(name):
                            found.append("%s: %s is not a valid zip file name (letters, digits, '.', '_' and '-', "
                                         "starting with a letter or a digit)" % (rel, name))
                        if name in published:
                            found.append("%s: %s is also made by %s" % (rel, name, published[name]))
                    if not found:
                        for z in zips:
                            name = os.path.basename(z)
                            published[name] = rel
                            with open(z, "rb") as src, open(os.path.join(dest, name), "wb") as dst:
                                dst.write(src.read())
                            listing.append("%s %s" % (name, rel))
                            print("%s: %s" % (rel, name), flush=True)
                problems += found
        if n == 0 and not problems:
            problems.append("no tutorial project generator in %s" % " ".join(roots))
    with open(os.path.join(dest, "tutorials.txt"), "w", encoding="utf-8") as f:
        f.write("".join(line + "\n" for line in listing))
    return problems


def main(argv: Sequence[str]) -> int:
    """Runs the command of the command line.

    Args:
        argv: The arguments.

    Returns:
        The exit status.
    """
    parser = argparse.ArgumentParser(description=DESCRIPTION)
    commands = parser.add_subparsers(dest="command", required=True)
    find = commands.add_parser("find", help="print the generators")
    find.add_argument("roots", nargs="+", metavar="ROOT")
    run = commands.add_parser("run", help="run the generators, check and zip their projects")
    run.add_argument("--renderer", required=True, help="NatronRenderer")
    run.add_argument("--out", required=True, help="the folder of the zip files")
    run.add_argument("--forbid", action="append", default=[], metavar="PATH",
                     help="another folder whose path the projects must not hold")
    run.add_argument("roots", nargs="+", metavar="ROOT")
    args = parser.parse_args(argv)
    if args.command == "find":
        for root in args.roots:
            for generator in find_generators(root):
                print(generator)
        return 0
    problems = run_all(args.renderer, args.roots, args.out, args.forbid)
    for p in problems:
        print("Error: %s" % p, file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
