#!/usr/bin/env python3
"""Report which packages of the Linux SDK a Natron portable archive uses.

The packages of the Rocky Linux 9 SDK are the steps of
tools/jenkins/include/scripts/build-Linux-sdk.sh (pkg/<step>.sh). Each step
records the files that it installed or changed under SDK_HOME (end_build:
SDK_HOME/var/log/Natron-Linux-<arch>-SDK/<step>-files.txt, xz-compressed in
the image), and those install manifests map the SDK's files to its
packages: a file listed by several steps belongs to the step that wrote it
last (the newest manifest).

A package is used when the archive bundles or links one of its ELF files
(readelf -d: their NEEDED entries; matched by file name), when the build
uses its data or static libraries (BUILD_INPUT_STEPS), or when the build
scripts run one of its tools (TOOL_STEPS), with the packages that the ELF
files of those tools link, recursively, or when it only builds the SDK
itself (SDK_BUILD_STEPS: the SDK's build tools, the headers and static
libraries of other steps). Every other package is reported
with the shortest chain of dependencies from a used package: the libraries
that its ELF files link (readelf -d over the SDK), and its pkg-config
Requires (build). See sdk_usage_common.py.

The report is Markdown, on the standard output or in --output. The script
only reports: its exit status is 0 unless it can't run.

Limits:
- A file that a step installed with an older modification time than the
  step's start (an archive extracted with its times, cp -p) is in no
  manifest; the report counts those files.
- The system libraries (Rocky Linux's, outside SDK_HOME) are not SDK
  packages: they are listed with the archive's files of no package.

Usage:
    sdk_usage_linux.py [--root DIR] [--sdk-home DIR] [--readelf PROG]
                       [--output FILE] ARCHIVE|DIR
Example (in the SDK image, the SDK at /opt/Natron-sdk):
    python3 -I tools/utils/sdk_usage_linux.py Natron-...-no-installer.tar.xz
"""

import argparse
import collections
import lzma
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
# pylint: disable=wrong-import-position
import sdk_usage_common as common  # noqa: E402

SDK_HOME = '/opt/Natron-sdk'

# Steps whose tools the build scripts run, and where. The packages that the
# ELF files of those steps link are used too.
TOOL_STEPS = {
    'cmake': 'builds Natron and the plug-ins (tools/jenkins/build-natron.sh,'
             ' build-plugins.sh)',
    'ninja': 'the CMake generator of those builds',
    'pkg-config': 'pkg_check_modules in the CMake builds',
    'git': 'GIT in tools/jenkins/common.sh, for checkout-repository.sh',
    'patchelf': 'sets the RPATHs of the bundled files'
                ' (tools/jenkins/build-Linux-installer.sh)',
    'sphinx': 'sphinx-build, the documentation in the archive'
              ' (tools/jenkins/gen-natron-doc.sh)',
    'xz': 'tar -J, the portable archive (build-Linux-installer.sh)',
    # (pyside6: the Qt 6 SDK's step)
    ('pyside2', 'pyside6'): 'shiboken2 or shiboken6, which generates the'
                            ' Python bindings (SHIBOKEN_EXE in'
                            ' CMakeLists.txt)',
}

# Steps whose files the build uses and the archive doesn't link: data,
# headers-only or static libraries.
BUILD_INPUT_STEPS = {
    'googletest': 'a static library, for Natron\'s Tests program',
    'poppler-data': 'share/poppler, copied by'
                    ' tools/jenkins/build-Linux-installer.sh',
    'osmesa': 'the static OSMesa and LLVM, linked into Shadertoy.ofx'
              ' (tools/jenkins/build-plugins.sh)',
}

# Steps that only build the SDK itself: tools that other steps run, and
# headers or libraries that other steps build with. The package doesn't use
# them, but the SDK can't drop them. An entry needs a use that a pkg/*.sh
# script or a step log (var/log/Natron-Linux-<arch>-SDK/<step>.log.xz) shows,
# not only a comment in build-Linux-sdk.sh; the value says where.
SDK_BUILD_STEPS = {
    'm4': 'autoconf, bison and flex (their configure logs)',
    'texinfo': 'used only by FFmpeg\'s HTML docs (makeinfo, ffmpeg.log),'
               ' which Natron doesn\'t ship (a --disable-doc candidate)',
    'bison': 'Mesa, in the osmesa step (osmesa.log)',
    'flex': 'Mesa, in the osmesa step (osmesa.log)',
    'gperf': 'fontconfig (fontconfig.log)',
    'perl': 'OpenSSL\'s Configure, autoconf, curl, gettext and aom (their'
            ' logs)',
    'autoconf': 'autoreconf in pkg/libraw.sh, pkg/cairo.sh and'
                ' pkg/fribidi.sh',
    'automake': 'autoreconf in pkg/libraw.sh, pkg/cairo.sh and'
                ' pkg/fribidi.sh',
    'libtool': 'libtoolize, which autoreconf runs in pkg/libraw.sh'
               ' (libraw.log)',
    'yasm': 'aom, libvpx and xvid (their logs)',
    'nasm': 'x264, FFmpeg, lame, libjpeg-turbo, dav1d and others (their'
            ' logs)',
    'gettext': 'msgfmt in glib, fontconfig, gdk-pixbuf and others (their'
               ' logs)',
    'meson': 'glib, cairo, pango, harfbuzz, Mesa and other meson builds',
    'shared-mime-info': 'gdk-pixbuf\'s meson dependency (gdk-pixbuf.log)',
    'yaml-cpp': 'OpenColorIO (pkg/opencolorio.sh)',
    'nv-codec-headers': 'FFmpeg\'s NVENC encoders (headers only,'
                        ' ffmpeg.log)',
    'amf-headers': 'FFmpeg\'s AMF encoders (headers only, ffmpeg.log)',
}

_LIST = re.compile(r'^(?P<step>.+)-files\.txt(\.xz)?$')
_NEEDED = re.compile(r'\(NEEDED\)\s+Shared library: \[([^\]]+)\]')
_FILE = re.compile(r'^File: (.+)$')
_READELF_BATCH = 200


def is_elf(path):
    """Returns True if the regular file at path is an ELF file."""
    try:
        with open(path, 'rb') as f:
            return f.read(4) == b'\x7fELF'
    except OSError:
        return False


def read_manifests(logdir):
    """Returns {path: step}, from the <step>-files.txt[.xz] of logdir.

    A path listed by several manifests belongs to the newest one (its
    modification time, then its name).
    """
    lists = []
    for name in os.listdir(logdir):
        m = _LIST.match(name)
        if m:
            path = os.path.join(logdir, name)
            lists.append((os.stat(path).st_mtime, m.group('step'), path))
    owner = {}
    for _, step, path in sorted(lists):
        opener = lzma.open if path.endswith('.xz') else open
        with opener(path, 'rt', encoding='utf-8', errors='replace') as f:
            for line in f:
                line = line.rstrip('\n')
                if line:
                    owner[line] = step
    return owner


def readelf_needed(files, readelf='readelf'):
    """Returns {file: [its NEEDED entries]} (readelf -d)."""
    needed = {}
    for i in range(0, len(files), _READELF_BATCH):
        batch = files[i:i + _READELF_BATCH]
        out = subprocess.run([readelf, '-d', '-W'] + batch,
                             capture_output=True, text=True, encoding='utf-8',
                             errors='replace', check=False).stdout
        current = batch[0] if len(batch) == 1 else None
        for line in out.splitlines():
            m = _FILE.match(line)
            if m:
                current = m.group(1)
                continue
            m = _NEEDED.search(line)
            if m and current is not None:
                needed.setdefault(current, []).append(m.group(1))
    return needed


def pc_requires(path):
    """Returns the modules of a .pc file's Requires and Requires.private."""
    names = []
    try:
        with open(path, encoding='utf-8', errors='replace') as f:
            for line in f:
                key, sep, value = line.partition(':')
                if sep and key.strip() in ('Requires', 'Requires.private'):
                    for word in re.split(r'[\s,]+', value):
                        if word and not re.match(r'^[<>=!]|^[0-9]', word):
                            names.append(word)
    except OSError:
        pass
    return names


def load_sdk(root='/', sdk_home=SDK_HOME, readelf='readelf'):
    """Returns (Sdk, unowned count, unowned size) for the SDK under root."""
    base = os.path.join(root, sdk_home.lstrip('/'))
    logs = os.path.join(base, 'var/log')
    logdir = [os.path.join(logs, d) for d in sorted(os.listdir(logs))
              if re.match(r'^Natron-Linux-.*-SDK$', d)]
    if len(logdir) != 1:
        raise ValueError('no single Natron-Linux-*-SDK in %s: %s'
                         % (logs, logdir))
    owner = read_manifests(logdir[0])
    steps = sorted(set(owner.values()))
    files = collections.defaultdict(list)
    sizes = collections.Counter()
    binary = collections.defaultdict(list)
    pcs = collections.defaultdict(list)
    log_prefix = sdk_home.rstrip('/') + '/var/log/'

    def on_disk(path):
        return os.path.join(root, path.lstrip('/'))

    for path, step in owner.items():
        if path.startswith(log_prefix):
            continue
        try:
            st = os.lstat(on_disk(path))
        except OSError:
            continue
        if os.path.isdir(on_disk(path)) and not os.path.islink(on_disk(path)):
            continue
        files[step].append(path)
        sizes[step] += st.st_size
        if os.path.islink(on_disk(path)):
            if '.so' in os.path.basename(path):
                binary[step].append(path)
        elif is_elf(on_disk(path)):
            binary[step].append(path)
        elif path.endswith('.pc'):
            pcs[step].append(path)
    # the SDK's files that no manifest lists
    unowned, unowned_size = 0, 0
    for dirpath, dirnames, names in os.walk(base):
        rel = '/' + os.path.relpath(dirpath, root).replace(os.sep, '/')
        if (rel + '/').startswith(log_prefix):
            dirnames[:] = []
            continue
        for name in names:
            path = rel + '/' + name
            if path not in owner:
                unowned += 1
                try:
                    unowned_size += os.lstat(
                        os.path.join(dirpath, name)).st_size
                except OSError:
                    pass
    version = {s: '' for s in steps}
    sdk = common.Sdk(version, dict(files), dict(sizes), dict(binary), {}, ())
    # the libraries that each step's ELF files link, and its pkg-config
    # Requires
    elf = sorted(on_disk(p) for paths in binary.values() for p in paths
                 if not os.path.islink(on_disk(p)))
    needed = readelf_needed(elf, readelf)
    edges = collections.defaultdict(dict)
    for step, paths in binary.items():
        for path in paths:
            for lib in needed.get(on_disk(path), ()):
                for dep in sdk.resolve(lib):
                    if dep != step:
                        edges[step][dep] = 'lib'
    pc_owner = {}
    for step, paths in pcs.items():
        for path in paths:
            pc_owner.setdefault(os.path.basename(path), step)
    for step, paths in pcs.items():
        for path in paths:
            for name in pc_requires(on_disk(path)):
                dep = pc_owner.get(name + '.pc')
                if dep and dep != step:
                    edges[step].setdefault(dep, 'build')
    sdk.edges = dict(edges)
    return sdk, unowned, unowned_size


def bundle_elf_files(root):
    """Returns the ELF files under root (no symbolic links)."""
    found = []
    for dirpath, _, names in os.walk(root):
        for name in names:
            path = os.path.join(dirpath, name)
            if not os.path.islink(path) and is_elf(path):
                found.append(path)
    return sorted(found)


def archive_elf_files(archive, directory):
    """Copies the ELF files of a tar archive into directory.

    Each one goes into a numbered subdirectory, under its own name, so that
    names that differ only in case, and the archive's symbolic links, don't
    matter where it is extracted.

    Returns:
      {copy: its path in the archive}.
    """
    copies = {}
    with tarfile.open(archive) as tar:
        for member in tar:
            if not member.isfile():
                continue
            src = tar.extractfile(member)
            if src is None or src.read(4) != b'\x7fELF':
                continue
            sub = os.path.join(directory, str(len(copies)))
            os.mkdir(sub)
            copy = os.path.join(sub, os.path.basename(member.name))
            with open(copy, 'wb') as dst:
                dst.write(b'\x7fELF')
                shutil.copyfileobj(src, dst)
            copies[copy] = member.name
    return copies


def main(argv=None):
    """Writes the report on the archive of the command line; returns 0."""
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('archive', help='the portable archive (.tar.xz), or'
                        ' a directory with its contents')
    parser.add_argument('--root', default='/',
                        help='where the SDK\'s / is (default %(default)s;'
                        ' an extracted SDK archive)')
    parser.add_argument('--sdk-home', default=SDK_HOME,
                        help='SDK_HOME (default %(default)s)')
    parser.add_argument('--readelf', default='readelf',
                        help='the readelf program (default %(default)s)')
    parser.add_argument('--output',
                        help='the report file (default: standard output)')
    args = parser.parse_args(argv)
    try:
        sdk, unowned, unowned_size = load_sdk(args.root, args.sdk_home,
                                              args.readelf)
    except (OSError, ValueError) as e:
        # (a missing readelf, a directory that is not an SDK)
        print('::error::sdk_usage_linux.py: %s' % e, file=sys.stderr)
        return 2
    if os.path.isfile(args.archive):
        with tempfile.TemporaryDirectory(prefix='sdk-usage-archive.') as tmp:
            copies = archive_elf_files(args.archive, tmp)
            needed = readelf_needed(sorted(copies), args.readelf)
        bundle_files = sorted(copies.values())
    else:
        files = bundle_elf_files(args.archive)
        needed = readelf_needed(files, args.readelf)
        bundle_files = [os.path.relpath(f, args.archive) for f in files]
    references = {lib for libs in needed.values() for lib in libs}
    result = common.analyze(sdk, bundle_files, references, TOOL_STEPS,
                            BUILD_INPUT_STEPS, SDK_BUILD_STEPS)
    preamble = [
        'The packages are the steps of build-Linux-sdk.sh, and their files'
        ' those of their install manifests (SDK_HOME/var/log/'
        'Natron-Linux-*-SDK/<step>-files.txt.xz). %d files of the SDK (%s)'
        ' are in no manifest.' % (unowned, common.human(unowned_size)),
        '',
        'The steps that only build the SDK itself are those of the'
        ' SDK_BUILD_STEPS table of sdk_usage_linux.py: the manifests record'
        ' no build dependencies but pkg-config\'s.']
    text = common.report(
        'Linux SDK packages used by %s'
        % os.path.basename(args.archive.rstrip('/')),
        sdk, result, preamble, 'sdk_usage_linux.py')
    if args.output:
        with open(args.output, 'w', encoding='utf-8') as f:
            f.write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main())
