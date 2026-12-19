#!/usr/bin/env python3
"""Check the projects of a tutorial: no absolute path, and each one loads under NatronRenderer.

A tutorial project (a .ntp file, alone or in the zip file that is downloaded) must open on any
computer, from any folder: every file path in it is relative to the project, through the [Project]
variable. This script checks that in two ways:

1. It reads the bytes of each .ntp (binary or XML format: the strings are stored as they are) and
   fails on any absolute path it finds: one of the folders given with --forbid (the folder where the
   project was generated, the home folder, the plug-in folders, ...), or a path under a usual root
   (/home/, /Users/, /tmp/, C:\\Users\\, ...). That also finds the saved values of the project's
   path variables, which Natron replaces when it loads a project.
2. With --renderer, it runs NatronRenderer on itself for each .ntp, with a new home folder (so that
   the user's Natron settings and plug-in paths play no part), which loads the project (from
   the folder of the .ntp, which for a zip is a new folder where it is extracted) and fails if the
   load fails or reports errors (a missing plug-in, a lost connection, ...), or if a file parameter
   that is not at its default value holds an absolute path, or a path that starts with no
   [Variable].

    check_tutorial_project.py [--renderer NATRONRENDERER] [--forbid PATH]... FILE...

FILE is a .ntp or a .zip (all the .ntp files in it; its entries must be relative paths without
"..", and it must have at least one .ntp). The exit status is 0 if every check passed, 1 otherwise.

Under NatronRenderer (NatronRenderer -t check_tutorial_project.py), it loads the project that the
environment variable TUTORIAL_CHECK_NTP names (NatronRenderer -t does not pass the arguments after
the script to sys.argv) and prints "tutorial project OK" if it passes.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
import zipfile
from typing import Any, Iterable, Iterator, Sequence

# The first line of the docstring, for --help (__doc__ may be None, as under python -OO).
DESCRIPTION = "Check the projects of a tutorial: no absolute path, and each one loads under NatronRenderer."

# A path under one of the usual roots of Unix and macOS, or of a Windows drive, not inside a URL or
# another path (no letter, digit or path character before it). Strings this long and specific don't
# occur by chance in the numbers of a binary project.
UNIX_ROOT = re.compile(rb"(?<![\w.~/-])/(?:home|Users|tmp|private|var|root|mnt|media|opt|usr|srv|Volumes|__w)/[\w.~-]")
WINDOWS_ROOT = re.compile(rb"(?<![\w])[A-Za-z]:[\\/](?:Users|Windows|Program Files|ProgramData|msys64|a)[\\/]",
                          re.IGNORECASE)
# The line that the NatronRenderer side prints when the project passes.
PASSED = "tutorial project OK"
# The seconds that NatronRenderer may take to load one project.
LOAD_TIMEOUT = 600


def is_absolute(path: str) -> bool:
    """Returns whether a path is absolute on Unix, macOS or Windows (a drive or a UNC path).

    Args:
        path: The path.

    Returns:
        True if it is absolute.
    """
    return path.startswith(("/", "\\")) or re.match(r"[A-Za-z]:[\\/]", path) is not None


def forbidden_folders(folders: Iterable[str]) -> list[bytes]:
    """Returns the folders whose paths a project must not hold, as bytes, with their real paths.

    Args:
        folders: The folders (empty strings are left out, and so are paths of less than 4 characters
            such as the root folder, which could match the bytes of a number by chance).

    Returns:
        The absolute paths, without a trailing separator, each once, longest first.
    """
    found: set[bytes] = set()
    for folder in folders:
        if not folder:
            continue
        for path in (os.path.abspath(folder), os.path.realpath(folder)):
            path = path.rstrip("/\\")
            if len(path) >= 4:
                found.add(os.fsencode(path))
    return sorted(found, key=lambda p: (-len(p), p))


def absolute_paths(data: bytes, forbidden: Sequence[bytes]) -> list[str]:
    """Finds the absolute paths in the bytes of a project file.

    Args:
        data: The content of the .ntp file.
        forbidden: Folders (absolute paths, as bytes) that must not occur at all.

    Returns:
        One line for each path found: the text around it.
    """
    found = []
    spans: list[tuple[int, int]] = []
    for folder in forbidden:
        start = data.find(folder)
        while start >= 0:
            spans.append((start, start + len(folder)))
            start = data.find(folder, start + 1)
    for pattern in (UNIX_ROOT, WINDOWS_ROOT):
        spans.extend(m.span() for m in pattern.finditer(data))
    last = -1
    for start, end in sorted(spans):
        if start < last:
            continue  # inside the path already reported
        # the path and what follows it, up to a byte that is not a printable character
        stop = end
        while stop < len(data) and stop - start < 200 and 0x20 <= data[stop] < 0x7f and data[stop] != ord("<"):
            stop += 1
        found.append(data[start:stop].decode("utf-8", "replace"))
        last = stop
    return found


def zip_projects(archive: str, folder: str) -> tuple[list[str], list[str]]:
    """Extracts a tutorial zip file into a folder and returns its .ntp files.

    Args:
        archive: The zip file.
        folder: The empty folder where it is extracted.

    Returns:
        The paths of the extracted .ntp files, and the problems of the zip file itself.
    """
    problems = []
    with zipfile.ZipFile(archive) as z:
        names = z.namelist()
        for name in names:
            parts = name.replace("\\", "/").split("/")
            if is_absolute(name) or ".." in parts:
                problems.append("%s: the entry %s is not a relative path inside the zip" % (os.path.basename(archive), name))
        if problems:
            return [], problems
        z.extractall(folder)
    ntps = sorted(os.path.join(folder, n) for n in names if n.endswith(".ntp"))
    if not ntps:
        problems.append("%s: no .ntp file in it" % os.path.basename(archive))
    return ntps, problems


def check_bytes(path: str, forbidden: Sequence[bytes], label: str) -> list[str]:
    """Checks that a .ntp file holds no absolute path.

    Args:
        path: The .ntp file.
        forbidden: The folders that it must not hold.
        label: The name of the file in the messages.

    Returns:
        The problems found.
    """
    with open(path, "rb") as f:
        data = f.read()
    return ["%s: absolute path %s" % (label, p) for p in absolute_paths(data, forbidden)]


def check_load(renderer: str, path: str, label: str) -> list[str]:
    """Loads a .ntp file with NatronRenderer, which runs the load check of this script.

    Args:
        renderer: The NatronRenderer executable.
        path: The .ntp file.
        label: The name of the file in the messages.

    Returns:
        The problems found.
    """
    # a new home and cache folder: the user's Natron settings, init.py and plug-in paths must not help the load
    with tempfile.TemporaryDirectory(prefix="tutorial-check-home.") as home:
        env = dict(os.environ, TUTORIAL_CHECK_NTP=os.path.abspath(path), PYTHONDONTWRITEBYTECODE="1", HOME=home,
                   NATRON_DISK_CACHE_PATH=os.path.join(home, "cache"))
        try:
            run = subprocess.run([renderer, "-t", os.path.abspath(__file__)],
                                 cwd=os.path.dirname(os.path.abspath(path)), env=env, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=LOAD_TIMEOUT, check=False)
        except subprocess.TimeoutExpired:
            return ["%s: NatronRenderer did not load it within %d s" % (label, LOAD_TIMEOUT)]
    lines = run.stdout.decode("utf-8", "replace").splitlines()
    if run.returncode == 0 and PASSED in lines:
        return []
    # the last lines, before the Python interpreter state that NatronRenderer prints after an exception, without
    # the "OpenFX: loading <plug-in>" lines of its start-up
    end = next((i for i, line in enumerate(lines) if line.strip().startswith("sys.version =")), len(lines))
    excerpt = [line for line in lines[:end] if not line.startswith("OpenFX: loading ")][-40:]
    return ["%s: the load check failed (NatronRenderer exit status %d):\n    %s"
            % (label, run.returncode, "\n    ".join(excerpt))]


def check_files(files: Sequence[str], forbid: Sequence[str], renderer: str | None) -> list[str]:
    """Checks .ntp and .zip files.

    Args:
        files: The .ntp and .zip files.
        forbid: Folders that the projects must not hold.
        renderer: The NatronRenderer executable for the load check, or None for the byte check only.

    Returns:
        The problems found.
    """
    problems = []
    with tempfile.TemporaryDirectory(prefix="tutorial-check.") as scratch:
        forbidden = forbidden_folders(list(forbid) + [scratch])
        for n, f in enumerate(files):
            if f.endswith(".zip"):
                folder = os.path.join(scratch, str(n))
                os.mkdir(folder)
                ntps, zip_problems = zip_projects(f, folder)
                problems += zip_problems
                # the zip file by its name: the runner checks zip files in a temporary folder
                labels = ["%s:%s" % (os.path.basename(f), os.path.relpath(p, folder)) for p in ntps]
            else:
                ntps, labels = [f], [f]
            for ntp, label in zip(ntps, labels):
                problems += check_bytes(ntp, forbidden, label)
                if renderer:
                    problems += check_load(renderer, ntp, label)
    return problems


def project_nodes(group, prefix: str = "") -> Iterator[tuple[str, Any]]:
    """Yields the nodes of a project or a group, those inside groups included.

    Args:
        group: Natron's App, or a Group node.
        prefix: The name of the group followed by a dot, or "" for the project.

    Yields:
        The name of each node (Group.Node inside a group), and the node.
    """
    for node in group.getChildren():
        name = prefix + node.getScriptName()
        yield name, node
        yield from project_nodes(node, name + ".")


def path_values(param, engine) -> list[str]:
    """Returns the paths that a file parameter holds, if it is not at its default value.

    Args:
        param: A parameter of a node.
        engine: The NatronEngine module.

    Returns:
        The paths (none for a parameter that holds no file path, or is at its default value).
    """
    if not isinstance(param, (engine.FileParam, engine.OutputFileParam, engine.PathParam)):
        return []
    value = param.getValue()
    if value == param.getDefaultValue():
        return []
    if isinstance(param, engine.PathParam):
        table = param.getTable()
        if table:
            # a multi-path table has rows [name, path]; a string list has one column, of names, not paths
            return [row[1] for row in table if len(row) > 1 and row[1]]
    return [value] if value else []


def natron_main() -> None:
    """The load check, run by NatronRenderer: loads $TUTORIAL_CHECK_NTP and checks its file parameters."""
    import __main__

    engine = sys.modules["NatronEngine"]
    path = os.environ.get("TUTORIAL_CHECK_NTP", "")
    if not path:
        raise SystemExit("TUTORIAL_CHECK_NTP is not set")
    app = getattr(__main__, "app")
    loaded = app.loadProject(path)
    if loaded is None:
        raise SystemExit("%s does not load (see the messages above)" % path)
    problems = []
    if loaded.projectLoadedWithErrors():
        problems.append("loaded with errors (see the messages above)")
    for name, node in project_nodes(loaded):
        for param in node.getParams():
            for value in path_values(param, engine):
                if is_absolute(value) or not value.startswith("["):
                    problems.append("%s.%s is %r: not relative to the project ([Project]/...)"
                                    % (name, param.getScriptName(), value))
    if problems:
        raise SystemExit("%s:\n  %s" % (path, "\n  ".join(problems)))
    print(PASSED)


def main(argv: Sequence[str]) -> int:
    """Checks the files of the command line.

    Args:
        argv: The arguments.

    Returns:
        The exit status.
    """
    parser = argparse.ArgumentParser(description=DESCRIPTION)
    parser.add_argument("--renderer", help="NatronRenderer, which loads each project")
    parser.add_argument("--forbid", action="append", default=[], metavar="PATH",
                        help="a folder whose path the projects must not hold (repeat for more)")
    parser.add_argument("files", nargs="+", metavar="FILE", help="a .ntp or .zip file")
    args = parser.parse_args(argv)
    problems = check_files(args.files, args.forbid, args.renderer)
    for p in problems:
        print("Error: %s" % p, file=sys.stderr)
    return 1 if problems else 0


# NatronRenderer -t runs this file as __main__, with the NatronEngine module loaded.
if __name__ == "__main__":
    if "NatronEngine" in sys.modules:
        natron_main()
    else:
        sys.exit(main(sys.argv[1:]))
