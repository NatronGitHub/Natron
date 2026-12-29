#!/usr/bin/env python3
"""Unit tests of check_overlays.py: version comparison, the parsers, and the rules.

check_macports and check_msys2 run on temporary trees (a local git repository stands for
upstream), and the published repository is given or mocked: nothing uses the network. The clones
and downloads themselves run in the weekly overlay check workflow.

Run from anywhere:
    python3 -m unittest discover -s tools -p 'test_check_overlays.py'
"""

import contextlib
import http.client
import io
import os
import pathlib
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_overlays  # noqa: E402  (next to this file)


class VercmpTest(unittest.TestCase):
    """vercmp gives pacman's results."""

    CASES = [
        # pacman's own cases (test/util/vercmptest.sh)
        ('1.5.0', '1.5.0', 0),
        ('1.5.1', '1.5.0', 1),
        ('1.5.1', '1.5', 1),
        ('1.5.0-1', '1.5.0-1', 0),
        ('1.5.0-1', '1.5.0-2', -1),
        ('1.5.0-1', '1.5.1-1', -1),
        ('1.5.0-2', '1.5.1-1', -1),
        ('1.5-1', '1.5.1-1', -1),
        ('1.5-2', '1.5.1-1', -1),
        ('1.5-2', '1.5.1-2', -1),
        ('1.5', '1.5-1', 0),
        ('1.5-1', '1.5', 0),
        ('1.1-1', '1.1', 0),
        ('1.0-1', '1.1', -1),
        ('1.1-1', '1.0', 1),
        ('1.5b-1', '1.5-1', -1),
        ('1.5b', '1.5', -1),
        ('1.5b-1', '1.5', -1),
        ('1.5b', '1.5.1', -1),
        ('1.0a', '1.0alpha', -1),
        ('1.0alpha', '1.0b', -1),
        ('1.0b', '1.0beta', -1),
        ('1.0beta', '1.0rc', -1),
        ('1.0rc', '1.0', -1),
        ('1.5.a', '1.5', 1),
        ('1.5.b', '1.5.a', 1),
        ('1.5.1', '1.5.b', 1),
        ('1.5.b-1', '1.5.b', 0),
        ('1.5-1', '1.5.b', -1),
        ('2.0', '2_0', 0),
        ('2.0_a', '2_0.a', 0),
        ('2.0a', '2.0.a', -1),
        ('2___a', '2_a', 1),
        ('0:1.0', '0:1.0', 0),
        ('0:1.0', '0:1.1', -1),
        ('1:1.0', '0:1.0', 1),
        ('1:1.0', '0:1.1', 1),
        ('1:1.0', '2:1.1', -1),
        ('1:1.0', '0:1.0-1', 1),
        ('1:1.0-1', '0:1.1-1', 1),
        ('0:1.0', '1.0', 0),
        ('0:1.0', '1.1', -1),
        ('0:1.1', '1.0', 1),
        ('1:1.0', '1.0', 1),
        ('1:1.0', '1.1', 1),
        ('1:1.1', '1.1', 1),
        # the overlays of tools/MINGW-packages
        ('5.15.19+kde+r96-3.1', '5.15.19+kde+r96-4', -1),
        ('5.15.19+kde+r96-4.1', '5.15.19+kde+r96-4', 1),
        ('2.15.0-1.1', '2.15.0-1', 1),
        ('7.1.2.37-1', '7.1.2.38-1', -1),
    ]

    def test_cases(self):
        for a, b, expected in self.CASES:
            with self.subTest(a=a, b=b):
                self.assertEqual(check_overlays.vercmp(a, b), expected)
                self.assertEqual(check_overlays.vercmp(b, a), -expected)

    def test_macports(self):
        self.assertEqual(check_overlays.macports_vercmp(('9.1', 1), ('9.1', 0)), 1)
        self.assertEqual(check_overlays.macports_vercmp(('0.22.2', 9), ('0.22.3', 0)), -1)
        self.assertEqual(check_overlays.macports_vercmp(('2.15.0', 2), ('2.15.0', 2)), 0)


class CapTest(unittest.TestCase):
    """exceeds_cap compares the version series with the cap."""

    def test_cases(self):
        for version, cap, expected in [
                ('5.15.19', '5.15', False), ('5.15.19+kde+r96-4', '5.15', False),
                ('6.8.2', '5.15', True), ('2.6.0', '2.6', False), ('2.7.0', '2.6', True),
                ('2.5.1', '2.6', False), ('2023.2.0', '2023', False), ('2024.0', '2023', True),
                ('?', '2.6', False), ('2:6.0-1', '5.15', True), ('1:2.6.1-1', '2.6', False)]:
            with self.subTest(version=version, cap=cap):
                self.assertEqual(check_overlays.exceeds_cap(version, cap), expected)


class ParserTest(unittest.TestCase):
    """The PKGBUILD and Portfile parsers read the assignments without running anything."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = pathlib.Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, name, text):
        path = self.dir / name
        path.write_text(text, encoding='utf-8')
        return path

    def test_pkgbuild(self):
        variables = check_overlays.parse_pkgbuild(self.write('PKGBUILD', '''\
_realname=imagemagick
pkgbase="mingw-w64-${_realname}"
pkgname=(
  "${MINGW_PACKAGE_PREFIX}-${_realname}"
  "${MINGW_PACKAGE_PREFIX}-${_realname}-docs"
)
_basever=7.1.2
_rc=-38
pkgver=${_basever}${_rc//-/.} # pkgver doesn't have "," "/", "-" and space.
pkgrel=1
epoch=2
$(touch should-not-run)
build() {
  pkgver=wrong
}
'''))
        self.assertEqual(variables['pkgname'], 'mingw-w64-imagemagick')
        self.assertEqual(variables['pkgbase'], 'mingw-w64-imagemagick')
        self.assertEqual(check_overlays.pkgbuild_version(variables), '2:7.1.2.38-1')
        self.assertFalse((self.dir / 'should-not-run').exists())

    def test_unsafe_versions(self):
        variables = check_overlays.parse_pkgbuild(self.write('PKGBUILD', '''\
pkgver=1.0<img src=x>
pkgrel=1
'''))
        self.assertEqual(check_overlays.pkgbuild_version(variables), '?')
        portfile = self.write('Portfile', 'version 1.0`@x\n')
        self.assertEqual(check_overlays.portfile_version(portfile), ('?', 0))
        self.assertEqual(check_overlays.safe_version('1:5.15.19+kde+r96-4.1~rc1_x'),
                         '1:5.15.19+kde+r96-4.1~rc1_x')

    def test_pkgbuild_array_on_one_line(self):
        variables = check_overlays.parse_pkgbuild(self.write('PKGBUILD', '''\
_realname=qt5-base
pkgname=("${MINGW_PACKAGE_PREFIX}-${_realname}"
         "${MINGW_PACKAGE_PREFIX}-${_realname}-debug")
pkgver=5.15.19+kde+r96
pkgrel=4.1
'''))
        self.assertEqual(variables['pkgname'], 'mingw-w64-qt5-base')
        self.assertEqual(check_overlays.pkgbuild_version(variables), '5.15.19+kde+r96-4.1')

    def test_portfile(self):
        cases = [
            ('version             9.1\nrevision            1\nepoch               1\n', ('9.1', 1)),
            ('set qt_version      5.15.19\nversion             ${qt_version}\n', ('5.15.19', 0)),
            ('github.setup        ImageMagick ImageMagick 7.1.2-37\nrevision 0\n',
             ('7.1.2-37', 0)),
            # the version is set in a branch: the newest one, with its own revision
            ('if {${os.major} >= 20} {\n    github.setup  A OpenImageIO 3.1.17.0 v\n'
             '    revision 3\n} else {\n    github.setup  A OpenImageIO 2.1.20.0 v\n'
             '    revision 21\n}\n', ('3.1.17.0', 3)),
            # a fallback to an older version first (librsvg): the newest one
            ('if {${fallback}} {\n    version 2.40.21\n    revision 1\n} else {\n'
             '    version 2.58.5\n    revision 2\n}\n', ('2.58.5', 2)),
            ('PortSystem 1.0\n', None),
        ]
        for text, expected in cases:
            with self.subTest(text=text):
                self.assertEqual(check_overlays.portfile_version(self.write('Portfile', text)),
                                 expected)

    def test_summarize_diff(self):
        old = self.write('old', 'name x\n"revision 1"\nfoo\n')
        self.assertEqual(check_overlays.summarize_diff(
            old, self.write('new', 'name x\n"revision 2"\nfoo\n')),
            '`"revision 1"` → `"revision 2"`')
        self.assertEqual(check_overlays.summarize_diff(
            old, self.write('new', 'name x\n"revision 1"\nbar\n')),
            '2 changed lines, none of them a version or revision')

    def test_quote(self):
        self.assertEqual(check_overlays.quote('revision  `2` | x'), "`revision '2' / x`")
        quoted = check_overlays.quote('version ' + 'x' * 200)
        self.assertEqual(len(quoted), 82)
        self.assertTrue(quoted.endswith('…`'))


def _write(root, files):
    """Writes {relative path: text} under root."""
    for rel, text in files.items():
        path = pathlib.Path(root) / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding='utf-8')


def _portfile(version, revision=0):
    return f'PortSystem 1.0\nname x\nversion {version}\nrevision {revision}\n'


class CheckMacPortsTest(unittest.TestCase):
    """check_macports's rules, on a temporary overlay and a temporary upstream git tree."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        overlay = pathlib.Path(cls.tmp.name) / 'overlay'
        upstream = pathlib.Path(cls.tmp.name) / 'upstream'
        p10, p10r1 = _portfile('1.0'), _portfile('1.0', 1)
        _write(overlay, {
            'cat/stale/Portfile': p10r1, 'cat/stale/Portfile.orig': p10,
            'cat/fine/Portfile': p10r1, 'cat/fine/Portfile.orig': p10,
            'cat/files/Portfile': p10, 'cat/files/Portfile.orig': p10,
            'cat/caughtup/Portfile': _portfile('2.0'),
            'cat/caughtup/Portfile.orig': _portfile('2.0'),
            'cat/caughtup/PINNED': 'ahead\nwhy\n',
            'cat/pinrev/Portfile': _portfile('3.0'), 'cat/pinrev/Portfile.orig': _portfile('2.0'),
            'cat/pinrev/PINNED': 'ahead\nwhy\n',
            'cat/pinok/Portfile': _portfile('3.0'), 'cat/pinok/Portfile.orig': _portfile('2.0'),
            'cat/pinok/PINNED': 'ahead\nwhy\n',
            'cat/badpin/Portfile': _portfile('2.0'), 'cat/badpin/Portfile.orig': _portfile('2.0'),
            'cat/badpin/PINNED': 'later\nwhy\n',
            'cat/patched/Portfile': p10r1, 'cat/patched/Portfile.orig': p10,
            'cat/patched/Portfile.patch': 'a patch\n',
            'cat/appeared/Portfile': p10, 'cat/alone/Portfile': p10,
            'cat/noversion/Portfile': p10, 'cat/noversion/Portfile.orig': p10,
            'cat/oldtree/Portfile': _portfile('2.0'),
            'cat/oldtree/Portfile.orig': _portfile('2.0'),
            # aqua/qt5: the revisions are in its subports, so an old tree looks like a change
            'cat/subrev/Portfile': p10 + 'subport x-a {\n    revision 2\n}\n',
            'cat/subrev/Portfile.orig': p10 + 'subport x-a {\n    revision 2\n}\n',
            'cat/subrev/Portfile.patch': 'a patch\n',
            # an old tree, and ours past its cap: both are reported
            'cat/oldcap/Portfile': _portfile('2024.1.0'),
            'cat/oldcap/Portfile.orig': _portfile('2024.1.0'),
            'graphics/opencolorio/Portfile': _portfile('2.6.0'),
            'graphics/opencolorio/Portfile.orig': _portfile('2.7.0'),
            'graphics/opencolorio/PINNED': 'ahead\nCY2027\n',
            'devel/onetbb/Portfile': _portfile('2024.1.0'), 'devel/onetbb/Portfile.orig': p10,
            'skills/x/Portfile': p10,
        })
        _write(upstream, {
            'cat/stale/Portfile': p10r1, 'cat/fine/Portfile': p10,
            'cat/files/Portfile': p10, 'cat/files/files/patch-a.diff': 'a\n',
            'cat/caughtup/Portfile': _portfile('2.0'),
            'cat/pinrev/Portfile': _portfile('2.0', 1), 'cat/pinok/Portfile': _portfile('2.0'),
            'cat/badpin/Portfile': _portfile('2.0'), 'cat/patched/Portfile': p10r1,
            'other/appeared/Portfile': p10,
            'cat/oldtree/Portfile': p10r1,
            'cat/subrev/Portfile': p10 + 'subport x-a {\n    revision 1\n}\n',
            'cat/oldcap/Portfile': p10,
            'cat/noversion/Portfile': 'PortSystem 1.0\nname x\nperl5.setup x\n',
            'graphics/opencolorio/Portfile': _portfile('2.7.0'), 'devel/onetbb/Portfile': p10,
        })
        git = ['git', '-c', 'user.name=t', '-c', 'user.email=t@example.com', '-C', str(upstream)]
        for args in (['init', '-q'], ['add', '-A'], ['commit', '-q', '-m', 'upstream']):
            subprocess.run(git + args, check=True, capture_output=True)
        # No overlay port is past its cap now; keep the oneTBB one to test that action.
        tbb_cap = {'oneTBB': ('2023', ('MacPorts devel/onetbb', 'MacPorts cat/oldcap'))}
        cls.upstream = upstream
        with mock.patch.object(check_overlays, 'MACPORTS_DIR', overlay), \
                mock.patch.dict(check_overlays.VFX_CAPS, tbb_cap):
            cls.findings = {f.name.split(' ', 1)[1]: f
                            for f in check_overlays.check_macports(upstream)}
            # the ports tree of `port selfupdate`, which is no git repository (check.sh), and
            # only some ports (check.sh's installed ones)
            plain = pathlib.Path(cls.tmp.name) / 'plain'
            subprocess.run(['cp', '-R', str(upstream), str(plain)], check=True)
            subprocess.run(['rm', '-rf', str(plain / '.git')], check=True)
            cls.plain = plain
            cls.tree = {f.name.split(' ', 1)[1]: f for f in check_overlays.check_macports(
                plain, ['cat/stale', 'cat/appeared', 'cat/caughtup', 'cat/oldtree'])}
            # check.sh's output (run_tree), on the old tree and on the same ports without the
            # one that shows the tree is old
            cls.run_tree_output = {}
            for name, ports in (('old', ['cat/subrev', 'cat/oldtree']), ('fresh', ['cat/subrev'])):
                out = io.StringIO()
                with contextlib.redirect_stdout(out):
                    status = check_overlays.run_tree(plain, ports)
                cls.run_tree_output[name] = (status, out.getvalue().splitlines())

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_ports(self):
        self.assertNotIn('x', self.findings)  # skills/ is not a category
        self.assertEqual(len(self.findings), 16)

    def test_stale(self):
        self.assertTrue(self.findings['cat/stale'].action)
        self.assertIn('`revision 0` → `revision 1`', self.findings['cat/stale'].status)
        self.assertFalse(self.findings['cat/fine'].action)

    def test_files(self):
        self.assertIn('`files/patch-a.diff` missing', self.findings['cat/files'].status)

    def test_pinned(self):
        self.assertEqual(self.findings['cat/caughtup'].actions, [
            "upstream caught up: unpin (upstream 2.0_0, ours 2.0_0): delete cat/caughtup/PINNED, "
            "take upstream's Portfile, keep Natron's changes in Portfile.patch, drop the patches "
            'that upstream integrated'])
        self.assertEqual(self.findings['cat/caughtup'].notes, [])  # no "pinned ahead" note
        self.assertTrue(self.findings['cat/pinrev'].action)  # an upstream revision bump
        self.assertIn('refresh Portfile.orig', self.findings['cat/pinrev'].status)
        self.assertFalse(self.findings['cat/pinok'].action)
        self.assertEqual(self.findings['cat/pinok'].status, 'pinned ahead')

    def test_older_upstream(self):
        # Portfile.orig is newer than upstream's Portfile: no commands, which would go back
        self.assertEqual(self.tree['cat/oldtree'].actions, [
            'the ports tree is older than Portfile.orig (upstream 1.0_1, Portfile.orig 2.0_0): '
            "run 'sudo port selfupdate'"])
        self.assertEqual(self.tree['cat/oldtree'].commands, [])
        # in a clone of upstream (the weekly check), upstream itself went back
        self.assertEqual(self.findings['cat/oldtree'].actions, [
            "upstream went back from Portfile.orig's version (upstream 1.0_1, Portfile.orig "
            "2.0_0): compare by hand"])
        self.assertEqual(self.findings['cat/oldtree'].commands, [])

    def test_older_tree_no_commands(self):
        # One port shows that the tree is old: one warning first, and no commands for any port,
        # not even for one whose difference doesn't show its age (the revision of a subport).
        status, lines = self.run_tree_output['old']
        self.assertEqual(status, 1)
        self.assertEqual(lines[0], 'warning: the ports tree is older than the overlay '
                         "(1 Portfile.orig is newer): run 'sudo port selfupdate' and check "
                         'again; no commands printed')
        self.assertTrue(lines[0].startswith(check_overlays.TREE_OLDER_WARNING))
        self.assertIn('cat/subrev: stale, reintegrate: Portfile: `revision 2` → `revision 1`',
                      lines)
        self.assertEqual([line for line in lines if line.startswith('$')], [])
        # without that port, the commands are printed
        status, lines = self.run_tree_output['fresh']
        self.assertEqual(status, 1)
        self.assertFalse(lines[0].startswith('warning:'))
        self.assertEqual(len([line for line in lines if line.startswith('$ cp ')]), 1)

    def test_older_upstream_keeps_checks(self):
        # the older upstream doesn't hide the other checks of the port
        self.assertEqual(self.findings['cat/oldcap'].actions, [
            "upstream went back from Portfile.orig's version (upstream 1.0_0, Portfile.orig "
            "2024.1.0_0): compare by hand",
            'ours is past the oneTBB cap (2023.x, CY2027)'])
        self.assertEqual(self.findings['cat/oldcap'].commands, [])

    def test_unreadable_version(self):
        # upstream's Portfile exists but has no version line that can be read: not "removed"
        finding = self.findings['cat/noversion']
        self.assertEqual(finding.upstream, '?')
        self.assertTrue(finding.action)
        self.assertNotIn('upstream removed or moved', finding.status)
        self.assertIn('stale, reintegrate', finding.status)

    def test_bad_pin(self):
        self.assertIn("PINNED: the first line must be 'ahead' or 'older', not `later`",
                      self.findings['cat/badpin'].actions)

    def test_commands(self):
        up = self.upstream
        self.assertEqual(self.findings['cat/stale'].commands, [
            f'cp {up}/cat/stale/Portfile cat/stale/Portfile.orig   '
            '# no Portfile.patch: merge the upstream changes into cat/stale/Portfile by hand'])
        self.assertEqual(self.findings['cat/patched'].commands, [
            f'cp {up}/cat/patched/Portfile cat/patched/Portfile.orig; '
            f'cp {up}/cat/patched/Portfile cat/patched/Portfile; '
            '(cd cat/patched && patch < Portfile.patch)'])
        self.assertEqual(self.findings['cat/pinrev'].commands, [
            f'cp {up}/cat/pinrev/Portfile cat/pinrev/Portfile.orig; '
            '(cd cat/pinrev && diff -u Portfile.orig Portfile > Portfile.patch)'])
        self.assertEqual(self.findings['cat/files'].commands, [
            f'mkdir -p cat/files/files; cp {up}/cat/files/files/patch-a.diff '
            'cat/files/files/patch-a.diff'])
        self.assertEqual(self.findings['cat/appeared'].commands, [
            f'diff -u {up}/other/appeared/Portfile cat/appeared/Portfile'])
        self.assertEqual(self.findings['cat/fine'].commands, [])

    def test_tree(self):
        # the same rules on a tree that git doesn't list, for the given ports only
        self.assertEqual(sorted(self.tree),
                         ['cat/appeared', 'cat/caughtup', 'cat/oldtree', 'cat/stale'])
        for port, finding in self.tree.items():
            if port != 'cat/oldtree':
                self.assertEqual(finding.actions, self.findings[port].actions, port)
        self.assertEqual(self.tree['cat/appeared'].upstream, '`other/appeared`')

    def test_lines(self):
        text = check_overlays.check_sh_lines([self.findings[p] for p in (
            'cat/pinok', 'cat/caughtup', 'cat/files', 'cat/fine')])
        self.assertEqual(text.splitlines(), [
            'note: cat/pinok is pinned ahead of upstream (ours 3.0_0, upstream 2.0_0): why',
            'cat/caughtup: upstream caught up: unpin (upstream 2.0_0, ours 2.0_0): delete '
            "cat/caughtup/PINNED, take upstream's Portfile, keep Natron's changes in "
            'Portfile.patch, drop the patches that upstream integrated',
            'cat/files: stale, reintegrate: files/: `files/patch-a.diff` missing',
            f'$ mkdir -p cat/files/files; cp {self.upstream}/cat/files/files/patch-a.diff '
            'cat/files/files/patch-a.diff'])

    def test_natron_only(self):
        self.assertTrue(self.findings['cat/appeared'].action)
        self.assertEqual(self.findings['cat/appeared'].upstream, '`other/appeared`')
        self.assertFalse(self.findings['cat/alone'].action)

    def test_caps(self):
        ocio = self.findings['graphics/opencolorio']
        self.assertFalse(ocio.action)  # caught up, but past the cap: a note, not "unpin"
        self.assertIn("don't unpin", ocio.status)
        self.assertIn('past the OpenColorIO cap', ocio.status)
        tbb = self.findings['devel/onetbb']
        self.assertEqual(tbb.actions, ['ours is past the oneTBB cap (2023.x, CY2027)'])


def _pkgbuild(name, pkgver, pkgrel, extra=''):
    return (f'{extra}_realname={name}\npkgname="${{MINGW_PACKAGE_PREFIX}}-{name}"\n'
            f'pkgver={pkgver}\npkgrel={pkgrel}\n')


class CheckMsys2Test(unittest.TestCase):
    """check_msys2's rules, on temporary trees, with a given published repository."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        ours = pathlib.Path(cls.tmp.name) / 'ours'
        upstream = pathlib.Path(cls.tmp.name) / 'upstream'
        _write(ours, {
            'natron_repo_common.sh': 'NATRON_REPO_OVERRIDES="\nfoo\nbar\n"\n',
            'mingw-w64-foo/PKGBUILD': _pkgbuild('foo', '1.0', '1.1'),
            'mingw-w64-foo/PKGBUILD.orig': _pkgbuild('foo', '1.0', '1'),
            'mingw-w64-foo/0001-fix.patch': 'ours\n',
            'mingw-w64-bar/PKGBUILD': _pkgbuild('bar', '1.0', '1.1'),
            'mingw-w64-bar/PKGBUILD.orig': _pkgbuild('bar', '1.0', '2'),
            'mingw-w64-baz/PKGBUILD': _pkgbuild('baz', '1.0', '1.1'),
            'mingw-w64-baz/PKGBUILD.orig': _pkgbuild('baz', '1.0', '1'),
            'mingw-w64-heif-lgpl/PKGBUILD': _pkgbuild(
                'heif', '1.0', '1', "# Keep pkgver equal to MSYS2's heif version.\n").replace(
                    '-heif"', '-natron_heif-lgpl"'),
            'mingw-w64-other/PKGBUILD': _pkgbuild('other', '1.0', '1').replace(
                '-other"', '-natron_other"'),
            'mingw-w64-meta/PKGBUILD':
                'pkgname="${MINGW_PACKAGE_PREFIX}-meta"\npkgver=1\npkgrel=1\n',
        })
        _write(upstream, {
            'mingw-w64-foo/PKGBUILD': _pkgbuild('foo', '1.0', '1'),
            'mingw-w64-foo/0001-fix.patch': 'upstream\n',
            'mingw-w64-foo/.gitignore': 'ignored\n',
            'mingw-w64-bar/PKGBUILD': _pkgbuild('bar', '1.0', '2'),
            'mingw-w64-baz/PKGBUILD': _pkgbuild('baz', '1.0', '1'),
            'mingw-w64-heif/PKGBUILD': _pkgbuild('heif', '1.1', '1'),
            'mingw-w64-other/PKGBUILD': _pkgbuild('other', '1.1', '1'),
        })
        published = {'ucrt64': {'foo': '1.0-1', 'natron_other': '0.9-1'},
                     'clangarm64': {'foo': '1.0-1.1'}}
        with mock.patch.object(check_overlays, 'MINGW_DIR', ours):
            cls.findings = {f.name.split(' ', 1)[1]: f
                            for f in check_overlays.check_msys2(upstream, published)}

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_overlay(self):
        foo = self.findings['mingw-w64-foo']
        self.assertEqual(foo.published, {'ucrt64': '1.0-1', 'clangarm64': '1.0-1.1'})
        # the tree wins, but the published ucrt64 package doesn't: rebuild, CI installs MSYS2's
        self.assertEqual(len([a for a in foo.actions if 'ucrt64' in a]), 2)
        self.assertFalse([a for a in foo.actions if 'clangarm64' in a])
        self.assertIn('`0001-fix.patch` differs', foo.status)
        self.assertNotIn('gitignore', foo.status)

    def test_not_older(self):
        bar = self.findings['mingw-w64-bar']
        self.assertEqual(len(bar.actions), 1)
        self.assertIn("MSYS2's is not older", bar.actions[0])

    def test_not_in_overrides(self):
        self.assertIn('not in NATRON_REPO_OVERRIDES', self.findings['mingw-w64-baz'].status)

    def test_keep_equal(self):
        self.assertTrue(self.findings['mingw-w64-heif-lgpl'].action)
        other = self.findings['mingw-w64-other']
        self.assertEqual(other.notes, ['MSYS2 newer'])
        self.assertEqual(len(other.actions), 1)  # published 0.9-1, not the tree's 1.0-1
        self.assertIn('rebuild and publish', other.actions[0])

    def test_meta(self):
        self.assertEqual(self.findings['mingw-w64-meta'].status, 'ok')
        self.assertEqual(self.findings['mingw-w64-meta'].upstream, 'none')


class PublishedTest(unittest.TestCase):
    """The published repository: its database, and the fallback when it can't be read."""

    def test_parse_repo_db(self):
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode='w:gz') as tar:
            for name, version in (('foo', '1.0-1.1'), ('natron_bar-lgpl', '2.0-1')):
                desc = f'%FILENAME%\nx.pkg.tar.zst\n\n%NAME%\nmingw-w64-ucrt-x86_64-{name}\n\n' \
                       f'%VERSION%\n{version}\n\n'.encode()
                info = tarfile.TarInfo(f'mingw-w64-ucrt-x86_64-{name}-{version}/desc')
                info.size = len(desc)
                tar.addfile(info, io.BytesIO(desc))
        self.assertEqual(check_overlays.parse_repo_db(data.getvalue(), 'mingw-w64-ucrt-x86_64-'),
                         {'foo': '1.0-1.1', 'natron_bar-lgpl': '2.0-1'})

    @staticmethod
    def _repo_db(entries):
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode='w:gz') as tar:
            for name, version in entries:
                desc = (f'%NAME%\nmingw-w64-ucrt-x86_64-{name}\n\n%VERSION%\n{version}\n\n'
                        ).encode()
                info = tarfile.TarInfo(f'mingw-w64-ucrt-x86_64-{name}-{version}/desc')
                info.size = len(desc)
                tar.addfile(info, io.BytesIO(desc))
        return data.getvalue()

    @staticmethod
    def _server(blob, requests, extra=b''):
        """A stand-in for _HttpRangeReader._get that serves byte ranges of blob."""
        class Response(io.BytesIO):
            status = 206

            def __init__(self, start, end):
                super().__init__(blob[start:end + 1] + extra)
                self.headers = http.client.HTTPMessage()
                self.headers['Content-Range'] = f'bytes {start}-{end}/{len(blob)}'

            def geturl(self):
                return 'https://example.com/redirected.zip'

        def get(url, start, end):
            requests.append((url, start, end))
            return Response(start, end)
        return get

    def test_range_reader(self):
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr('natron.db', self._repo_db([('foo', '1.0-1.1')]))
            z.writestr('big.pkg.tar.zst', os.urandom(1 << 20))  # never read
        blob = archive.getvalue()
        requests = []
        with mock.patch.object(check_overlays._HttpRangeReader, '_get',
                               staticmethod(self._server(blob, requests))):
            published, errors = check_overlays.published_versions()
        self.assertEqual(errors, [])
        self.assertEqual(published['ucrt64'], {'foo': '1.0-1.1'})
        # both zips (one per environment) are read in a few small ranges, not downloaded
        self.assertLess(sum(end + 1 - start for _, start, end in requests), len(blob) // 2)
        # one request to each release URL, then only to the URL it redirected to
        originals = [url for url, _, _ in requests if url != 'https://example.com/redirected.zip']
        self.assertEqual(len(originals), 2)
        self.assertTrue(all(url.startswith(check_overlays.PUBLISHED_REPO_URL) for url in originals))

    def test_range_reader_overlong_response(self):
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr('natron.db', self._repo_db([('foo', '1.0-1')]))
        with mock.patch.object(check_overlays._HttpRangeReader, '_get',
                               staticmethod(self._server(archive.getvalue(), [], b'junk'))):
            published, errors = check_overlays.published_versions()
        # the reader's OSError, seen by zipfile as a bad zip: either way, the tree only
        self.assertEqual(published, {})
        self.assertEqual(len(errors), 2)
        with mock.patch.object(check_overlays._HttpRangeReader, '_get',
                               staticmethod(self._server(archive.getvalue(), [], b'junk'))):
            reader = check_overlays._HttpRangeReader('https://example.com/x.zip')
            with self.assertRaises(OSError):
                reader.read(10)

    def test_bad_server(self):
        class Response:
            status = 206
            headers = http.client.HTTPMessage()  # no Content-Range

            def geturl(self):
                return 'https://example.com/x.zip'

            def __enter__(self):
                return self

            def __exit__(self, *args):
                return False

        with mock.patch.object(check_overlays._HttpRangeReader, '_get', return_value=Response()):
            published, errors = check_overlays.published_versions()
        self.assertEqual(published, {})
        self.assertEqual(len(errors), 2)
        self.assertIn('AttributeError', errors[0])

    def test_unreachable(self):
        with mock.patch.object(check_overlays, '_HttpRangeReader', side_effect=OSError('down')):
            published, errors = check_overlays.published_versions()
        self.assertEqual(published, {})
        self.assertEqual(len(errors), 2)
        self.assertIn('down', errors[0])


class MainTest(unittest.TestCase):
    """main exits with 2 on any error, so that 1 only means "something needs action"."""

    def test_exception_is_status_2(self):
        with mock.patch.object(check_overlays, 'run', side_effect=ValueError('boom')), \
                mock.patch.object(sys, 'argv', ['check_overlays.py']), \
                mock.patch('sys.stderr'):
            self.assertEqual(check_overlays.main(), 2)

    def test_git_failure_is_status_2(self):
        error = check_overlays.subprocess.CalledProcessError(128, ['git', 'clone'], stderr='no')
        with mock.patch.object(check_overlays, 'run', side_effect=error), \
                mock.patch.object(sys, 'argv', ['check_overlays.py']), \
                mock.patch('sys.stderr'):
            self.assertEqual(check_overlays.main(), 2)


class ChecklistTest(unittest.TestCase):
    """The checklist names the versions as the tables do."""

    def test_versions(self):
        findings = [
            check_overlays.Finding('MacPorts a/b', 'overlay', '1.0_0', '1.0_1', ['stale']),
            check_overlays.Finding('MSYS2 mingw-w64-c', 'overlay', '1-1.1', '1-2', ['old'],
                                   published={'clangarm64': '1-1'}),
            check_overlays.Finding('MSYS2 mingw-w64-d', 'overlay', '1-1.1', '1-1'),
        ]
        self.assertEqual(check_overlays.checklist(findings).splitlines(), [
            '- [ ] MacPorts a/b (ours 1.0_0, upstream 1.0_1): stale',
            '- [ ] MSYS2 mingw-w64-c (ours 1-1.1, published clangarm64 1-1, MSYS2 1-2): old'])


class RunTest(unittest.TestCase):
    """run: an unreadable published repository needs action, with one checklist line."""

    def test_published_unreadable(self):
        with tempfile.TemporaryDirectory() as tmp, \
                mock.patch.object(check_overlays, 'sparse_clone', return_value='abc 2026-12-15'), \
                mock.patch.object(check_overlays, 'check_macports', return_value=[]), \
                mock.patch.object(check_overlays, 'check_msys2', return_value=[]), \
                mock.patch.object(check_overlays, 'published_versions',
                                  return_value=({}, ['ucrt64 (x.zip): OSError: down'])), \
                mock.patch('sys.stdout', new_callable=io.StringIO) as stdout:
            checklist = pathlib.Path(tmp) / 'checklist.md'
            self.assertEqual(check_overlays.run(pathlib.Path(tmp), checklist), 1)
            lines = checklist.read_text(encoding='utf-8').splitlines()
        self.assertEqual(len(lines), 1)
        self.assertTrue(lines[0].startswith('- [ ] MSYS2 published package repository'))
        self.assertIn('OSError: down', lines[0])
        self.assertIn('compared with the tree only', stdout.getvalue())


if __name__ == '__main__':
    unittest.main()
