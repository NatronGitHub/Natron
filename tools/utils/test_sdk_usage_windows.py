#!/usr/bin/env python3
"""Unit tests of sdk_usage_windows.py, on fake pacman and ntldd output.

Run from anywhere:
    python3 -m unittest discover -s tools/utils -p 'test_*.py'
"""

import importlib.util
import os
import stat
import subprocess
import sys
import tempfile
import unittest
import zipfile

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, _HERE)


def _load_module():
    # the script is not in a package: load it from its file
    spec = importlib.util.spec_from_file_location(
        'sdk_usage_windows', os.path.join(_HERE, 'sdk_usage_windows.py'))
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


su = _load_module()

_P = 'mingw-w64-ucrt-x86_64-'


def _qi(name, version, depends='None', provides='None', reason='dependency',
        size='1.00 MiB'):
    reason = ('Explicitly installed' if reason == 'explicit'
              else 'Installed as a dependency for another package')
    return ('Name            : %s\nVersion         : %s\n'
            'Provides        : %s\nDepends On      : %s\n'
            'Install Reason  : %s\nInstalled Size  : %s\n\n'
            % (name, version, provides, depends, reason, size))


_QI = ''.join([
    _qi(_P + 'natron-build-deps-qt5', '2026.12-1',
        _P + 'natron-build-deps-common', reason='explicit', size='0.00 B'),
    # a dependency list that wraps onto a second line
    _qi(_P + 'natron-build-deps-common', '2026.11-11',
        _P + 'cmake  ' + _P + 'libpng>=1.6  ' + _P + 'cc  git\n'
        '                  ' + _P + 'poppler-data', size='0.00 B'),
    _qi(_P + 'cmake', '4.2.1-1', _P + 'curl', size='40.50 MiB'),
    _qi(_P + 'curl', '8.24.0-1', _P + 'zlib'),
    _qi(_P + 'libpng', '1.6.53-1', _P + 'zlib', size='512.00 KiB'),
    _qi(_P + 'zlib', '1.3.1-1'),
    _qi(_P + 'gcc', '15.2.0-1', _P + 'gmp', provides=_P + 'cc',
        size='1.20 GiB'),
    _qi(_P + 'gmp', '6.3.0-1'),
    _qi(_P + 'poppler-data', '0.4.12-1'),
    _qi(_P + 'leftover', '1.0-1', reason='explicit'),
    # an MSYS package: not part of the SDK
    _qi('git', '2.52.0-1', 'curl'),
])
_QL = '\n'.join([
    _P + 'cmake /ucrt64/bin/',
    _P + 'cmake /ucrt64/bin/cmake.exe',
    _P + 'curl /ucrt64/bin/libcurl-4.dll',
    _P + 'libpng /ucrt64/bin/libpng16-16.dll',
    _P + 'libpng /ucrt64/include/png.h',
    _P + 'zlib /ucrt64/bin/zlib1.dll',
    _P + 'gcc /ucrt64/bin/gcc.exe',
    _P + 'gmp /ucrt64/bin/libgmp-10.dll',
    _P + 'poppler-data /ucrt64/share/poppler/cMap/x',
    _P + 'leftover /ucrt64/bin/libleftover.dll',
    'git /usr/bin/git.exe',
]) + '\n'


class WindowsTest(unittest.TestCase):

    def test_load(self):
        sdk = su.load_sdk(_QI, _QL, _P)
        self.assertNotIn('git', sdk.version)
        self.assertEqual(sdk.version['cmake'], '4.2.1-1')
        self.assertEqual(sdk.sizes['cmake'], int(40.5 * 1024 ** 2))
        self.assertEqual(sdk.sizes['libpng'], 512 * 1024)
        self.assertEqual(sdk.requested, {'natron-build-deps-qt5', 'leftover'})
        # a versioned dependency, one through Provides (cc), one on the
        # continuation line; not the MSYS package git
        self.assertEqual(
            sorted(sdk.edges['natron-build-deps-common']),
            ['cmake', 'gcc', 'libpng', 'poppler-data'])
        self.assertEqual(sdk.files['libpng'], ['/ucrt64/bin/libpng16-16.dll',
                                               '/ucrt64/include/png.h'])
        self.assertEqual(sdk.binary['libpng'], ['/ucrt64/bin/libpng16-16.dll'])
        # matched case-insensitively
        self.assertEqual(list(sdk.resolve('LIBPNG16-16.DLL')), ['libpng'])

    def test_ntldd(self):
        def run(cmd, **_):
            self.assertEqual(cmd[:1], ['ntldd'])
            out = ''.join('%s:\n\tzlib1.dll =>'
                          ' C:\\msys64\\ucrt64\\bin\\zlib1.dll'
                          ' (0x0000000000400000)\n\tKERNEL32.dll =>'
                          ' C:\\Windows\\SYSTEM32\\KERNEL32.dll (0x1)\n'
                          '\tmissing.dll => not found\n' % f
                          for f in cmd[1:])
            return subprocess.CompletedProcess(cmd, 0, out, '')
        self.assertEqual(su.ntldd_imports(['a.dll', 'b.exe'], run=run),
                         {'zlib1.dll', 'KERNEL32.dll', 'missing.dll'})

    def analyze(self):
        sdk = su.load_sdk(_QI, _QL, _P)
        return sdk, su.common.analyze(
            sdk, ['bin/Natron.exe', 'bin/libpng16-16.dll', 'bin/zlib1.dll'],
            {'KERNEL32.dll', 'zlib1.dll', 'libcurl-4.dll'},
            su.TOOL_PACKAGES, su.BUILD_INPUT_PACKAGES)

    def test_analyze(self):
        _, r = self.analyze()
        self.assertEqual(sorted(r.used),
                         ['cmake', 'curl', 'gcc', 'gmp', 'libpng',
                          'poppler-data', 'zlib'])
        self.assertIn('needed by tool gcc -> gmp', r.used['gmp'])
        self.assertIn('bundled: libcurl-4.dll', r.used['curl'])
        # the meta-packages (no files) are neither used nor unused
        self.assertEqual(r.meta, ['natron-build-deps-common',
                                  'natron-build-deps-qt5'])
        # unused: from a requested package
        self.assertEqual(r.unused, {'leftover': ['leftover']})
        self.assertEqual(r.unmatched, ['KERNEL32.dll (linked, not bundled)',
                                       'Natron.exe'])
        # one of the compilers is enough
        self.assertNotIn('gcc or clang', r.not_found)
        self.assertIn('ninja', r.not_found)

    def test_hidden_uses(self):
        # uses that neither the zip's DLLs nor the tools' DLLs show:
        # shiboken2 runs llvm-config, and openfx-arena links ImageMagick
        # statically
        self.assertIn('llvm-tools', su.TOOL_PACKAGES)
        self.assertIn('natron_imagemagick', su.BUILD_INPUT_PACKAGES)

    def test_report(self):
        sdk, r = self.analyze()
        text = su.common.report('Windows SDK packages used by x.zip', sdk, r)
        self.assertIn('10 packages in the SDK: 7 used, 1 unused (1.0 MB), 2'
                      ' meta-packages (no files: natron-build-deps-common,'
                      ' natron-build-deps-qt5).', text)
        self.assertIn('| leftover 1.0-1 | 1.0 MB | requested |  |', text)
        self.assertIn('| gcc 15.2.0-1 | 1.2 GB | tool: compiles', text)

    def test_main(self):
        with tempfile.TemporaryDirectory() as tmp:
            pacman = os.path.join(tmp, 'pacman')
            with open(os.path.join(tmp, 'qi.txt'), 'w', encoding='utf-8') as f:
                f.write(_QI)
            with open(os.path.join(tmp, 'ql.txt'), 'w', encoding='utf-8') as f:
                f.write(_QL)
            with open(pacman, 'w', encoding='utf-8') as f:
                f.write('#!/bin/sh\ncase $1 in -Qi) cat "%s/qi.txt" ;;'
                        ' -Ql) cat "%s/ql.txt" ;; esac\n' % (tmp, tmp))
            ntldd = os.path.join(tmp, 'ntldd')
            with open(ntldd, 'w', encoding='utf-8') as f:
                f.write('#!/bin/sh\nfor f; do echo "$f:";'
                        ' echo "\tlibcurl-4.dll => C:\\x (0x1)"; done\n')
            for p in (pacman, ntldd):
                os.chmod(p, stat.S_IRWXU)
            archive = os.path.join(tmp, 'Natron-x-Windows-x86_64.zip')
            with zipfile.ZipFile(archive, 'w') as z:
                z.writestr('bin/Natron.exe', b'MZ' + b'\0' * 62)
                z.writestr('bin/libpng16-16.dll', b'MZ' + b'\0' * 62)
                # not a PE file, whatever its name
                z.writestr('bin/fake.dll', b'text')
                z.writestr('Resources/a.txt', b'text')
            # the zip, and the extracted zip (as build_installer.yml gives it)
            tree = os.path.join(tmp, 'Natron-x-Windows-x86_64')
            with zipfile.ZipFile(archive) as z:
                z.extractall(tree)
            texts = []
            for arg in (archive, tree):
                out = os.path.join(tmp, 'report.md')
                self.assertEqual(su.main(['--package-prefix', _P, '--pacman',
                                          pacman, '--ntldd', ntldd,
                                          '--output', out, arg]), 0)
                with open(out, encoding='utf-8') as f:
                    texts.append(f.read())
            # a missing pacman: an error, no traceback
            self.assertEqual(su.main(['--package-prefix', _P, '--pacman',
                                      os.path.join(tmp, 'nopacman'), tree]),
                             2)
            # a missing ntldd: an error, no traceback
            self.assertEqual(su.main(['--package-prefix', _P, '--pacman',
                                      pacman, '--ntldd',
                                      os.path.join(tmp, 'nontldd'), tree]),
                             2)
        for text, name in zip(texts, ('Natron-x-Windows-x86_64.zip',
                                      'Natron-x-Windows-x86_64')):
            self.assertTrue(text.startswith(
                '# Windows SDK packages used by %s\n' % name))
            self.assertIn('| curl 8.24.0-1 | 1.0 MB | bundled: libcurl-4.dll;'
                          ' needed by tool cmake -> curl |', text)
            self.assertIn('| libpng 1.6.53-1 | 512.0 KB | bundled:'
                          ' libpng16-16.dll |', text)
            self.assertNotIn('fake.dll', text)
        # the same report, but for its title
        self.assertEqual(texts[0].split('\n', 1)[1],
                         texts[1].split('\n', 1)[1])


if __name__ == '__main__':
    unittest.main()
