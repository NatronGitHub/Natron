#!/usr/bin/env python3
"""Unit tests of sdk_usage_linux.py (and sdk_usage_common.py), on a small
fake SDK with a fake readelf.

Run from anywhere:
    python3 -m unittest discover -s tools/utils -p 'test_*.py'
"""

import importlib.util
import lzma
import os
import re
import stat
import sys
import tarfile
import tempfile
import unittest

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, _HERE)


def _load_module():
    # the script is not in a package: load it from its file
    spec = importlib.util.spec_from_file_location(
        'sdk_usage_linux', os.path.join(_HERE, 'sdk_usage_linux.py'))
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


su = _load_module()

_SDK = '/opt/Natron-sdk'
_LOG = _SDK + '/var/log/Natron-Linux-x86_64-SDK'
_ELF = b'\x7fELF' + b'\0' * 60

# step: {path: NEEDED entries (None: not an ELF file)}; the steps are built
# in this order (their manifests get increasing times)
_STEPS = [
    ('zlib', {_SDK + '/lib/libz.so.1': ['libc.so.6'],
              _SDK + '/lib/pkgconfig/zlib.pc': None}),
    ('libpng', {_SDK + '/lib/libpng16.so.16': ['libz.so.1', 'libc.so.6'],
                _SDK + '/lib/pkgconfig/libpng.pc': None,
                _SDK + '/bin/pngfix': ['libpng16.so.16']}),
    ('curl', {_SDK + '/lib/libcurl.so.4': ['libz.so.1']}),
    ('cmake', {_SDK + '/bin/cmake': ['libcurl.so.4']}),
    ('perl', {_SDK + '/bin/perl': ['libc.so.6']}),
    ('libxml2', {_SDK + '/lib/libxml2.so.2': ['libz.so.1'],
                 _SDK + '/lib/pkgconfig/libxml-2.0.pc': None}),
    ('libxslt', {_SDK + '/lib/libxslt.so.1': ['libxml2.so.2'],
                 _SDK + '/lib/pkgconfig/libxslt.pc': None}),
    ('poppler-data', {_SDK + '/share/poppler/cMap/x': None}),
    # rewrites libz.so.1 (the newest manifest wins)
    ('zlib-again', {_SDK + '/lib/libz.so.1': ['libc.so.6']}),
]
_PC = {
    _SDK + '/lib/pkgconfig/libpng.pc': 'Name: libpng\nRequires: zlib\n',
    _SDK + '/lib/pkgconfig/libxslt.pc':
        'Name: libxslt\nRequires.private: libxml-2.0 >= 2.9, zlib\n',
}

_FAKE_READELF = '''#!/bin/sh
# prints, for each file, its NEEDED entries from FILE.needed (one per line)
for f in "$@"; do
    case $f in -*) continue ;; esac
    echo "File: $f"
    if [ -f "$f.needed" ]; then
        while read -r lib; do
            echo "  0x0000000000000001 (NEEDED)  Shared library: [$lib]"
        done < "$f.needed"
    fi
done
'''


def _write_elf(path, needed):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(_ELF)
    with open(path + '.needed', 'w', encoding='utf-8') as f:
        f.write(''.join(lib + '\n' for lib in needed))


class LinuxTest(unittest.TestCase):

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = os.path.join(self._tmp.name, 'root')
        log = self.root + _LOG
        os.makedirs(log)
        for i, (step, files) in enumerate(_STEPS):
            for path, needed in files.items():
                disk = self.root + path
                if needed is None:
                    os.makedirs(os.path.dirname(disk), exist_ok=True)
                    with open(disk, 'w', encoding='utf-8') as f:
                        f.write(_PC.get(path, 'data\n'))
                else:
                    _write_elf(disk, needed)
            listing = os.path.join(log, step + '-files.txt.xz')
            with lzma.open(listing, 'wt', encoding='utf-8') as f:
                # a directory and the step's own log, as find lists them
                f.write(_SDK + '/lib\n' + _LOG + '/' + step + '.log\n')
                f.write(''.join(p + '\n' for p in files))
            os.utime(listing, (1000 + i, 1000 + i))
        # a symbolic link to a library, listed by its step, and a file of no
        # manifest
        os.symlink('libpng16.so.16', self.root + _SDK + '/lib/libpng.so')
        with lzma.open(os.path.join(log, 'libpng-files.txt.xz'), 'at',
                       encoding='utf-8') as f:
            f.write(_SDK + '/lib/libpng.so\n')
        os.utime(os.path.join(log, 'libpng-files.txt.xz'), (1001, 1001))
        with open(self.root + _SDK + '/lib/stray.h', 'w',
                  encoding='utf-8') as f:
            f.write('/* no manifest */\n')
        self.readelf = os.path.join(self._tmp.name, 'readelf')
        with open(self.readelf, 'w', encoding='utf-8') as f:
            f.write(_FAKE_READELF)
        os.chmod(self.readelf, stat.S_IRWXU)
        # the archive: libpng and libxslt bundled, a program that links
        # libcurl (not bundled) and the system's libc
        self.bundle = os.path.join(self._tmp.name, 'Natron-x-Linux')
        _write_elf(self.bundle + '/lib/libpng16.so.16', ['libz.so.1'])
        _write_elf(self.bundle + '/lib/libz.so.1', [])
        _write_elf(self.bundle + '/bin/Natron',
                   ['libpng16.so.16', 'libcurl.so.4', 'libc.so.6'])
        with open(self.bundle + '/Resources.txt', 'w',
                  encoding='utf-8') as f:
            f.write('not ELF\n')

    def tearDown(self):
        self._tmp.cleanup()

    def load(self):
        return su.load_sdk(self.root, _SDK, self.readelf)

    def test_manifests(self):
        sdk, unowned, _ = self.load()
        self.assertEqual(
            sdk.packages(),
            ['cmake', 'curl', 'libpng', 'libxml2', 'libxslt', 'perl',
             'poppler-data', 'zlib', 'zlib-again'])
        # the newest manifest owns a file that two list
        self.assertEqual(sdk.files['zlib-again'], [_SDK + '/lib/libz.so.1'])
        self.assertEqual(sdk.files['zlib'], [_SDK + '/lib/pkgconfig/zlib.pc'])
        # no directory, no log; the symbolic link is a binary file
        self.assertIn(_SDK + '/lib/libpng.so', sdk.binary['libpng'])
        self.assertNotIn(_SDK + '/lib', sdk.files['libpng'])
        # stray.h and the 8 .needed files of the fake readelf
        self.assertEqual(unowned, 1 + 8)

    def test_edges(self):
        sdk, _, _ = self.load()
        self.assertEqual(sdk.edges['libpng'],
                         {'zlib-again': 'lib', 'zlib': 'build'})
        self.assertEqual(sdk.edges['cmake'], {'curl': 'lib'})
        self.assertEqual(sdk.edges['libxslt'],
                         {'libxml2': 'lib', 'zlib': 'build'})

    def analyze(self, sdk_build=None):
        sdk, _, _ = self.load()
        files = su.bundle_elf_files(self.bundle)
        needed = su.readelf_needed(files, self.readelf)
        refs = {lib for libs in needed.values() for lib in libs}
        return sdk, su.common.analyze(
            sdk, [os.path.relpath(f, self.bundle) for f in files], refs,
            su.TOOL_STEPS, su.BUILD_INPUT_STEPS, sdk_build)

    def test_sdk_build_steps(self):
        _, r = self.analyze(su.SDK_BUILD_STEPS)
        self.assertEqual(r.used['perl'],
                         ['builds the SDK: ' + su.SDK_BUILD_STEPS['perl']])
        self.assertEqual(sorted(r.unused), ['libxml2', 'libxslt', 'zlib'])
        # the table's steps that this SDK doesn't have
        self.assertIn('meson', r.not_found)
        self.assertEqual(r.meta, [])

    def test_qt6_sdk_tool(self):
        # the Qt 6 SDK's pyside6 step is the bindings generator's tool step,
        # as pyside2 is in the Qt 5 SDK
        log = self.root + _LOG
        _write_elf(self.root + _SDK + '/bin/shiboken6', ['libxslt.so.1'])
        listing = os.path.join(log, 'pyside6-files.txt.xz')
        with lzma.open(listing, 'wt', encoding='utf-8') as f:
            f.write(_SDK + '/bin/shiboken6\n')
        os.utime(listing, (2000, 2000))
        sdk, _, _ = self.load()
        r = su.common.analyze(sdk, [], set(), su.TOOL_STEPS, {})
        self.assertIn('needed by tool pyside6 -> libxslt', r.used['libxslt'])
        self.assertTrue(r.used['pyside6'][0].startswith('tool: '))
        self.assertNotIn('pyside2 or pyside6', r.not_found)

    def test_sdk_build_steps_are_steps(self):
        # every entry names a step that build-Linux-sdk.sh builds
        script = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                              '..', 'jenkins', 'include', 'scripts',
                              'build-Linux-sdk.sh')
        with open(script, encoding='utf-8') as f:
            steps = set(re.findall(r'^build ([\w.+-]+)', f.read(), re.M))
        self.assertEqual(sorted(set(su.SDK_BUILD_STEPS) - steps), [])

    def test_empty_step_is_unused(self):
        # a step with an empty manifest is a removal candidate, not a
        # meta-package (those exist only on Windows)
        sdk, _, _ = self.load()
        sdk.version['empty'] = '1'
        sdk.files['empty'] = []
        r = su.common.analyze(sdk, [], set(), {}, {})
        self.assertIn('empty', r.unused)
        self.assertEqual(r.meta, [])

    def test_main_errors(self):
        # no readelf; not an SDK: an error, no traceback
        self.assertEqual(su.main(['--root', self.root, '--readelf',
                                  os.path.join(self._tmp.name, 'none'),
                                  self.bundle]), 2)
        self.assertEqual(su.main(['--root', self._tmp.name, '--readelf',
                                  self.readelf, self.bundle]), 2)

    def test_analyze(self):
        _, r = self.analyze()
        self.assertEqual(sorted(r.used), ['cmake', 'curl', 'libpng',
                                          'poppler-data', 'zlib-again'])
        self.assertIn('bundled: libpng16.so.16', r.used['libpng'])
        self.assertIn('bundled: libcurl.so.4', r.used['curl'])
        self.assertIn('needed by tool cmake -> curl', r.used['curl'])
        self.assertTrue(r.used['poppler-data'][0].startswith('build input'))
        # the chains of the unused packages, from a used one
        self.assertEqual(r.unused['zlib'], ['libpng', 'zlib'])
        self.assertIsNone(r.unused['perl'])
        self.assertIsNone(r.unused['libxslt'])
        self.assertEqual(r.unmatched, ['Natron',
                                       'libc.so.6 (linked, not bundled)'])
        self.assertIn('git', r.not_found)

    def test_report(self):
        sdk, r = self.analyze()
        text = su.common.report('Linux SDK packages used by x', sdk, r,
                                ['pre'], 'sdk_usage_linux.py')
        self.assertIn('9 packages in the SDK: 5 used, 4 unused', text)
        self.assertIn('| zlib | 5 B | libpng --build--> zlib | libpng'
                      ' (build) |', text)
        self.assertIn('| perl | 64 B | nothing used depends on it |  |',
                      text)
        self.assertIn('update the tables of sdk_usage_linux.py', text)

    def test_main_on_archive(self):
        archive = os.path.join(self._tmp.name, 'Natron-x-Linux.tar.xz')
        with tarfile.open(archive, 'w:xz') as tar:
            tar.add(self.bundle, arcname='Natron-x-Linux')
        out = os.path.join(self._tmp.name, 'report.md')
        self.assertEqual(su.main(['--root', self.root, '--readelf',
                                  self.readelf, '--output', out, archive]), 0)
        with open(out, encoding='utf-8') as f:
            text = f.read()
        self.assertTrue(text.startswith('# Linux SDK packages used by'
                                        ' Natron-x-Linux.tar.xz\n'))
        self.assertIn('| libpng | ', text)
        self.assertIn('9 files of the SDK', text)


if __name__ == '__main__':
    unittest.main()
