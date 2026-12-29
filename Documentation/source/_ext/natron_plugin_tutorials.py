# -*- coding: utf-8 -*-
"""Include the tutorials of the openfx-misc plug-ins in the User Guide.

The tutorials of the openfx-misc plug-ins (``<plug-in>/<Name>-tutorial.md``,
with their figures under ``<plug-in>/doc/``) are written and maintained in
NatronGitHub/openfx-misc, next to the plug-ins' sources. The User Guide shows
them after Natron's own tutorials, copied into ``guide/plugin-tutorials/``
(ignored by git) when the documentation is built, from the openfx-misc commit
named in ``Documentation/openfx-misc.commit`` (bumped as a submodule would
be; it must be a commit of openfx-misc's master branch, since GitHub also
serves the commits of forks by their hash). Only regular files are read,
never a symbolic link. Run as a script, from the root of the Natron
repository::

    python3 Documentation/source/_ext/natron_plugin_tutorials.py
    python3 Documentation/source/_ext/natron_plugin_tutorials.py --source ~/openfx-misc

The first form fetches that commit (only the tutorials and their figures)
with git; the second copies them from a checkout of openfx-misc as it is, to
check a tutorial before it is committed there. Read the Docs runs the first
form before each build (``.readthedocs.yaml``).

Each ``<Name>-tutorial.md`` becomes ``guide/plugin-tutorials/<name>-tutorial.md``
(lowercase). The tutorial text is not changed; only its links are, and two
forms of GitHub's Markdown that MyST reads otherwise:

- the figures it shows are copied to ``guide/plugin-tutorials/<name>-tutorial/``
  and linked there;
- its other relative links (the plug-in's algorithm page, the scripts) point
  to the files on GitHub, at the commit they were copied from;
- the name of its project file, ```<name>-tutorial.zip```, links the file that
  Natron's release workflow publishes on the ``tutorials-<X.Y>`` release;
- an HTML anchor, ``<a id="x"></a>``, becomes a MyST one, ``[]{#x}``, which
  the links to ``#x`` find;
- inline math written ``$`x`$`` becomes ``$x$``.

The ``mermaid`` and ``math`` fenced blocks are read as the directives of the
same names (``myst_fence_as_directive`` in conf.py).

A note under the title says where the page comes from. These pages are
Markdown, read by MyST (myst-parser, in ``requirements.txt``). Without
network access, without myst-parser (as in the documentation bundled with
Natron), or before the script is run, ``guide/plugin-tutorials/`` holds a
short page instead, which says where the tutorials are; ``prepare()``, called
from conf.py, writes it if needed and returns the ``exclude_patterns`` that
keep the other case out of the build.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Callable

REPO = "NatronGitHub/openfx-misc"
REPO_URL = "https://github.com/" + REPO
# The series of the tutorials-<X.Y> release that the pages link (the
# rolling release that Natron's linux_packages workflow re-makes at each
# vX.Y.* tag): this branch's series, as release in conf.py, except that 2.7
# uses 2.6's (no tutorials-2.7 release and no rb-2.7 documentation yet, as
# NATRON_DOCUMENTATION_ONLINE in Global/Macros.h).
SERIES = "2.6"
ZIP_URL = "https://github.com/NatronGitHub/Natron/releases/download/tutorials-%s/%%s" % SERIES
ONLINE = "https://natron.readthedocs.io/en/rb-2.6/guide/tutorials.html"

# The folder of the copied pages, relative to the Sphinx source directory.
FOLDER = os.path.join("guide", "plugin-tutorials")
# The page written when the tutorials are not included.
PLACEHOLDER_NAME = "openfx-misc.rst"
PLACEHOLDER = """\
Plug-in tutorials
=================

.. note::

   The tutorials of the plug-ins of openfx-misc are not included in this
   build of the documentation: {reason}. Read them in the `online
   documentation <{online}>`_, or next to each plug-in's sources, as the
   ``*-tutorial.md`` files of the openfx-misc repository, {repo}.
"""

# The figures that are copied with a page (the other relative links go to GitHub).
IMAGE = re.compile(r"\.(png|jpe?g|gif|svg|webp)$", re.IGNORECASE)
# A Markdown link or image target: "](target)" or "](target "title")".
LINK = re.compile(r"\]\((?P<target>[^()\s]+)(?P<title>\s+\"[^\"]*\")?\)")
# The seconds that a git command may take.
GIT_TIMEOUT = 300


def _log(msg: str) -> None:
    print("natron_plugin_tutorials: " + msg, file=sys.stderr)


def _git(*args: str, cwd: str | None = None) -> str:
    """Runs git without prompts; returns its output, raises on failure."""
    env = dict(os.environ, GIT_TERMINAL_PROMPT="0")
    out = subprocess.run(["git", *args], cwd=cwd, env=env, capture_output=True, text=True,
                         timeout=GIT_TIMEOUT)
    if out.returncode != 0:
        last = (out.stderr.strip().splitlines() or ["exit status %d" % out.returncode])[-1]
        raise RuntimeError("git %s: %s" % (args[0], last))
    return out.stdout


def _is_tutorial(path: str) -> bool:
    return path.endswith("-tutorial.md") and not os.path.basename(path).startswith(".")


def page_name(path: str) -> str:
    """The name of the copied page of a tutorial: MatchGrade/MatchGrade-tutorial.md gives matchgrade-tutorial."""
    return os.path.basename(path)[:-len(".md")].lower()


def _closes(line: str, fence: str) -> bool:
    """Whether a line closes a fenced block opened by fence: the same character, at least as many times."""
    s = line.strip()
    return len(s) >= len(fence) and s == fence[0] * len(s)


def _split_fences(text: str) -> list[tuple[bool, str]]:
    """Splits Markdown into (is_code, chunk) pieces: the fenced code blocks are left as they are."""
    pieces: list[tuple[bool, str]] = []
    fence = None
    chunk: list[str] = []
    for line in text.splitlines(keepends=True):
        m = re.match(r"\s*(`{3,}|~{3,})", line)
        if fence is None and m:
            pieces.append((False, "".join(chunk)))
            chunk, fence = [line], m.group(1)
        elif fence is not None and _closes(line, fence):
            chunk.append(line)
            pieces.append((True, "".join(chunk)))
            chunk, fence = [], None
        else:
            chunk.append(line)
    pieces.append((fence is not None, "".join(chunk)))
    return pieces


def rewrite(text: str, path: str, commit: str,
            exists: Callable[[str], bool]) -> tuple[str, list[tuple[str, str]]]:
    """Rewrites the links of a tutorial for its copy in the User Guide.

    Args:
        text: The Markdown of the tutorial.
        path: Its path in openfx-misc, with "/" separators (e.g. MatchGrade/MatchGrade-tutorial.md).
        commit: The openfx-misc commit it comes from, for the links to GitHub.
        exists: A function that tells whether a path of openfx-misc is a file.

    Returns:
        The new Markdown, and the figures to copy, as (path in openfx-misc, path in the copy's
        figure folder) pairs.
    """
    name = page_name(path)
    folder = os.path.dirname(path)
    zip_name = name + ".zip"
    figures: dict[str, str] = {}

    def link(m: re.Match) -> str:
        target = m.group("target")
        if re.match(r"[a-z][a-z0-9+.-]*:|#|/", target, re.IGNORECASE):
            return m.group(0)  # a URL, an anchor of the page, or an absolute path: left as it is
        file, sep, anchor = target.partition("#")
        src = os.path.normpath(os.path.join(folder, file)).replace(os.sep, "/")
        if src.startswith("../"):
            return m.group(0)
        if IMAGE.search(file) and exists(src):
            base = os.path.basename(src)
            # two figures of the same name in different folders: keep both
            while figures.get(base, src) != src:
                base = "_" + base
            figures[base] = src
            new = "%s/%s" % (name, base) + sep + anchor
        else:
            if not exists(src):
                _log("%s links %s, which is not in openfx-misc at %s" % (path, src, commit[:12]))
            new = "%s/blob/%s/%s" % (REPO_URL, commit, src) + sep + anchor
        return "](" + new + (m.group("title") or "") + ")"

    out = []
    for is_code, chunk in _split_fences(text):
        if not is_code:
            chunk = LINK.sub(link, chunk)
            # the HTML anchors, and GitHub's $`...`$ inline math
            chunk = re.sub(r'<a (?:id|name)="([^"]+)"></a>', r"[]{#\1}", chunk)
            chunk = re.sub(r"\$`([^`\n]+)`\$", r"$\1$", chunk)
            # the project's zip file, named in inline code and not already linked
            chunk = re.sub(r"(?<![\[`])`%s`(?!\])" % re.escape(zip_name),
                           "[`%s`](%s)" % (zip_name, ZIP_URL % zip_name), chunk)
        out.append(chunk)
    text = "".join(out)

    # where the page comes from, under its title
    source = "%s/blob/%s/%s" % (REPO_URL, commit, path)
    note = ("\n```{note}\nThis tutorial is maintained in the [openfx-misc repository](%s), as "
            "[%s](%s), and copied here when this documentation is built.\n```" % (REPO_URL, path, source))
    lines = text.split("\n")
    for i, line in enumerate(lines):
        if line.startswith("# "):
            lines.insert(i + 1, note)
            break
    return "\n".join(lines), sorted((src, base) for base, src in figures.items())


def _write(path: str, text: str) -> None:
    """Writes a file only if its content changes, so that Sphinx reads again only what changed."""
    if os.path.isfile(path):
        with open(path, encoding="utf-8") as f:
            if f.read() == text:
                return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def _copy(src: str, dest: str) -> None:
    if os.path.isfile(dest):
        with open(src, "rb") as a, open(dest, "rb") as b:
            if a.read() == b.read():
                return
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    shutil.copyfile(src, dest)


def _remove(path: str) -> None:
    if os.path.isdir(path):
        shutil.rmtree(path)
    else:
        os.remove(path)


def write_placeholder(dest: str, reason: str) -> None:
    """Writes the page that replaces the tutorials, and removes the copied ones.

    Args:
        dest: The folder of the copied pages.
        reason: Why they are not included (reStructuredText, without the final period).
    """
    if os.path.isdir(dest):
        for entry in os.listdir(dest):
            if entry != PLACEHOLDER_NAME:
                _remove(os.path.join(dest, entry))
    _write(os.path.join(dest, PLACEHOLDER_NAME),
           PLACEHOLDER.format(reason=reason, online=ONLINE, repo=REPO_URL))


class _Reader:
    """Reads the files of openfx-misc, from a checkout or from a fetched commit.

    Only the paths in files are read: the regular files, never a symbolic link, which could make
    the build read and publish a file from outside openfx-misc.
    """

    def __init__(self, root: str, files: set[str]):
        self.root = root
        self.files = files

    def exists(self, path: str) -> bool:
        return path in self.files

    def file(self, path: str) -> str:
        """The path on disk of a regular file of openfx-misc."""
        if path not in self.files:
            raise RuntimeError("%s is not a regular file of openfx-misc" % path)
        return os.path.join(self.root, path)

    def __call__(self, path: str) -> str:
        with open(self.file(path), encoding="utf-8") as f:
            return f.read()


def _populate(dest: str, tutorials: list[str], reader: _Reader, commit: str) -> None:
    """Writes the copied pages and their figures, and removes what is no longer copied."""
    keep = set()
    for path in tutorials:
        text, figures = rewrite(reader(path), path, commit, reader.exists)
        name = page_name(path)
        _write(os.path.join(dest, name + ".md"), text)
        keep.add(name + ".md")
        if figures:
            keep.add(name)
        for src, base in figures:
            _copy(reader.file(src), os.path.join(dest, name, base))
        figure_dir = os.path.join(dest, name)
        if os.path.isdir(figure_dir):
            wanted = {base for _src, base in figures}
            for entry in os.listdir(figure_dir):
                if entry not in wanted:
                    os.remove(os.path.join(figure_dir, entry))
    for entry in os.listdir(dest):
        if entry not in keep:
            _remove(os.path.join(dest, entry))
    _log("copied %s from openfx-misc %s" % (", ".join(page_name(p) for p in tutorials), commit[:12]))


def from_checkout(dest: str, source: str) -> None:
    """Copies the tutorials of a checkout of openfx-misc, as its files are."""
    files = set()
    for folder, subfolders, names in os.walk(source):
        # not the submodules (openfx, SupportExt) or the hidden folders
        subfolders[:] = [d for d in subfolders if not d.startswith(".")
                         and not os.path.exists(os.path.join(folder, d, ".git"))]
        for n in names:
            if not os.path.islink(os.path.join(folder, n)):  # the regular files only
                files.add(os.path.relpath(os.path.join(folder, n), source).replace(os.sep, "/"))
    try:
        commit = _git("rev-parse", "HEAD", cwd=source).strip()
    except (OSError, RuntimeError, subprocess.TimeoutExpired):
        commit = "master"
    tutorials = sorted(p for p in files if _is_tutorial(p))
    if not tutorials:
        raise RuntimeError("no *-tutorial.md in %s" % source)
    _populate(dest, tutorials, _Reader(source, files), commit)


def regular_files(ls_tree: str) -> set[str]:
    """The paths of the regular files (modes 100644 and 100755) in the output of git ls-tree -r -z.

    The symbolic links (mode 120000) and the submodules (160000) are left out.
    """
    files = set()
    for entry in ls_tree.split("\0"):
        info, tab, path = entry.partition("\t")
        if tab and info.split(" ")[:2] in (["100644", "blob"], ["100755", "blob"]):
            files.add(path)
    return files


def from_commit(dest: str, commit: str) -> None:
    """Fetches the tutorials and their figures at an openfx-misc commit, and copies them."""
    with tempfile.TemporaryDirectory() as tmp:
        # only the commit's tree, then only the files used (a partial clone)
        _git("init", "-q", tmp)
        _git("fetch", "-q", "--depth", "1", "--filter=blob:none", REPO_URL + ".git", commit, cwd=tmp)
        files = regular_files(_git("ls-tree", "-r", "-z", "FETCH_HEAD", cwd=tmp))
        tutorials = sorted(p for p in files if _is_tutorial(p))
        if not tutorials:
            raise RuntimeError("no *-tutorial.md in openfx-misc at %s" % commit)
        _git("checkout", "-q", "FETCH_HEAD", "--", *tutorials, cwd=tmp)
        reader = _Reader(tmp, files)
        figures = set()
        for path in tutorials:
            figures.update(src for src, _base in rewrite(reader(path), path, commit, reader.exists)[1])
        if figures:
            _git("checkout", "-q", "FETCH_HEAD", "--", *sorted(figures), cwd=tmp)
        _populate(dest, tutorials, reader, commit)


def pinned_commit(confdir: str) -> str:
    """The openfx-misc commit of Documentation/openfx-misc.commit."""
    with open(os.path.join(confdir, os.pardir, "openfx-misc.commit"), encoding="utf-8") as f:
        commit = f.read().strip()
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Documentation/openfx-misc.commit holds no commit hash: %r" % commit)
    return commit


def prepare(confdir: str, markdown: bool) -> dict:
    """Called from conf.py: makes sure that guide/plugin-tutorials/ holds pages to build.

    Args:
        confdir: The Sphinx source directory.
        markdown: Whether MyST (myst-parser) reads the Markdown pages.

    Returns:
        A dict with the "exclude_patterns" to add: the placeholder page when the tutorials are
        included, the copied pages when they are not; and every other Markdown file of the source
        directory, which is not part of the documentation.
    """
    dest = os.path.join(confdir, FOLDER)
    pages = sorted(n for n in os.listdir(dest) if n.endswith(".md")) if os.path.isdir(dest) else []
    if pages and markdown:
        excluded = [FOLDER + "/" + PLACEHOLDER_NAME]
    else:
        if not markdown:
            # as in the documentation bundled with Natron: a reason for its readers, a hint in the log
            reason = "this build of the documentation does not include them"
            _log("the tutorials are not built: myst-parser is not installed "
                 "(pip install -r Documentation/source/requirements.txt)")
        elif os.path.isfile(os.path.join(dest, PLACEHOLDER_NAME)):
            reason = None  # the script wrote it, with its reason
        else:
            reason = ("they were not copied (``python3 Documentation/source/_ext/"
                      "natron_plugin_tutorials.py``)")
        if reason:
            _write(os.path.join(dest, PLACEHOLDER_NAME),
                   PLACEHOLDER.format(reason=reason, online=ONLINE, repo=REPO_URL))
        excluded = [FOLDER + "/*.md"]
    # the other Markdown files (READMEs of copied sources, notes), which MyST would read as pages
    for folder, subfolders, names in os.walk(confdir):
        subfolders[:] = [d for d in subfolders if not d.startswith((".", "_"))]
        for n in names:
            rel = os.path.relpath(os.path.join(folder, n), confdir).replace(os.sep, "/")
            if n.endswith(".md") and os.path.dirname(rel) != FOLDER.replace(os.sep, "/"):
                excluded.append(rel)
    return {"exclude_patterns": excluded}


def main(argv: list[str] | None = None) -> int:
    """Copies the tutorials, or writes the page that replaces them; always returns 0."""
    confdir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser(description="Copy the tutorials of the openfx-misc plug-ins "
                                     "into Documentation/source/" + FOLDER + "/.")
    parser.add_argument("--source", metavar="DIR",
                        help="a checkout of openfx-misc to copy them from, as it is (default: fetch "
                        "the commit of Documentation/openfx-misc.commit)")
    args = parser.parse_args(argv)
    dest = os.path.join(confdir, FOLDER)
    os.makedirs(dest, exist_ok=True)
    try:
        if args.source:
            from_checkout(dest, os.path.abspath(args.source))
        else:
            from_commit(dest, pinned_commit(confdir))
    except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as e:
        # the documentation still builds, with a page that says where the tutorials are
        _log("tutorials not copied: %s" % e)
        write_placeholder(dest, "openfx-misc could not be fetched")
    return 0


if __name__ == "__main__":
    sys.exit(main())
