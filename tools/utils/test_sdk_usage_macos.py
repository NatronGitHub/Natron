#!/usr/bin/env python3
"""Unit tests of sdk_usage_macos.py, on a small registry (no otool needed).

Run from anywhere:
    python3 -m unittest discover -s tools/utils -p 'test_*.py'
"""

import importlib.util
import os
import sqlite3
import struct
import tempfile
import unittest

_HERE = os.path.dirname(os.path.abspath(__file__))


def _load_module():
    # the script is not in a package: load it from its file
    spec = importlib.util.spec_from_file_location(
        'sdk_usage_macos', os.path.join(_HERE, 'sdk_usage_macos.py'))
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


su = _load_module()

_LIB = '/opt/local/lib/'
_QT = '/opt/local/libexec/qt5/lib/QtCore.framework/Versions/5/QtCore'

# name, requested, dependencies, files (Mach-O files end in .dylib or are
# flagged binary: the ones listed in _BINARY)
_PORTS = [
    ('natron-deps', 1, ['qt5-qtbase', 'libpng', 'fat'], []),
    ('qt5-qtbase', 0, ['zlib'], [_QT]),
    ('libpng', 0, ['zlib'], [_LIB + 'libpng16.16.dylib']),
    ('zlib', 0, [], [_LIB + 'libz.1.dylib']),
    ('fat', 0, ['fatdep'], [_LIB + 'libfat.dylib']),
    ('fatdep', 0, [], [_LIB + 'libfatdep.dylib']),
    ('libraw', 1, [], [_LIB + 'libraw_r.25.dylib']),
    ('libraw-lgpl', 1, [],
     ['/opt/local/libexec/libraw-lgpl/lib/libraw_r.25.dylib']),
    ('boost', 1, ['boost176'], [_LIB + 'libboost_serialization-mt.dylib']),
    ('boost176', 0, [], ['/opt/local/libexec/boost/1.76/lib/'
                         'libboost_serialization-mt.dylib']),
    ('cmake', 1, ['curl'], ['/opt/local/bin/cmake']),
    ('curl', 0, [], [_LIB + 'libcurl.4.dylib']),
    ('qt5-qttools', 1, ['clang-19'],
     ['/opt/local/libexec/qt5/bin/macdeployqt']),
    ('clang-19', 0, [], [_LIB + 'libclang.dylib']),
    ('leftover', 0, [], [_LIB + 'libleftover.dylib']),
    ('XviD', 0, [], [_LIB + 'libxvidcore.4.dylib']),
]
_BINARY = {'/opt/local/bin/cmake', '/opt/local/libexec/qt5/bin/macdeployqt',
           _QT}


def _make_registry(directory):
    path = os.path.join(directory, 'registry.db')
    con = sqlite3.connect(path)
    con.executescript(
        'CREATE TABLE ports (id INTEGER PRIMARY KEY, name TEXT,'
        ' version TEXT, revision INTEGER, variants TEXT, requested INTEGER,'
        ' state TEXT);'
        'CREATE TABLE files (id INTEGER, path TEXT, actual_path TEXT,'
        ' active INTEGER, binary BOOL);'
        'CREATE TABLE dependencies (id INTEGER, name TEXT, variants TEXT);')
    for pid, (name, requested, deps, files) in enumerate(_PORTS, 1):
        con.execute('INSERT INTO ports VALUES (?, ?, ?, 0, ?, ?, ?)',
                    (pid, name, '1.0', '', requested, 'installed'))
        for f in files:
            con.execute('INSERT INTO files VALUES (?, ?, ?, 1, ?)',
                        (pid, f, f, f in _BINARY))
        for d in deps:
            con.execute('INSERT INTO dependencies VALUES (?, ?, NULL)',
                        (pid, d))
    # an inactive image, which doesn't count
    con.execute("INSERT INTO ports VALUES (99, 'zlib', '0.9', 0, '', 0,"
                " 'imaged')")
    con.execute("INSERT INTO ports VALUES (100, 'gone', '2.0', 1, '', 1,"
                " 'imaged')")
    con.commit()
    con.close()
    return su.Registry(path)


class SdkUsageTest(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as d:
            cls.registry = _make_registry(d)

    def analyze(self, bundle_files, references=(), **kwargs):
        boost = '/opt/local/libexec/boost/1.76/lib/'
        links = {
            '/opt/local/libexec/qt5/bin/macdeployqt': [_QT],
            _QT: [_LIB + 'libz.1.dylib'],
        }
        kwargs.setdefault('tool_ports', {'cmake': 'builds'})
        kwargs.setdefault('input_ports', {})
        kwargs.setdefault('tool_files', {
            '/opt/local/libexec/qt5/bin/macdeployqt': 'deploys'})
        return su.analyze(
            self.registry, bundle_files, set(references),
            links=lambda path: links.get(path, []),
            realpath=lambda path: path.replace(
                _LIB + 'libboost_', boost + 'libboost_'),
            **kwargs)

    def test_registry(self):
        self.assertEqual(self.registry.version['zlib'], '1.0_0')
        self.assertIn('natron-deps', self.registry.requested)
        self.assertNotIn('zlib', self.registry.requested)
        # zlib 0.9 is an older version of an active port, not inactive
        self.assertEqual(self.registry.inactive, ['gone'])
        self.assertEqual(self.registry.older, ['zlib 0.9_0'])
        self.assertIn(_QT, self.registry.binary['qt5-qtbase'])

    def test_match_key(self):
        self.assertEqual(su.match_key(_QT),
                         'QtCore.framework/Versions/5/QtCore')
        self.assertEqual(su.match_key('@rpath/libz.1.dylib'), 'libz.1.dylib')
        self.assertEqual(
            su.version_free('Python.framework/Versions/Current/Python'),
            su.version_free('Python.framework/Versions/3.11/Python'))

    def test_is_macho(self):
        with tempfile.TemporaryDirectory() as d:
            macho, java = os.path.join(d, 'm'), os.path.join(d, 'j')
            with open(macho, 'wb') as f:
                f.write(struct.pack('<II', 0xfeedfacf, 0x0100000c))
            with open(java, 'wb') as f:
                f.write(struct.pack('>II', 0xcafebabe, 52))
            self.assertTrue(su.is_macho(macho))
            self.assertFalse(su.is_macho(java))
            self.assertFalse(su.is_macho(os.path.join(d, 'missing')))

    def test_resolve_prefers_the_shortest_path(self):
        index = su.build_index(self.registry.binary)
        self.assertEqual(list(su.resolve(index, 'libraw_r.25.dylib')),
                         ['libraw'])
        self.assertEqual(list(su.resolve(index, _LIB + 'libz.1.dylib')),
                         ['zlib'])
        self.assertEqual(su.resolve(index, '/elsewhere/libz.1.dylib'), {})

    def test_owners_lists_every_candidate(self):
        # source-archive.sh's rule: every port with a file of that name
        # (libraw and libraw-lgpl), unlike resolve(); '-' for none
        bundled = ['/x/Natron.app/Contents/Frameworks/libraw_r.25.dylib',
                   '/x/Natron.app/Contents/Frameworks/libz.1.dylib',
                   '/x/Natron.app/Contents/Frameworks/libmystery.dylib']
        self.assertEqual(su.owners(self.registry, bundled), [
            ('libraw', bundled[0]), ('libraw-lgpl', bundled[0]),
            ('zlib', bundled[1]), ('-', bundled[2])])

    def test_owners_main(self):
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, 'var/macports/registry'))
            _make_registry(os.path.join(d, 'var/macports/registry'))
            listing = os.path.join(d, 'bundled.txt')
            with open(listing, 'w', encoding='utf-8') as f:
                f.write('/b/libz.1.dylib\n/b/libnone.dylib\n')
            out = os.path.join(d, 'owned.txt')
            self.assertEqual(su.main(['--prefix', d, '--owners', listing,
                                      '--output', out]), 0)
            with open(out, encoding='utf-8') as f:
                self.assertEqual(f.read(), 'zlib\t/b/libz.1.dylib\n'
                                 '-\t/b/libnone.dylib\n')

    def test_bundled_ports_are_used(self):
        used, unused, unmatched, _, _, _ = self.analyze(
            ['Natron.app/Contents/Frameworks/QtCore.framework/Versions/5/'
             'QtCore', 'Natron.app/Contents/Frameworks/libpng16.16.dylib',
             'Natron.app/Contents/MacOS/Natron'],
            ['@executable_path/../Frameworks/QtCore.framework/Versions/'
             'Current/QtCore', '@rpath/libz.1.dylib'])
        for p in ('qt5-qtbase', 'libpng', 'zlib'):
            self.assertIn(p, used)
        self.assertTrue(used['libpng'][0].startswith('bundled: '))
        self.assertEqual(unmatched, ['Natron.app/Contents/MacOS/Natron'])
        self.assertIn('fat', unused)

    def test_link_target_is_used(self):
        used, _, _, _, _, _ = self.analyze(
            ['Natron.app/Contents/Frameworks/libboost_serialization-mt.dylib'])
        self.assertIn('boost', used)
        self.assertIn('boost176', used)

    def test_tools(self):
        used, unused, _, _, _, _ = self.analyze([])
        self.assertEqual(used['cmake'], ['tool: builds'])
        self.assertEqual(used['curl'], ['needed by tool cmake -> curl'])
        # macdeployqt's links, not qt5-qttools' registered dependencies
        self.assertEqual(used['qt5-qttools'], ['tool macdeployqt: deploys'])
        self.assertEqual(used['qt5-qtbase'], ['linked by tool macdeployqt'])
        self.assertIn('zlib', used)
        self.assertEqual(unused['clang-19'], ['qt5-qttools', 'clang-19'])

    def test_chains(self):
        _, unused, _, _, edges, _ = self.analyze(
            [], build_edges={'natron-deps': {'leftover'}})
        self.assertEqual(unused['fatdep'], ['natron-deps', 'fat', 'fatdep'])
        self.assertEqual(unused['libraw-lgpl'], ['libraw-lgpl'])
        self.assertEqual(unused['leftover'], ['natron-deps', 'leftover'])
        self.assertEqual(su.format_chain(unused['leftover'], edges),
                         'natron-deps --build--> leftover')
        _, unused, _, _, _, _ = self.analyze([])
        self.assertIsNone(unused['leftover'])

    def test_not_found(self):
        result = self.analyze(
            [], tool_ports={'cmake': 'builds', 'py399-sphinx': 'docs'},
            input_ports={'gtest': 'tests'},
            tool_files={'/opt/local/bin/macdeployqt': 'deploys'})
        self.assertEqual(result.not_found, [
            'gtest', 'py399-sphinx', '/opt/local/bin/macdeployqt'])
        sizes = dict.fromkeys(self.registry.ports(), 0)
        text = su.report('Natron.dmg', self.registry, result, sizes)
        self.assertIn('`py399-sphinx`, `/opt/local/bin/macdeployqt`.', text)
        self.assertNotIn('do not have', su.report(
            'Natron.dmg', self.registry, self.analyze([]), sizes))

    def test_report(self):
        result = self.analyze([], build_edges={'natron-deps': {'leftover'}})
        sizes = dict.fromkeys(self.registry.ports(), 0)
        sizes['fat'] = 3 * 1024 * 1024
        sizes['clang-19'] = 1024
        text = su.report('Natron.dmg', self.registry, result, sizes,
                         'Build dependencies: here.')
        self.assertIn('# macOS SDK ports used by Natron.dmg', text)
        self.assertIn('\nBuild dependencies: here.\n', text)
        self.assertIn('| fat 1.0_0 | 3.0 MB | natron-deps -> fat |  |', text)
        self.assertIn('| libraw 1.0_0 | 0 B | requested |  |', text)
        self.assertIn('natron-deps --build--> leftover', text)
        # the biggest unused port first
        self.assertLess(text.index('| fat '), text.index('| fatdep '))
        # the roll-up: natron-deps and the 4 unused ports it pulls in
        self.assertIn('| natron-deps | 5 | 3.0 MB |', text)
        self.assertLess(text.index('| natron-deps | 5 '),
                        text.index('| qt5-qttools | 1 | 1.0 KB |'))
        self.assertIn('| (none: no requested port depends on them) | 1 |',
                      text)
        # case-insensitive order, stale rows apart from inactive ports
        self.assertLess(text.index('| leftover 1.0'), text.index('| XviD 1.0'))
        self.assertIn('| XviD 1.0_0 | 0 B | no requested port depends on it',
                      text)
        self.assertIn('Inactive ports (no active version): gone.', text)
        self.assertIn('1 older versions of active ports', text)
        su._ROLL_UP = 2
        try:
            text = su.report('Natron.dmg', self.registry, result, sizes)
        finally:
            su._ROLL_UP = 15
        self.assertIn('| qt5-qttools | 1 | 1.0 KB |\n| 4 others | 5 | 0 B |',
                      text)
        self.assertIn('no `port` command', su.report(
            'Natron.dmg', self.registry, result, sizes))


_FAKE_PORT = '''#!/bin/sh
# prints `port -q info --line` lines; stops at the first unknown port,
# as MacPorts does
for a in "$@"; do
  case "$a" in
    -*|info) ;;
    nosuch*) echo "Error: Port $a not found" >&2; exit 1 ;;
    zlib) printf 'zlib\t\t\t\tcmake, pkgconfig\n' ;;
    *) printf '%s\t\t\t\t\n' "$a" ;;
  esac
done
'''


class PortInfoTest(unittest.TestCase):

    def test_parse_port_info(self):
        self.assertEqual(
            su.parse_port_info('zlib\txz\t\t\tcmake, pkgconfig\n'
                               'gtest\t\t\t\t\n\n'),
            {'zlib': {'xz', 'cmake', 'pkgconfig'}, 'gtest': set()})

    def test_build_deps_skips_unknown_ports(self):
        with tempfile.TemporaryDirectory() as d:
            port = os.path.join(d, 'port')
            with open(port, 'w') as f:
                f.write(_FAKE_PORT)
            os.chmod(port, 0o755)
            ports = ['gtest', 'nosuch1', 'libpng', 'nosuch2', 'zlib']
            deps, missing, error = su.build_deps(port, ports)
        self.assertEqual(deps, {'gtest': set(), 'libpng': set(),
                                'zlib': {'cmake', 'pkgconfig'}})
        self.assertEqual(missing, ['nosuch1', 'nosuch2'])
        self.assertIsNone(error)
        line = su.build_source_line(port, ports, deps, missing, error)
        self.assertIn('for 3 of the 5 active ports', line)
        self.assertIn('lacks 2 of them, which have none here: nosuch1,'
                      ' nosuch2.', line)

    def test_build_deps_other_error(self):
        with tempfile.TemporaryDirectory() as d:
            port = os.path.join(d, 'port')
            with open(port, 'w') as f:
                f.write('#!/bin/sh\necho "Error: no index" >&2\nexit 1\n')
            os.chmod(port, 0o755)
            deps, missing, error = su.build_deps(port, ['zlib'])
        self.assertEqual((deps, missing, error), ({}, [], 'Error: no index'))


if __name__ == '__main__':
    unittest.main()
