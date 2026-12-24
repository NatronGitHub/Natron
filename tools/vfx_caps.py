#!/usr/bin/env python3
"""The VFX Reference Platform caps of what Natron ships, and the checks that enforce them.

Release and weekly binaries, and the SDKs they are built with, use no version newer than the one
that the VFX Reference Platform (https://vfxplatform.com/#reference-platform) gives for the year of
the branch's next release (Maintainer Guide, "CI and packages"; CY2027 for 2.6). CAPS is that table
for the components that the platform lists and that Natron or its plug-ins ship. Qt and PySide are
not in it: RB-2.6 ships Qt 5.15 and PySide2, and the Qt 6 SDKs take the latest Qt 6 (the guide's
Qt 6 exception).

Two checks use it:
- `vfx_caps.py tree` reads the versions that the repository pins (the Linux SDK's pkg/*.sh, the
  MacPorts overlay and tools/tart/provision.sh, tools/MINGW-packages), so that a pin past a cap
  fails in CI before any SDK is built (CI runs it through test_vfx_caps.py).
- `vfx_caps.py package --platform P DIR` reads the versions that a package (an app bundle or a
  portable directory) ships, from the names of its files (libOpenEXR-3_5, numpy-2.4.6.dist-info,
  python3.11...), and fails if one is past its cap. The installer scripts run it on each
  platform's package, which also covers what the SDKs take unpinned (MacPorts' OpenEXR, MSYS2's
  packages).
tools/check_overlays.py takes its caps from CAPS too.

A known exception (EXCEPTIONS) is reported as a warning instead of failing; delete it once fixed.

Exit status: 0 if nothing is past its cap, 1 if something is, 2 on a usage error.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

TOOLS_DIR = pathlib.Path(__file__).resolve().parent

VFX_PLATFORM_YEAR = 'CY2027'
# component: the highest version series allowed ("2.6" allows 2.6.x, "2023" 2023.x)
CAPS = {
    'Python': '3.13',
    'Boost': '1.91',
    'Imath': '3.2',
    'NumPy': '2.4',
    'oneTBB': '2023',
    'OpenColorIO': '2.6',
    'OpenEXR': '3.5',
}

# (platform, component, Qt major version of the package): why it is past its cap for now;
# reported, not failed
EXCEPTIONS = {
    # the Windows Qt 5 packages ship the package repository's Python 3.13 (#3149)
    ('windows', 'Python', 6): "the Windows Qt 6 packages (RB-2.7) take MSYS2's Python, which has "
                              'no 3.13 any more',
}
# a package with Qt 6 ships Qt6Core (Qt6Core.dll, libQt6Core.so.6, ...)
_QT6_CORE = re.compile(r'^(?:lib)?Qt6Core\b')

PLATFORMS = ('linux', 'macos', 'windows')


def exceeds_cap(version: str, cap: str) -> bool:
    """Tells whether a version is past a version series ("2.6" caps 2.6.x, "2023" 2023.x).

    Only the leading numeric fields are compared, as many as the cap has: "2.7.0" and "3.0" are
    past "2.6", "2.6.9" and "2.5" are not; a version without numbers is not past anything. A pacman
    epoch ("1:") is not part of the version series.
    """
    numbers = re.findall(r'\d+', re.sub(r'^\d+:', '', version))
    width = len(cap.split('.'))
    if not numbers:
        return False
    series = [int(n) for n in numbers[:width]]
    limit = [int(n) for n in cap.split('.')]
    series += [0] * (width - len(series))
    return series > limit


# Shipped file and directory names that carry a component's version: (component, pattern of the
# name, function of the match giving the version). Boost's libraries carry it only on Linux
# (libboost_serialization.so.1.91.0); TBB's never do (libtbb.so.12), so oneTBB is only in CAPS.
_NAME_RULES = (
    ('Python', re.compile(r'^libpython(3\.\d+)'), lambda m: m.group(1)),
    ('Python', re.compile(r'^python(3)(\d+)\.(?:dll|zip)$', re.I),
     lambda m: f'{m.group(1)}.{m.group(2)}'),
    ('Python', re.compile(r'^python(3\.\d+)$'), lambda m: m.group(1)),  # lib/python3.11
    ('NumPy', re.compile(r'^numpy-(\d+\.\d+[^-]*)\.dist-info$'), lambda m: m.group(1)),
    ('OpenEXR', re.compile(r'^libOpenEXR-(\d+)_(\d+)'), lambda m: f'{m.group(1)}.{m.group(2)}'),
    ('Imath', re.compile(r'^libImath-(\d+)_(\d+)'), lambda m: f'{m.group(1)}.{m.group(2)}'),
    ('OpenColorIO', re.compile(r'^libOpenColorIO(?:\.so)?[._](\d+)[._](\d+)'),
     lambda m: f'{m.group(1)}.{m.group(2)}'),
    ('Boost', re.compile(r'^libboost_\w+\.so\.(\d+\.\d+)'), lambda m: m.group(1)),
)
_FRAMEWORK_VERSION = re.compile(r'Python\.framework/Versions/(3\.\d+)$')


def package_qt(root: pathlib.Path) -> int:
    """The Qt major version of a Linux or Windows package: 6 if it ships Qt6Core, else 5.

    A macOS bundle has QtCore.framework in both versions, so this returns 5 for it.
    """
    return 6 if any(_QT6_CORE.match(path.name) for path in root.rglob('*')) else 5


def package_versions(root: pathlib.Path) -> list[tuple[str, str, str]]:
    """The (component, version, path relative to root) of the capped components under root."""
    found = []
    for path in sorted(root.rglob('*')):
        rel = path.relative_to(root).as_posix()
        match = _FRAMEWORK_VERSION.search(rel)
        if match and path.is_dir():
            found.append(('Python', match.group(1), rel))
            continue
        if path.is_symlink():
            continue  # its target is listed under its own name
        for component, pattern, version in _NAME_RULES:
            match = pattern.match(path.name)
            if match:
                found.append((component, version(match), rel))
                break
    return found


def _shell_values(path: pathlib.Path, variable: str) -> list[str]:
    """The values assigned to a shell variable (VAR=value, at any indentation) in a script."""
    text = path.read_text(encoding='utf-8', errors='replace')
    return re.findall(rf'^\s*{variable}=["\']?([^"\'\s#]+)', text, re.M)


def tree_versions(top: pathlib.Path = TOOLS_DIR.parent) -> list[tuple[str, str, str, str]]:
    """The (platform, component, version, where) of the capped components that the tree pins."""
    sys.path.insert(0, str(TOOLS_DIR))
    import check_overlays  # noqa: E402  (next to this file; it imports this module)
    found = []
    pkg = top / 'tools/jenkins/include/scripts/pkg'
    for script, variable, component in (('boost.sh', 'BOOST_VERSION', 'Boost'),
                                        ('python3.sh', 'PY3_VERSION', 'Python'),
                                        ('ilmbase.sh', 'IMATH_VERSION', 'Imath'),
                                        ('openexr.sh', 'EXR_VERSION', 'OpenEXR'),
                                        ('opencolorio.sh', 'OCIO_VERSION', 'OpenColorIO')):
        for value in _shell_values(pkg / script, variable):
            found.append(('linux', component, value, f'pkg/{script}'))
    macports = top / 'tools/MacPorts'
    for port, component in (('graphics/opencolorio', 'OpenColorIO'), ('python/py-numpy', 'NumPy'),
                            ('lang/python311', 'Python'), ('lang/python313', 'Python')):
        portfile = macports / port / 'Portfile'
        if portfile.is_file():
            version = check_overlays.portfile_version(portfile)
            if version:
                found.append(('macos', component, version[0], f'MacPorts {port}'))
    provision = top / 'tools/tart/provision.sh'
    text = provision.read_text(encoding='utf-8', errors='replace')
    # the Boost port that the DMGs bundle: in bundle_roots, the ports whose files they ship
    roots = re.search(r'^bundle_roots\(\) \{\n(.*?)^\}', text, re.M | re.S)
    shipped = roots.group(1) if roots else ''
    for major, minor in sorted(set(re.findall(r'\bboost(1)(\d\d)\b', shipped))):
        found.append(('macos', 'Boost', f'{major}.{minor}', f'provision.sh boost{major}{minor}'))
    for value in sorted(set(re.findall(r'\bpyver=(3\.\d+)', text))):
        found.append(('macos', 'Python', value, 'provision.sh pyver'))
    mingw = top / 'tools/MINGW-packages'
    for pkgbuild in sorted(mingw.glob('mingw-w64-*/PKGBUILD')):
        variables = check_overlays.parse_pkgbuild(pkgbuild)
        realname = variables.get('_realname', '')
        component = {'boost': 'Boost', 'numpy': 'NumPy', 'openexr': 'OpenEXR', 'imath': 'Imath',
                     'opencolorio': 'OpenColorIO', 'tbb': 'oneTBB'}.get(realname)
        if component is None and re.fullmatch(r'python3\.\d+', realname):
            component = 'Python'
        if component:
            found.append(('windows', component, variables.get('pkgver', ''),
                          f'MINGW-packages {pkgbuild.parent.name}'))
    return found


def judge(platform: str, component: str, version: str, qt: int | None = None) -> str | None:
    """None if version is within its cap, else 'error' or (a known exception) 'warning'.

    qt is the Qt major version of the package (None for the tree's pins, which have no exception).
    """
    cap = CAPS.get(component)
    if cap is None or not exceeds_cap(version, cap):
        return None
    return 'warning' if (platform, component, qt) in EXCEPTIONS else 'error'


def report(rows: list[tuple[str, str, str, str]], qt: int | None = None) -> int:
    """Prints a line per component past its cap (GitHub annotations); returns the exit status."""
    status = 0
    seen = set()
    for platform, component, version, where in rows:
        level = judge(platform, component, version, qt)
        if level is None or (platform, component, version) in seen:
            continue  # one line per version past its cap, with the first file that has it
        seen.add((platform, component, version))
        why = f' ({EXCEPTIONS[(platform, component, qt)]})' if level == 'warning' else ''
        print(f'::{level}::{platform}: {component} {version} ({where}) is past the '
              f'{VFX_PLATFORM_YEAR} cap {CAPS[component]}.x of the VFX Reference Platform{why}')
        if level == 'error':
            status = 1
    if status == 0:
        print(f'vfx_caps.py: nothing is past its {VFX_PLATFORM_YEAR} cap')
    return status


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n', 1)[0])
    sub = parser.add_subparsers(dest='command', required=True)
    sub.add_parser('tree', help="the versions that the repository's SDK definitions pin")
    package = sub.add_parser('package', help='the versions that a package ships')
    package.add_argument('--platform', choices=PLATFORMS, required=True)
    package.add_argument('directory', type=pathlib.Path)
    args = parser.parse_args(argv)
    if args.command == 'tree':
        return report(tree_versions())
    if not args.directory.is_dir():
        parser.error(f'{args.directory} is not a directory')
    return report([(args.platform, c, v, p) for c, v, p in package_versions(args.directory)],
                  package_qt(args.directory))


if __name__ == '__main__':
    sys.exit(main())
