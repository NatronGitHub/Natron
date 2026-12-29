#!/usr/bin/env python3
"""Report which MSYS2 packages of the Windows SDK a Natron portable zip uses.

The Windows SDK is the MSYS2 environment of the build (UCRT64 or
CLANGARM64): MSYS2's packages and those of Natron's package repository
(tools/MINGW-packages), installed by the natron-build-deps meta-packages.
Only the packages of that environment (--package-prefix, the
MINGW_PACKAGE_PREFIX: mingw-w64-ucrt-x86_64-...) are counted, not the MSYS
tools (bash, make...).

A package is used when the zip bundles or links one of its DLLs or programs
(ntldd: the DLLs that each PE file of the zip imports; matched by file name,
case-insensitively, with the files of `pacman -Ql`, the list that
`pacman -Qo` searches), when the build uses its data or static libraries
(BUILD_INPUT_PACKAGES), or when the build scripts run one of its tools
(TOOL_PACKAGES), with those tools' dependencies. Every other package is
reported with the shortest chain of dependencies (`pacman -Qi`: Depends On,
through Provides) from an explicitly installed package, apart from the
meta-packages, which have no files (natron-build-deps-*). See
sdk_usage_common.py.

The report is Markdown, on the standard output or in --output. The script
only reports: its exit status is 0 unless it can't run.

Limits:
- A DLL that the program loads at run time without importing it (a Qt or
  GdkPixbuf plug-in, a Python extension) counts only when the zip bundles
  it.

Usage:
    sdk_usage_windows.py --package-prefix PREFIX [--pacman PROG]
                         [--ntldd PROG] [--output FILE] ZIP|DIR
Example (in the MSYS2 shell of the build):
    python3 -I tools/utils/sdk_usage_windows.py \
        --package-prefix "$MINGW_PACKAGE_PREFIX-" Natron-...-Windows-x86_64.zip
"""

import argparse
import collections
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
# pylint: disable=wrong-import-position
import sdk_usage_common as common  # noqa: E402

# Packages (without the prefix) whose tools the build scripts run, and
# where; a tuple lists alternatives (the compiler of each environment).
TOOL_PACKAGES = {
    ('gcc', 'clang'): 'compiles Natron and the plug-ins (UCRT64: gcc,'
                      ' CLANGARM64: clang)',
    'cmake': 'builds Natron and the plug-ins (tools/jenkins/build-natron.sh,'
             ' build-plugins.sh)',
    'ninja': 'the CMake generator of those builds',
    'pkgconf': 'pkg_check_modules in the CMake builds',
    'ntldd': 'the DLLs to bundle (tools/jenkins/genDllVersions.sh)',
    'python-sphinx': 'sphinx-build, the documentation in the zip'
                     ' (tools/jenkins/gen-natron-doc.sh)',
    'wget': 'downloads in tools/jenkins/build-Windows-installer.sh',
    'llvm-tools': 'llvm-config, which shiboken2 runs to find Clang\'s'
                  ' built-in headers when it generates the Python bindings'
                  ' (its compilersupport.cpp)',
}

# Packages (without the prefix) whose files the build uses and the zip
# doesn't link: data, headers, static libraries, and the -lgpl variants of
# the COMMERCIAL builds.
BUILD_INPUT_PACKAGES = {
    'gtest': 'Google Test, for Natron\'s Tests.exe (not shipped)',
    'poppler-data': 'share/poppler, copied by'
                    ' tools/jenkins/build-Windows-installer.sh',
    'osmesa': 'the static OSMesa and LLVM, linked into Shadertoy.ofx'
              ' (tools/jenkins/build-plugins.sh)',
    'natron_boost': 'Boost\'s headers (its DLLs count when bundled)',
    'natron_imagemagick': 'the static ImageMagick 7 linked into'
                          ' openfx-arena\'s Arena.ofx (MAGICK7_PREFIX,'
                          ' tools/jenkins/common.sh)',
    'natron_libraw-lgpl': 'COMMERCIAL builds (common.sh), not made in CI',
    'natron_ffmpeg-lgpl': 'COMMERCIAL builds (common.sh), not made in CI',
    'natron_libheif-lgpl': 'COMMERCIAL builds (common.sh), not made in CI',
    'natron_libtiff-lgpl': 'COMMERCIAL builds (common.sh), not made in CI',
}

_PE_SUFFIXES = ('.dll', '.exe', '.pyd', '.ofx')
_NTLDD_BATCH = 100
_SIZE = re.compile(r'^([0-9.]+)\s*(B|KiB|MiB|GiB)$')
_UNITS = {'B': 1, 'KiB': 1024, 'MiB': 1024 ** 2, 'GiB': 1024 ** 3}


def is_pe(path):
    """Returns True if the regular file at path is a PE file (MZ)."""
    try:
        with open(path, 'rb') as f:
            return f.read(2) == b'MZ'
    except OSError:
        return False


def _dep_name(dep):
    """Returns the name of a dependency: 'foo>=1.2' -> 'foo'."""
    return re.split(r'[<>=]', dep, maxsplit=1)[0]


def parse_qi(text):
    """Returns {name: {field: value}} from `pacman -Qi` output."""
    packages, current, field = {}, None, None
    for line in text.splitlines():
        if not line.strip():
            current = field = None
            continue
        if line[:1].isspace() and current is not None and field:
            current[field] += ' ' + line.strip()
            continue
        key, sep, value = line.partition(':')
        if not sep:
            continue
        field = key.strip()
        if field == 'Name':
            current = {}
            packages[value.strip()] = current
        if current is not None:
            current[field] = value.strip()
    return packages


def parse_size(text):
    """Returns the bytes of a pacman size: '1.50 MiB' -> 1572864."""
    m = _SIZE.match(text.strip())
    return int(float(m.group(1)) * _UNITS[m.group(2)]) if m else 0


def load_sdk(qi_text, ql_text, prefix):
    """Returns the Sdk of the packages named prefix* in pacman's output.

    Args:
      qi_text: the output of `pacman -Qi`.
      ql_text: the output of `pacman -Ql` ("<package> <path>" lines).
      prefix: the MINGW_PACKAGE_PREFIX and its dash; the packages are
        named without it in the report.
    """
    info = {n: f for n, f in parse_qi(qi_text).items() if n.startswith(prefix)}

    def short(name):
        return name[len(prefix):]

    provider = {}
    for name, fields in info.items():
        provider[name] = name
        for p in fields.get('Provides', 'None').split():
            if p != 'None':
                provider.setdefault(_dep_name(p), name)
    version = {short(n): f.get('Version', '') for n, f in info.items()}
    sizes = {short(n): parse_size(f.get('Installed Size', ''))
             for n, f in info.items()}
    requested = {short(n) for n, f in info.items()
                 if f.get('Install Reason', '').startswith('Explicitly')}
    edges = {}
    for name, fields in info.items():
        deps = {}
        for d in fields.get('Depends On', 'None').split():
            target = provider.get(_dep_name(d))
            if d != 'None' and target and target != name:
                deps[short(target)] = 'lib/run'
        edges[short(name)] = deps
    files = collections.defaultdict(list)
    binary = collections.defaultdict(list)
    for line in ql_text.splitlines():
        name, _, path = line.partition(' ')
        if name in info and path and not path.endswith('/'):
            files[short(name)].append(path)
            if path.lower().endswith(_PE_SUFFIXES):
                binary[short(name)].append(path)
    return common.Sdk(version, dict(files), sizes, dict(binary), edges,
                      requested, key=lambda p: os.path.basename(p).lower())


def ntldd_imports(files, ntldd='ntldd', run=subprocess.run):
    """Returns the names of the DLLs that files import (ntldd)."""
    names = set()
    for i in range(0, len(files), _NTLDD_BATCH):
        out = run([ntldd] + files[i:i + _NTLDD_BATCH], capture_output=True,
                  text=True, encoding='utf-8', errors='replace',
                  check=False).stdout
        for line in out.splitlines():
            if line[:1].isspace() and '=>' in line:
                names.add(line.split('=>', 1)[0].strip())
    return names


def bundle_pe_files(root):
    """Returns the PE files under root, by their suffix and magic."""
    found = []
    for dirpath, _, names in os.walk(root):
        for name in names:
            path = os.path.join(dirpath, name)
            if name.lower().endswith(_PE_SUFFIXES) and is_pe(path):
                found.append(path)
    return sorted(found)


def zip_pe_files(archive, directory):
    """Copies the PE files of a zip into directory.

    Each one goes into a numbered subdirectory, under its own name (short
    paths, whatever the zip's).

    Returns:
      {copy: its path in the zip}.
    """
    copies = {}
    with zipfile.ZipFile(archive) as z:
        for info in z.infolist():
            name = info.filename
            if info.is_dir() or not name.lower().endswith(_PE_SUFFIXES):
                continue
            with z.open(info) as src:
                if src.read(2) != b'MZ':
                    continue
                sub = os.path.join(directory, str(len(copies)))
                os.mkdir(sub)
                copy = os.path.join(sub, os.path.basename(name))
                with open(copy, 'wb') as dst:
                    dst.write(b'MZ')
                    shutil.copyfileobj(src, dst)
            copies[copy] = name
    return copies


def main(argv=None):
    """Writes the report on the zip of the command line; returns 0."""
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('zip', help='the portable zip, or a directory with'
                        ' its contents')
    parser.add_argument('--package-prefix', required=True,
                        help='the packages of the SDK: MINGW_PACKAGE_PREFIX'
                        ' and a dash')
    parser.add_argument('--pacman', default='pacman',
                        help='the pacman program (default %(default)s)')
    parser.add_argument('--ntldd', default='ntldd',
                        help='the ntldd program (default %(default)s)')
    parser.add_argument('--output',
                        help='the report file (default: standard output)')
    args = parser.parse_args(argv)

    def pacman(option):
        # (LC_ALL=C: pacman translates the field names of -Qi)
        return subprocess.run([args.pacman, option], capture_output=True,
                              text=True, encoding='utf-8', errors='replace',
                              env=dict(os.environ, LC_ALL='C'),
                              check=True).stdout

    try:
        sdk = load_sdk(pacman('-Qi'), pacman('-Ql'), args.package_prefix)
    except (OSError, subprocess.CalledProcessError) as e:
        # (a missing or failing pacman)
        print('::error::sdk_usage_windows.py: %s' % e, file=sys.stderr)
        return 2
    try:
        if os.path.isfile(args.zip):
            with tempfile.TemporaryDirectory(prefix='sdk-usage-zip.') as tmp:
                copies = zip_pe_files(args.zip, tmp)
                references = ntldd_imports(sorted(copies), args.ntldd)
            bundle_files = sorted(copies.values())
        else:
            files = bundle_pe_files(args.zip)
            references = ntldd_imports(files, args.ntldd)
            bundle_files = [os.path.relpath(f, args.zip) for f in files]
    except OSError as e:
        # (a missing ntldd)
        print('::error::sdk_usage_windows.py: %s' % e, file=sys.stderr)
        return 2
    result = common.analyze(sdk, bundle_files, references, TOOL_PACKAGES,
                            BUILD_INPUT_PACKAGES)
    preamble = [
        'The packages are those of `pacman -Qi` named %s... (without that'
        ' prefix here), their files those of `pacman -Ql`.'
        % args.package_prefix]
    text = common.report(
        'Windows SDK packages used by %s'
        % os.path.basename(args.zip.rstrip('/\\')),
        sdk, result, preamble, 'sdk_usage_windows.py')
    if args.output:
        with open(args.output, 'w', encoding='utf-8') as f:
            f.write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main())
