#!/usr/bin/env python3
"""Check Natron's MacPorts and MSYS2 overlays against upstream.

Natron keeps modified copies of some upstream packages: MacPorts ports in tools/MacPorts and MSYS2
(pacman) packages in tools/MINGW-packages. This script fetches the upstream directories of those
packages (shallow, blobless, sparse clones of macports/macports-ports and msys2/MINGW-packages: a
few seconds and megabytes, no `port selfupdate`, no MSYS2 checkout, no sudo) and prints a Markdown
report of what needs action.

MacPorts takes a port from the first source that has it, and the overlay comes first, so an
overlay always wins: a stale overlay silently hides upstream's updates and revision bumps.
- A port with Portfile.orig is stale when upstream's Portfile or one of its files/ entries changed.
- A port with a PINNED file keeps its own Portfile on purpose, but needs action when upstream's
  Portfile or files/ changed (refresh Portfile.orig; a revision bump must reach ours too), or when
  upstream caught up with a port pinned "ahead" (unpin it).
- A port without Portfile.orig exists only in the overlay: it needs action when upstream has a port
  of the same name (in any category).

pacman takes a package from the first repository that has it, and [natron] comes after MSYS2's, so
natron_repo_install_overrides (tools/MINGW-packages/natron_repo_common.sh) installs Natron's
version of a package of the same name only if it is newer than MSYS2's (vercmp).
The versions that CI installs are those of the published repository (the natron.db of the zips
that windows_pacman_repo_version.txt names, read with a few HTTP range requests); when it can't be
read, the tree's PKGBUILDs are used, and that needs action too.
- Any package whose published version differs from the tree's needs action (rebuild and publish).
- An overlay (a package directory with PKGBUILD.orig) needs action when MSYS2's version is newer
  than or equal to the tree's or the published one (Natron's is no longer installed), when
  MSYS2's PKGBUILD or files changed since PKGBUILD.orig, or when it is missing from
  NATRON_REPO_OVERRIDES.
- A Natron-only package (mingw-w64-natron_*, osmesa) is compared, for information, with the MSYS2
  package of its _realname; a PKGBUILD that says "Keep pkgver equal to MSYS2's" (libheif-lgpl,
  libtiff-lgpl) needs action when MSYS2's is newer.

tools/MacPorts/check.sh applies these MacPorts rules to the ports tree of `port selfupdate`
(--macports-tree, which prints them with the commands that fix them), and adds what needs the
local MacPorts install (installed ports only, unused files/, the qt5 archive subports,
/opt/MacPorts-Natron): the rules are only here.

Components that the VFX Reference Platform lists are capped (VFX_CAPS). Ours past the cap needs
action. Upstream past the cap is only a note on MacPorts (the overlay keeps its version, or is
pinned, and only backports upstream's fixes), but needs action on MSYS2, whose newer package
would replace ours.

Usage: check_overlays.py [--upstream DIR] [--checklist FILE]
       check_overlays.py --macports-tree DIR [--port CATEGORY/PORT]...
  --upstream DIR    keep the clones in DIR (reused as they are on the next run: delete DIR to
                    fetch upstream again); default: a temporary directory, deleted at the end
  --checklist FILE  also write the items that need action as a Markdown checklist (the body of
                    the "Overlay upgrades" issue, see .github/workflows/overlay_check.yml)
  --macports-tree DIR  the MacPorts overlay only (or the --port ones), against the ports tree
                    DIR (no clone), as check.sh prints it: a "note: " line per note, a line per
                    action, and the commands that fix them ("$ ")
The report goes to stdout. Exit status: 0 if nothing needs action, 1 if something does, 2 on
any error (a clone failed, an unexpected exception): then the report is incomplete.
"""

from __future__ import annotations

import argparse
import dataclasses
import difflib
import filecmp
import functools
import http.client
import io
import pathlib
import re
import subprocess
import sys
import tarfile
import tempfile
import traceback
import urllib.request
import zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import vfx_caps  # noqa: E402  (next to this file)

TOOLS_DIR = pathlib.Path(__file__).resolve().parent
MACPORTS_DIR = TOOLS_DIR / 'MacPorts'
MINGW_DIR = TOOLS_DIR / 'MINGW-packages'
MACPORTS_URL = 'https://github.com/macports/macports-ports'
MSYS2_URL = 'https://github.com/msys2/MINGW-packages'

# The highest version series allowed by the VFX Reference Platform
# (https://vfxplatform.com/#reference-platform), from vfx_caps.CAPS, for the components that it
# lists and that the overlays have, with the overlays they apply to. Qt is not in the table: RB-2.6
# keeps Qt 5, whose packages (MacPorts qt5, MSYS2 qt5-base) stay on 5.15 for good.
VFX_PLATFORM_YEAR = vfx_caps.VFX_PLATFORM_YEAR
VFX_CAPS = {component: (vfx_caps.CAPS[component], overlays) for component, overlays in {
    'OpenColorIO': ('MacPorts graphics/opencolorio',),
    'NumPy': ('MacPorts python/py-numpy',),
    'Python': ('MacPorts lang/python311', 'MacPorts lang/python313'),
    'Boost': ('MSYS2 mingw-w64-boost',),
}.items()}

# The published package repositories that CI installs (natron_repo_install_overrides,
# .github/workflows/install_natron_pacman_repo.sh), by MSYS2 environment: the zip name for the
# version of windows_pacman_repo_version.txt, and the package name prefix
PUBLISHED_REPO_URL = ('https://github.com/NatronGitHub/Natron/releases/download/'
                      'windows-mingw-package-repo/')
PUBLISHED_REPOS = {
    'ucrt64': ('natron_package_repo-{version}.zip', 'mingw-w64-ucrt-x86_64-'),
    'clangarm64': ('natron_package_repo-clangarm64-{version}.zip', 'mingw-w64-clang-aarch64-'),
}

PUBLISHED_FINDING = 'MSYS2 published package repository'

MINGW_PREFIX = 'mingw-w64'  # what ${MINGW_PACKAGE_PREFIX} stands for in the package names


@dataclasses.dataclass
class Finding:
    """One overlay package and what the check found about it."""

    name: str  # "MacPorts graphics/webp", "MSYS2 mingw-w64-freetype"
    kind: str
    ours: str
    upstream: str
    actions: list[str] = dataclasses.field(default_factory=list)  # what needs doing
    notes: list[str] = dataclasses.field(default_factory=list)  # information only
    published: dict[str, str] = dataclasses.field(default_factory=dict)  # MSYS2: env: version
    why: str = ''  # MacPorts, pinned: the reason, the second line of PINNED
    # MacPorts: the shell commands that fix it (from tools/MacPorts), which check.sh prints
    commands: list[str] = dataclasses.field(default_factory=list)
    # MacPorts, a ports tree that is no git clone: the tree is older than Portfile.orig's
    older_tree: bool = False

    @property
    def action(self) -> bool:
        return bool(self.actions)

    @property
    def status(self) -> str:
        return '; '.join(self.actions + self.notes) or 'ok'


def _isdigit(c: str) -> bool:
    return '0' <= c <= '9'


def _isalpha(c: str) -> bool:
    return 'a' <= c <= 'z' or 'A' <= c <= 'Z'


def _isalnum(c: str) -> bool:
    return _isdigit(c) or _isalpha(c)


def rpmvercmp(a: str, b: str) -> int:
    """Compares two version strings as pacman's rpmvercmp does (libalpm/version.c).

    Returns -1, 0 or 1. Runs of digits compare numerically, runs of letters alphabetically, a
    number beats letters, and a longer separator wins.
    """
    if a == b:
        return 0
    i = j = 0
    while i < len(a) and j < len(b):
        si, sj = i, j
        while i < len(a) and not _isalnum(a[i]):
            i += 1
        while j < len(b) and not _isalnum(b[j]):
            j += 1
        if i >= len(a) or j >= len(b):
            break
        if i - si != j - sj:
            return -1 if i - si < j - sj else 1
        si, sj = i, j
        isnum = _isdigit(a[i])
        test = _isdigit if isnum else _isalpha
        while i < len(a) and test(a[i]):
            i += 1
        while j < len(b) and test(b[j]):
            j += 1
        seg_a, seg_b = a[si:i], b[sj:j]
        if not seg_b:
            # a number against letters: the number is newer
            return 1 if isnum else -1
        if isnum:
            seg_a, seg_b = seg_a.lstrip('0'), seg_b.lstrip('0')
            if len(seg_a) != len(seg_b):
                return -1 if len(seg_a) < len(seg_b) else 1
        if seg_a != seg_b:
            return -1 if seg_a < seg_b else 1
    if i >= len(a) and j >= len(b):
        return 0
    # a remaining letter run never beats the end of the other string
    if (i >= len(a) and not _isalpha(b[j])) or (i < len(a) and _isalpha(a[i])):
        return -1
    return 1


def _parse_evr(evr: str) -> tuple[str, str, str | None]:
    epoch, sep, rest = evr.partition(':')
    if not sep or not epoch.isdigit():
        epoch, rest = '0', evr
    version, sep, release = rest.rpartition('-')
    if not sep:
        return epoch, rest, None
    return epoch, version, release


def vercmp(a: str, b: str) -> int:
    """Compares two [epoch:]version[-release] strings as pacman's vercmp does."""
    if a == b:
        return 0
    epoch_a, ver_a, rel_a = _parse_evr(a)
    epoch_b, ver_b, rel_b = _parse_evr(b)
    return (rpmvercmp(epoch_a, epoch_b) or rpmvercmp(ver_a, ver_b) or
            (rpmvercmp(rel_a, rel_b) if rel_a is not None and rel_b is not None else 0))


def macports_vercmp(a: tuple[str, int], b: tuple[str, int]) -> int:
    """Compares two MacPorts (version, revision) pairs."""
    return rpmvercmp(a[0], b[0]) or (a[1] > b[1]) - (a[1] < b[1])


exceeds_cap = vfx_caps.exceeds_cap


def _expand(value: str, variables: dict[str, str]) -> str:
    """Expands the $var, ${var}, ${var//a/b} and ${var/a/b} of a shell word, quotes removed."""
    def substitute(match: re.Match) -> str:
        result = variables.get(match.group(1) or match.group(4), '')
        if match.group(2) and match.group(3):
            old, _, new = match.group(3).partition('/')
            result = result.replace(old, new, -1 if match.group(2) == '//' else 1)
        return result
    value = re.sub(r'\$\{(\w+)(?:(//?)([^}]*))?\}|\$(\w+)', substitute, value)
    return value.replace('"', '').replace("'", '')


def parse_pkgbuild(path: pathlib.Path) -> dict[str, str]:
    """Reads the top-level variable assignments of a PKGBUILD, without running it.

    Upstream PKGBUILDs are not trusted code, so they are parsed, not sourced. Arrays keep their
    first element; a value that uses another expansion than $var, ${var}, ${var/a/b} and
    ${var//a/b} is left partly unexpanded.
    """
    variables = {'MINGW_PACKAGE_PREFIX': MINGW_PREFIX}
    lines = path.read_text(encoding='utf-8', errors='replace').splitlines()
    for n, line in enumerate(lines):
        match = re.match(r'^(\w+)=(.*)$', line)
        if not match:
            continue
        name, value = match.groups()
        if value.startswith('('):
            # an array: its first element, possibly on the next line
            rest = value[1:] + ' ' + ' '.join(lines[n + 1:n + 3])
            words = rest.split(')')[0].split()
            value = words[0] if words else ''
        elif not value.startswith(('"', "'")):
            value = re.split(r'\s+#', value)[0].strip()
        else:
            quote = value[0]
            end = value.find(quote, 1)
            value = value[:end + 1] if end > 0 else value
        variables[name] = _expand(value, variables)
    return variables


_SAFE_VERSION = re.compile(r'[\w.+:~-]+')


def safe_version(version: str | None) -> str:
    """A version read from upstream text, or "?" if it has other characters than [\\w.+:~-].

    The versions go into the report and the issue as they are: nothing else may get through.
    """
    return version if version and _SAFE_VERSION.fullmatch(version) else '?'


def pkgbuild_version(variables: dict[str, str]) -> str:
    """The [epoch:]pkgver-pkgrel of a parsed PKGBUILD (see safe_version)."""
    version = f"{variables.get('pkgver', '?')}-{variables.get('pkgrel', '?')}"
    epoch = variables.get('epoch')
    return safe_version(f'{epoch}:{version}' if epoch else version)


# the comment of a Natron-only PKGBUILD whose pkgver must follow MSYS2's (the -lgpl builds of
# libraries whose DLLs replace MSYS2's)
_KEEP_EQUAL = re.compile(r"Keep pkgver equal to MSYS2's")
_VERSION_LINE = re.compile(r'^(\s*)(version|[a-z]+\.setup)\s+(.*)$')
_REVISION_LINE = re.compile(r'^\s*revision\s+(\S+)')
_VERSION_CHANGE = re.compile(
    r'^\s*"?(version|revision|epoch|pkgver|pkgrel|_\w*ver|_rc|[a-z]+\.setup)\b')


def portfile_version(path: pathlib.Path) -> tuple[str, int] | None:
    """The (version, revision) of a Portfile's main port, without running it.

    That is the first top-level version or *.setup line, or else the newest of the indented ones
    (a Portfile that sets its version in branches: per platform, or a fallback to an older
    version on old systems, which may come first), and the first revision line after it.
    The versions and revisions of subports (qt5's modules) are not read.
    Variables set at the top level with `set` are expanded.
    """
    lines = path.read_text(encoding='utf-8', errors='replace').splitlines()
    variables = {}
    for line in lines:
        match = re.match(r'^set\s+(\w+)\s+(\S+)\s*$', line)
        if match:
            variables.setdefault(match.group(1), match.group(2))

    def version_of(match: re.Match) -> str:
        words = match.group(3).split()
        version = words[0] if match.group(2) == 'version' else (words[2] if len(words) > 2
                                                                 else '?')
        return re.sub(r'\$\{(\w+)\}', lambda m: variables.get(m.group(1), m.group(0)), version)

    candidates = [(n, m) for n, m in enumerate(map(_VERSION_LINE.match, lines)) if m]
    if not candidates:
        return None
    top = [c for c in candidates if not c[1].group(1)]
    if top:
        n, match = top[0]
    else:
        n, match = max(candidates, key=functools.cmp_to_key(
            lambda a, b: rpmvercmp(version_of(a[1]), version_of(b[1]))))
    version = version_of(match)
    revision = 0
    for line in lines[n + 1:]:
        if _VERSION_LINE.match(line):
            break
        rev = _REVISION_LINE.match(line)
        if rev:
            revision = int(rev.group(1)) if rev.group(1).isdigit() else 0
            break
    return safe_version(version), revision


def _format_vr(vr: tuple[str, int] | None) -> str:
    return f'{vr[0]}_{vr[1]}' if vr else '?'


def quote(text: str, limit: int = 80) -> str:
    """Quotes upstream text as inline code, safely: no backtick or `|`, at most `limit` characters.

    The quoted text comes from upstream repositories and ends up in an issue: a backtick would end
    the code span and let the rest render as Markdown, and a `|` would split a table cell.
    """
    text = ' '.join(text.split()).replace('`', "'").replace('|', '/')
    if len(text) > limit:
        text = text[:limit - 1] + '…'
    return f'`{text}`'


def summarize_diff(old: pathlib.Path, new: pathlib.Path) -> str:
    """Summarizes how a file changed: its version and revision lines, else how many lines."""
    old_lines = old.read_text(encoding='utf-8', errors='replace').splitlines()
    new_lines = new.read_text(encoding='utf-8', errors='replace').splitlines()
    removed, added = [], []
    changed = 0
    for line in difflib.unified_diff(old_lines, new_lines, lineterm='', n=0):
        if line.startswith(('---', '+++', '@@')):
            continue
        changed += 1
        if _VERSION_CHANGE.match(line[1:]):
            (removed if line[0] == '-' else added).append(quote(line[1:]))
    if len(removed) == len(added) and removed:
        return '; '.join(f'{r} → {a}' for r, a in zip(removed, added))
    if removed or added:
        return ', '.join([f'removed {r}' for r in removed] + [f'added {a}' for a in added])
    return f'{changed} changed lines, none of them a version or revision'


def file_differences(ours: pathlib.Path, upstream: pathlib.Path,
                     skip: set[str]) -> list[tuple[str, str]]:
    """(path, "missing" or "differs") of the upstream files (but `skip` and dot files) that ours
    lacks or has otherwise, paths relative to the directories."""
    differences = []
    if not upstream.is_dir():
        return differences
    for path in sorted(p for p in upstream.rglob('*') if p.is_file()):
        rel = path.relative_to(upstream)
        if str(rel) in skip or any(part.startswith('.') for part in rel.parts):
            continue
        mine = ours / rel
        if not mine.is_file():
            differences.append((str(rel), 'missing'))
        elif not filecmp.cmp(mine, path, shallow=False):
            differences.append((str(rel), 'differs'))
    return differences


def compare_files(ours: pathlib.Path, upstream: pathlib.Path, skip: set[str]) -> list[str]:
    """Lists the upstream files (but `skip` and dot files) that ours lacks or has otherwise."""
    return [f'{quote(rel)} {how}' for rel, how in file_differences(ours, upstream, skip)]


def git(*args: str, cwd: pathlib.Path | None = None) -> str:
    """Runs git quietly and returns its output; raises CalledProcessError on failure."""
    return subprocess.run(('git',) + args, cwd=cwd, check=True, capture_output=True,
                          text=True).stdout


def sparse_clone(url: str, dest: pathlib.Path, paths: list[str]) -> str:
    """Clones (or reuses) a shallow sparse clone of url with only `paths`; returns its HEAD."""
    if not (dest / '.git').is_dir():
        git('clone', '-q', '--depth', '1', '--filter=blob:none', '--sparse', url, str(dest))
    git('sparse-checkout', 'set', '--no-cone', *[f'/{p}/' for p in paths], cwd=dest)
    return git('log', '-1', '--format=%h %cs', cwd=dest).strip()


def macports_ports() -> list[str]:
    """The category/port directories of the MacPorts overlay that have a Portfile."""
    return sorted(str(p.parent.relative_to(MACPORTS_DIR))
                  for p in MACPORTS_DIR.glob('*/*/Portfile') if p.parent.parent.name != 'skills')


def capped(name: str) -> tuple[str, str] | None:
    """The (component, cap) of VFX_CAPS that applies to a package, if any."""
    for component, (cap, names) in VFX_CAPS.items():
        if name in names:
            return component, cap
    return None


def upstream_ports(upstream: pathlib.Path) -> dict[str, list[str]]:
    """Every category/port directory of an upstream ports tree, by lowercase port name.

    A sparse clone has all its trees (only some blobs), which git lists; another tree (the one of
    `port selfupdate`) is listed from the file system.
    """
    if (upstream / '.git').exists():
        paths = git('ls-tree', '-r', '-d', '--name-only', 'HEAD', cwd=upstream).split()
    else:
        paths = [f'{c.name}/{p.name}' for c in sorted(upstream.iterdir()) if c.is_dir()
                 for p in sorted(c.iterdir()) if p.is_dir()]
    by_name = {}
    for path in paths:
        parts = path.split('/')
        if len(parts) == 2 and not parts[0].startswith(('_', '.')):
            by_name.setdefault(parts[1].lower(), []).append(path)
    return by_name


def check_macports(upstream: pathlib.Path, ports: list[str] | None = None) -> list[Finding]:
    """Compares each MacPorts overlay port (or each of `ports`) with upstream's.

    Each finding also has the commands that fix it (Finding.commands), from tools/MacPorts, with
    upstream's files named by their path under `upstream`.
    """
    findings = []
    by_name = upstream_ports(upstream)
    for port in macports_ports() if ports is None else ports:
        ours_dir, up_dir = MACPORTS_DIR / port, upstream / port
        ours_vr = portfile_version(ours_dir / 'Portfile')
        up_vr = portfile_version(up_dir / 'Portfile') if (up_dir / 'Portfile').is_file() else None
        finding = Finding(f'MacPorts {port}', 'overlay', _format_vr(ours_vr), _format_vr(up_vr))
        findings.append(finding)
        orig = ours_dir / 'Portfile.orig'
        pinned = ours_dir / 'PINNED'
        if not orig.is_file():
            finding.kind = 'Natron-only'
            elsewhere = by_name.get(port.split('/')[1].lower(), [])
            if elsewhere:
                finding.upstream = ', '.join(quote(path) for path in elsewhere)
                finding.actions.append('upstream now has a port of this name: compare, then drop '
                                       'ours or add a Portfile.orig')
                finding.commands += [f'diff -u {upstream / path}/Portfile {port}/Portfile'
                                     for path in elsewhere]
            else:
                finding.upstream = 'none'
            continue
        if not (up_dir / 'Portfile').is_file():
            finding.upstream = 'none'
            finding.actions.append('upstream removed or moved the port')
            continue
        orig_vr = portfile_version(orig)
        changes = []
        if up_vr and orig_vr and macports_vercmp(up_vr, orig_vr) < 0:
            # no changes nor commands: they would take the older version; the pin and cap
            # checks below still run
            if (upstream / '.git').exists():
                what = "upstream went back from Portfile.orig's version"
                how = 'compare by hand'
            else:
                what = 'the ports tree is older than Portfile.orig'
                how = "run 'sudo port selfupdate'"
                finding.older_tree = True
            finding.actions.append(f'{what} (upstream {finding.upstream}, Portfile.orig '
                                   f'{_format_vr(orig_vr)}): {how}')
        else:
            portfile_changed = not filecmp.cmp(orig, up_dir / 'Portfile', shallow=False)
            if portfile_changed:
                changes.append('Portfile: ' + summarize_diff(orig, up_dir / 'Portfile'))
            differences = file_differences(ours_dir, up_dir, {'Portfile'})
            if differences:
                changes.append('files/: ' + ', '.join(f'{quote(rel)} {how}'
                                                      for rel, how in differences))
            up, mine = up_dir / 'Portfile', f'{port}/Portfile'
            if portfile_changed and pinned.is_file():
                finding.commands.append(f'cp {up} {mine}.orig; '
                                        f'(cd {port} && diff -u Portfile.orig Portfile '
                                        '> Portfile.patch)')
            elif portfile_changed and (ours_dir / 'Portfile.patch').is_file():
                finding.commands.append(f'cp {up} {mine}.orig; cp {up} {mine}; '
                                        f'(cd {port} && patch < Portfile.patch)')
            elif portfile_changed:
                finding.commands.append(f'cp {up} {mine}.orig   # no Portfile.patch: merge the '
                                        f'upstream changes into {mine} by hand')
            for rel, _ in differences:
                finding.commands.append(f'mkdir -p {port}/{pathlib.PurePath(rel).parent}; '
                                        f'cp {up_dir / rel} {port}/{rel}')
        cap = capped(finding.name)
        past_cap = cap is not None and exceeds_cap(finding.upstream, cap[1])
        if pinned.is_file():
            finding.kind = 'pinned'
            pin = pinned.read_text(encoding='utf-8').splitlines() + ['', '']
            kind, finding.why = pin[0].strip(), pin[1].strip()
            caught_up = (kind == 'ahead' and ours_vr and up_vr
                         and macports_vercmp(up_vr, ours_vr) >= 0)
            if caught_up and not past_cap:
                # the action replaces the "pinned ahead" note, which would contradict it
                finding.actions.append(f'upstream caught up: unpin (upstream {finding.upstream}, '
                                       f'ours {finding.ours}): delete {port}/PINNED, take '
                                       "upstream's Portfile, keep Natron's changes in "
                                       'Portfile.patch, drop the patches that upstream integrated')
            else:
                finding.notes.append(f'pinned {kind}')
            if kind not in ('ahead', 'older'):
                finding.actions.append(f"PINNED: the first line must be 'ahead' or 'older', "
                                       f'not {quote(kind)}')
            if caught_up and past_cap:
                finding.notes.append("upstream caught up but is past the cap: don't unpin, "
                                     "pin 'older' instead")
            if changes:
                # a revision bump of upstream's (a dependency's ABI changed) must reach ours too
                finding.actions.append('upstream changed: refresh Portfile.orig and '
                                       'Portfile.patch, keep the Portfile (rev-bump it if upstream '
                                       'did): ' + '; '.join(changes))
        elif changes:
            finding.actions.append('stale, reintegrate: ' + '; '.join(changes))
        if past_cap:
            # the overlay always wins in MacPorts: upstream's version is never installed
            finding.notes.append(f'upstream is past the {cap[0]} cap ({cap[1]}.x, '
                                 f'{VFX_PLATFORM_YEAR}): keep or pin ours, backport upstream\'s '
                                 'fixes')
        if cap is not None and exceeds_cap(finding.ours, cap[1]):
            finding.actions.append(f'ours is past the {cap[0]} cap ({cap[1]}.x, '
                                   f'{VFX_PLATFORM_YEAR})')
    return findings


def mingw_packages() -> list[tuple[str, dict[str, str], bool]]:
    """(directory, variables, is_overlay) of each package of tools/MINGW-packages."""
    result = []
    for pkgbuild in sorted(MINGW_DIR.glob('mingw-w64-*/PKGBUILD')):
        result.append((pkgbuild.parent.name, parse_pkgbuild(pkgbuild),
                       (pkgbuild.parent / 'PKGBUILD.orig').is_file()))
    return result


def mingw_upstream_dir(directory: str, variables: dict[str, str], is_overlay: bool) -> str | None:
    """The MSYS2 directory that a package overlays or tracks (None for meta-packages)."""
    if is_overlay:
        return directory
    realname = variables.get('_realname')
    return f'{MINGW_PREFIX}-{realname.lower()}' if realname else None


def repo_overrides() -> set[str]:
    """The NATRON_REPO_OVERRIDES of natron_repo_common.sh."""
    text = (MINGW_DIR / 'natron_repo_common.sh').read_text(encoding='utf-8')
    match = re.search(r'^NATRON_REPO_OVERRIDES="([^"]*)"', text, re.MULTILINE)
    return set(match.group(1).split()) if match else set()


class _HttpRangeReader(io.RawIOBase):
    """A seekable, read-only remote file, read with HTTP range requests.

    zipfile only reads the central directory and the members it is asked for, so one member of a
    large zip costs a few small requests.
    """

    def __init__(self, url: str):
        super().__init__()
        with self._get(url, 0, 0) as response:
            self._url = response.geturl()  # after GitHub's redirect
            self._size = int(response.headers['Content-Range'].rsplit('/', 1)[1])
        self._pos = 0

    @staticmethod
    def _get(url: str, start: int, end: int):
        response = urllib.request.urlopen(  # nosec: a fixed https URL
            urllib.request.Request(url, headers={'Range': f'bytes={start}-{end}'}), timeout=60)
        if response.status != 206:
            response.close()
            raise OSError(f'{url}: no range support (HTTP {response.status})')
        return response

    def readable(self) -> bool:
        return True

    def seekable(self) -> bool:
        return True

    def tell(self) -> int:
        return self._pos

    def seek(self, offset: int, whence: int = io.SEEK_SET) -> int:
        self._pos = {io.SEEK_SET: 0, io.SEEK_CUR: self._pos, io.SEEK_END: self._size}[whence]
        self._pos += offset
        return self._pos

    def readinto(self, buffer) -> int:
        if self._pos >= self._size or not len(buffer):
            return 0
        end = min(self._pos + len(buffer), self._size) - 1
        with self._get(self._url, self._pos, end) as response:
            data = response.read(end + 1 - self._pos + 1)
        if not data or len(data) > end + 1 - self._pos:
            raise OSError(f'{self._url}: {len(data)} bytes for a range of {end + 1 - self._pos}')
        buffer[:len(data)] = data
        self._pos += len(data)
        return len(data)


def parse_repo_db(data: bytes, prefix: str) -> dict[str, str]:
    """The {name without prefix: version} of a pacman repository database (a tar of desc files)."""
    versions = {}
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        for member in tar.getmembers():
            if not member.isfile() or not member.name.endswith('/desc'):
                continue
            desc = tar.extractfile(member).read().decode('utf-8', errors='replace')
            name = re.search(r'^%NAME%\n(.+)$', desc, re.MULTILINE)
            version = re.search(r'^%VERSION%\n(.+)$', desc, re.MULTILINE)
            if name and version:
                versions[name.group(1).removeprefix(prefix)] = version.group(1)
    return versions


def published_versions() -> tuple[dict[str, dict[str, str]], list[str]]:
    """The package versions of the published repositories, by environment, and the errors.

    Reads natron.db from each zip of the windows-mingw-package-repo release that
    windows_pacman_repo_version.txt names; an environment whose zip can't be read is left out,
    with an error.
    """
    version = (MINGW_DIR / 'windows_pacman_repo_version.txt').read_text(encoding='utf-8').strip()
    published, errors = {}, []
    for env, (zip_name, prefix) in PUBLISHED_REPOS.items():
        url = PUBLISHED_REPO_URL + zip_name.format(version=version)
        try:
            with zipfile.ZipFile(io.BufferedReader(_HttpRangeReader(url), 1 << 16)) as archive:
                published[env] = parse_repo_db(archive.read('natron.db'), prefix)
        except (OSError, KeyError, ValueError, TypeError, AttributeError,
                http.client.HTTPException, zipfile.BadZipFile, tarfile.TarError) as e:
            # whatever the server or the zip did: compare with the tree, and say so
            errors.append(f'{env} ({zip_name.format(version=version)}): '
                          f'{type(e).__name__}: {e}')
    return published, errors


def check_msys2(upstream: pathlib.Path,
                published: dict[str, dict[str, str]] | None = None) -> list[Finding]:
    """Compares each MSYS2 overlay and Natron-only package with MSYS2's.

    `published` has the versions of the published repositories, by environment (see
    published_versions): what CI installs, compared with the tree and, for the overlays, with
    MSYS2's.
    """
    published = published or {}
    findings = []
    overrides = repo_overrides()
    for directory, variables, is_overlay in mingw_packages():
        finding = Finding(f'MSYS2 {directory}', 'overlay' if is_overlay else 'Natron-only',
                          pkgbuild_version(variables), 'none')
        findings.append(finding)
        name = variables.get('pkgname', '').removeprefix(f'{MINGW_PREFIX}-')
        finding.published = {env: versions[name] for env, versions in published.items()
                             if name in versions}
        for env, version in finding.published.items():
            if version != finding.ours:
                finding.actions.append(f'the published {env} repository has {version}: rebuild '
                                       'and publish it (bump windows_pacman_repo_version.txt)')
        up_name = mingw_upstream_dir(directory, variables, is_overlay)
        up_pkgbuild = upstream / up_name / 'PKGBUILD' if up_name else None
        if up_pkgbuild is None or not up_pkgbuild.is_file():
            if is_overlay:
                finding.actions.append('MSYS2 dropped the package: rename ours to a Natron-only '
                                       'package')
            continue
        finding.upstream = pkgbuild_version(parse_pkgbuild(up_pkgbuild))
        if not is_overlay:
            finding.kind = f'Natron-only (tracks {up_name})'
            ours_ver = variables.get('pkgver', '?')
            up_ver = finding.upstream.rsplit('-', 1)[0]
            if variables.get('pkgname', '').endswith('-git'):
                finding.notes.append('git snapshot, not compared')
            else:
                order = rpmvercmp(ours_ver, up_ver)
                text = (MINGW_DIR / directory / 'PKGBUILD').read_text(encoding='utf-8')
                if order < 0 and _KEEP_EQUAL.search(text):
                    finding.actions.append(f"MSYS2 has {up_ver}, and this package keeps pkgver "
                                           "equal to MSYS2's (its PKGBUILD says so): update it")
                else:
                    finding.notes.append('MSYS2 newer' if order < 0 else
                                         'same version' if order == 0 else 'ours newer')
            continue
        if vercmp(finding.ours, finding.upstream) <= 0:
            finding.actions.append("MSYS2's is not older, so it is installed instead of ours: "
                                   "rebase ours on it (pkgrel above MSYS2's), or delete ours if "
                                   'MSYS2 has the fix')
        for env, version in finding.published.items():
            if version != finding.ours and vercmp(version, finding.upstream) <= 0:
                finding.actions.append(f"the published {env} package is not newer than MSYS2's: "
                                       "CI installs MSYS2's")
        orig = MINGW_DIR / directory / 'PKGBUILD.orig'
        if not filecmp.cmp(orig, up_pkgbuild, shallow=False):
            finding.actions.append('PKGBUILD.orig stale: ' + summarize_diff(orig, up_pkgbuild))
        files = compare_files(MINGW_DIR / directory, upstream / up_name, {'PKGBUILD'})
        if files:
            finding.actions.append('files: ' + ', '.join(files))
        if directory.removeprefix(f'{MINGW_PREFIX}-') not in overrides:
            finding.actions.append('not in NATRON_REPO_OVERRIDES (natron_repo_common.sh), so '
                                   'never installed')
        cap = capped(finding.name)
        if cap is not None:
            # MSYS2's package wins once it is newer than ours: past the cap, that is a G49 breach
            for who, version in (('ours', finding.ours), ("MSYS2's", finding.upstream)):
                if exceeds_cap(version, cap[1]):
                    finding.actions.append(f'{who} is past the {cap[0]} cap ({cap[1]}.x, '
                                           f'{VFX_PLATFORM_YEAR})')
        if not finding.actions:
            finding.notes.append('ours wins')
    return findings


def report(findings: list[Finding], heads: dict[str, str], published_errors: list[str]) -> str:
    """The Markdown report: one table per platform, then the items that need action."""
    out = ['# Overlay check', '',
           'Upstream: ' + ', '.join(f'[{k}]({u}) `{heads[k]}`' for k, u in
                                    (('macports-ports', MACPORTS_URL),
                                     ('MINGW-packages', MSYS2_URL))) + '.', '']
    msys2_legend = ('Versions are [epoch:]pkgver-pkgrel: "ours" is the PKGBUILD in the tree, '
                    '"published" the package of the published repository that CI installs '
                    '(windows_pacman_repo_version.txt), "MSYS2" the PKGBUILD on MSYS2\'s master '
                    'branch (its binary package can lag behind).')
    if published_errors:
        msys2_legend += (' The published repository could not be read, so these environments are '
                         'compared with the tree only: ' + '; '.join(published_errors) + '.')
    for platform, title, columns, legend in (
            ('MacPorts', 'MacPorts (tools/MacPorts)', ['Ours', 'Upstream'],
             "Versions are the main port's version_revision: a change in a subport (such as one "
             "of qt5's modules) shows only in the status."),
            ('MSYS2', 'Windows, MSYS2 (tools/MINGW-packages)', ['Ours', 'Published', 'MSYS2'],
             msys2_legend)):
        header = ['Package', 'Kind'] + columns + ['Status']
        out += [f'## {title}', '', legend, '', '| ' + ' | '.join(header) + ' |',
                '|' + '---|' * len(header)]
        for f in findings:
            if not f.name.startswith(platform + ' '):
                continue
            status = '; '.join([f'**{a}**' for a in f.actions] + f.notes) or 'ok'
            versions = [f.ours, f.upstream]
            if platform == 'MSYS2':
                versions.insert(1, ', '.join(f'{env} {v}' for env, v in f.published.items())
                                or '-')
            cells = [f.name.split(' ', 1)[1], f.kind] + versions + [status]
            out.append('| ' + ' | '.join(c.replace('|', '\\|') for c in cells) + ' |')
        out.append('')
    out += ['## Needs action', '', checklist(findings) or 'Nothing.', '']
    return '\n'.join(out)


def check_sh_lines(findings: list[Finding]) -> str:
    """The MacPorts findings as tools/MacPorts/check.sh prints them: one line per note
    ("note: ..."), then per action ("PORT: ..."), then the commands that fix them ("$ ...")."""
    out = []
    for f in findings:
        port = f.name.split(' ', 1)[1]
        for note in f.notes:
            if note.startswith('pinned '):
                held = ('pinned ahead of upstream' if note == 'pinned ahead' else
                        'held at an older version' if note == 'pinned older' else note)
                out.append(f'note: {port} is {held} (ours {f.ours}, upstream {f.upstream})'
                           f'{": " + f.why if f.why else ""}')
            else:
                out.append(f'note: {port}: {note}')
        out += [f'{port}: {action}' for action in f.actions]
        if f.action:
            out += [f'$ {command}' for command in f.commands]
    return '\n'.join(out)


def checklist(findings: list[Finding]) -> str:
    """The items that need action, as a Markdown checklist, with the versions of the tables."""
    lines = []
    for f in findings:
        if not f.action:
            continue
        if f.name == PUBLISHED_FINDING:
            versions = ''
        elif f.name.startswith('MSYS2 '):
            published = ''.join(f', published {env} {v}' for env, v in f.published.items())
            versions = f' (ours {f.ours}{published}, MSYS2 {f.upstream})'
        else:
            versions = f' (ours {f.ours}, upstream {f.upstream})'
        lines.append(f'- [ ] {f.name}{versions}: {"; ".join(f.actions + f.notes)}')
    return '\n'.join(lines)


def run(upstream: pathlib.Path | None, checklist_path: pathlib.Path | None) -> int:
    """Clones upstream, prints the report, writes the checklist; returns 0 or 1 (see main)."""
    with tempfile.TemporaryDirectory(prefix='check-overlays.') as tmp:
        base = upstream or pathlib.Path(tmp)
        base.mkdir(parents=True, exist_ok=True)
        mingw_dirs = sorted({d for d in (mingw_upstream_dir(*p) for p in mingw_packages()) if d})
        heads = {
            'macports-ports': sparse_clone(MACPORTS_URL, base / 'macports-ports',
                                           macports_ports()),
            'MINGW-packages': sparse_clone(MSYS2_URL, base / 'MINGW-packages', mingw_dirs),
        }
        published, published_errors = published_versions()
        findings = (check_macports(base / 'macports-ports') +
                    check_msys2(base / 'MINGW-packages', published))
    if published_errors:
        # else the check of what CI installs would stop working unnoticed
        findings.append(Finding(PUBLISHED_FINDING, 'published', '-', '-', [
            'could not be read, so the Windows packages were compared with the tree only: ' +
            '; '.join(quote(e, 200) for e in published_errors)]))
    print(report(findings, heads, published_errors))
    if checklist_path:
        checklist_path.write_text(checklist(findings) + '\n', encoding='utf-8')
    return 1 if any(f.action for f in findings) else 0


# the first line of run_tree's output on an old ports tree, which check.sh looks for
TREE_OLDER_WARNING = 'warning: the ports tree is older than the overlay'


def run_tree(tree: pathlib.Path, ports: list[str] | None) -> int:
    """Compares the MacPorts overlay (or `ports`) with the ports tree `tree`, as check.sh prints
    it (check_sh_lines); returns 0, or 1 if something needs action."""
    findings = check_macports(tree, ports)
    older = sum(f.older_tree for f in findings)
    if older:
        # the tree is one snapshot: the other ports' differences may come from its age too (a
        # revision in a subport, which older_tree can't see), and their commands would go back
        newer = '1 Portfile.orig is' if older == 1 else f'{older} Portfile.orig files are'
        print(f"{TREE_OLDER_WARNING} ({newer} newer): run 'sudo port selfupdate' and check "
              'again; no commands printed')
        for f in findings:
            f.commands = []
    text = check_sh_lines(findings)
    if text:
        print(text)
    return 1 if any(f.action for f in findings) else 0


def main() -> int:
    """Exit status: 0 if nothing needs action, 1 if something does, 2 on any error."""
    parser = argparse.ArgumentParser(description=__doc__.split('\n', 1)[0])
    parser.add_argument('--upstream', type=pathlib.Path,
                        help='directory for the upstream clones (kept and reused)')
    parser.add_argument('--checklist', type=pathlib.Path,
                        help='also write the items that need action to this file')
    parser.add_argument('--macports-tree', type=pathlib.Path,
                        help="compare the MacPorts overlay only, with this ports tree (that of "
                             "`port selfupdate`), as tools/MacPorts/check.sh prints it")
    parser.add_argument('--port', action='append', metavar='CATEGORY/PORT',
                        help='with --macports-tree: only this overlay port (repeated: these)')
    args = parser.parse_args()
    if args.port and not args.macports_tree:
        parser.error('--port needs --macports-tree')
    try:
        if args.macports_tree:
            return run_tree(args.macports_tree, args.port)
        return run(args.upstream, args.checklist)
    except subprocess.CalledProcessError as e:
        print(f'Error: {" ".join(e.cmd)} failed:\n{e.stderr}', file=sys.stderr)
    except Exception:  # pylint: disable=broad-except  # 1 must only mean "action needed"
        traceback.print_exc()
    return 2


if __name__ == '__main__':
    sys.exit(main())
