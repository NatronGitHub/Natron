#!/usr/bin/env python3
"""Check that the copies of a source patch in the SDK definitions agree.

The three SDKs patch the same libraries with the same patches, each from its own directory: the
macOS SDK's MacPorts overlay (tools/MacPorts/<category>/<port>/files/), the Windows SDK's MSYS2
packages (tools/MINGW-packages/<package>/) and the Linux SDK (tools/jenkins/include/patches/). A
patch can't be shared: each tool wants it in its own directory, applies it at its own -p level, and
the Linux copies are part of the Linux SDK's build key. So a patch that two of them apply exists in
several copies, under one file name, and an edit of one copy must reach the others.

This script compares, for every *.diff and *.patch file name found more than once under those
directories (Portfile.patch and PKGBUILD.patch, the overlays' own diffs, excepted), the copies'
changes. Same-name patches inside one tree are compared too (e.g. the patches that MacPorts'
opencolorio and opencolorio1 share): a generic name used by two unrelated ports needs a rename or
a KNOWN_DIFFERENCES entry. From each copy, what comes before the first "diff " line or file
header (a description or git's mail header) and after git's "-- " signature is dropped, and so
are the "diff " and "index " lines, the "a/" and "b/" prefixes and the ".orig" suffixes of the
file names, the dates after them, and the function names of the "@@" lines. A file header is a
"--- " line followed by a "+++ " line: a hunk's removed "-- text" line is not one.
KNOWN_DIFFERENCES lists the names whose copies differ on purpose, or until a decision, each with
its reason.

Usage: tools/check_patch_copies.py [ROOT]   (ROOT: the Natron source tree, default: this one)
Exit status: 0 if every name's copies agree, 1 if some differ (listed, with a diff), 2 on a usage
error. Test: tools/test_check_patch_copies.py.
"""

import collections
import difflib
import os
import re
import sys

TREES = ('tools/MacPorts', 'tools/MINGW-packages', 'tools/jenkins/include/patches')
# the overlays' own diffs against upstream's files, one per package: never copies of each other
OWN_DIFFS = frozenset(('Portfile.patch', 'PKGBUILD.patch'))
# file name: why its copies differ
KNOWN_DIFFERENCES = {
    # MacPorts' python311 and python313 ports patch two Python versions' sources: the same names,
    # not the same lines (the files come from MacPorts' own ports, see their Portfile.orig)
    'configure-disable-libb2.patch':
        "python311's and python313's copies patch the configure scripts of two Python versions",
    'configure-disable-libuuid.patch':
        "python311's and python313's copies patch the configure scripts of two Python versions",
    'patch-configure.diff':
        "python311's and python313's copies patch the configure scripts of two Python versions",
    'patch-openssl4.diff':
        "python311's and python313's copies patch the sources of two Python versions",
    'patch-Makefile.diff':
        "MacPorts' generic name, used by two unrelated ports (giflib6 and libvpx)",
}

_PATH_LINE = re.compile(r'^(---|\+\+\+) (\S+)')
_HUNK_LINE = re.compile(r'^(@@ -\S+ \+\S+ @@)')
_SIGNATURE_VERSION = re.compile(r'^\d+\.\d+')


def normalize(text):
    """Return the changes of the patch TEXT, without what may differ between its copies."""
    lines = text.split('\n')
    out = []
    started = False
    header = False  # the line is the +++ line of a file header
    for i, line in enumerate(lines):
        following = lines[i + 1] if i + 1 < len(lines) else ''
        # a file header is a "--- " line followed by a "+++ " line: inside a hunk, a removed line
        # "-- text" is "--- text" too, and an added "++ text" is "+++ text"
        starts_header = line.startswith('--- ') and following.startswith('+++ ')
        if not started:
            if not (line.startswith('diff ') or starts_header):
                continue
            started = True
        if line == '-- ' and _SIGNATURE_VERSION.match(following):
            break
        if line.startswith('diff ') or line.startswith('index '):
            continue
        match = _PATH_LINE.match(line) if starts_header or header else None
        header = starts_header
        if match:
            path = match.group(2)
            if path != '/dev/null':
                path = re.sub(r'^[ab]/', '', path)
                path = re.sub(r'\.orig$', '', path)
            out.append('%s %s' % (match.group(1), path))
            continue
        match = _HUNK_LINE.match(line)
        out.append(match.group(1) if match else line)
    while out and not out[-1]:
        out.pop()
    return out


def find_copies(root):
    """Return {file name: [paths relative to ROOT]} of the patch names found more than once."""
    names = collections.defaultdict(list)
    for tree in TREES:
        for dirpath, dirnames, filenames in os.walk(os.path.join(root, tree)):
            dirnames.sort()
            for name in sorted(filenames):
                if name.endswith(('.diff', '.patch')) and name not in OWN_DIFFS:
                    names[name].append(os.path.relpath(os.path.join(dirpath, name), root))
    return {name: paths for name, paths in names.items() if len(paths) > 1}


def check(root, known=None):
    """Return the report lines of the names whose copies differ (empty if all agree)."""
    known = KNOWN_DIFFERENCES if known is None else known
    report = []
    for name, paths in sorted(find_copies(root).items()):
        changes = {}
        for path in paths:
            with open(os.path.join(root, path), encoding='utf-8', errors='replace') as f:
                changes[path] = normalize(f.read())
        first = paths[0]
        differing = [p for p in paths[1:] if changes[p] != changes[first]]
        if not differing:
            if name in known:
                report.append('%s: its copies agree now: remove it from KNOWN_DIFFERENCES' % name)
            continue
        if name in known:
            continue
        report.append('%s: the copies differ (an edit of one must reach the others):' % name)
        for path in differing:
            report.extend('    ' + line for line in difflib.unified_diff(
                changes[first], changes[path], first, path, lineterm=''))
    return report


def main(argv):
    """Check the tree ARGV[1] (default: this script's) and print what differs."""
    if len(argv) > 2:
        print((__doc__ or 'usage: check_patch_copies.py [ROOT]').strip(), file=sys.stderr)
        return 2
    here = os.path.dirname(os.path.abspath(__file__))
    root = argv[1] if len(argv) == 2 else os.path.join(here, '..')
    if not os.path.isdir(os.path.join(root, 'tools')):
        print('%s is not a Natron source tree' % root, file=sys.stderr)
        return 2
    report = check(root)
    for line in report:
        print(line)
    return 1 if report else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
