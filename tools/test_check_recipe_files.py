#!/usr/bin/env python3
"""Unit tests of check_recipe_files.py, and its check of the tree: every local file that an SDK
recipe names is in git, and git checks out the Windows package repository's files byte for byte.

Run with:
    python3 -m unittest discover -s tools -p 'test_check_recipe_files.py'
"""

from __future__ import annotations

import pathlib
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import check_recipe_files  # noqa: E402  (next to this file)


def _write(root: pathlib.Path, files: dict[str, str]) -> set[str]:
    for name, text in files.items():
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_text(text)
    return set(files)


class PkgbuildTest(unittest.TestCase):
    """PKGBUILD sources: local names only, for both MSYS2 environments."""

    def test_local_sources(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            _write(root, {'PKGBUILD': (
                'pkgver=1.0\n'
                'source=("https://example.org/foo-${pkgver}.tar.gz"\n'
                '        "foo::git+https://example.org/foo.git"\n'
                '        0001-fix.exe-launcher.patch\n'
                '        "${MINGW_PACKAGE_PREFIX}.patch")\n'
                'source_aarch64=(arm.patch)\n'
                'install=foo.install\n'
                'echo noise\n')})
            self.assertEqual(
                check_recipe_files.pkgbuild_files(root / 'PKGBUILD'),
                {'0001-fix.exe-launcher.patch', 'mingw-w64-ucrt-x86_64.patch',
                 'mingw-w64-clang-aarch64.patch', 'arm.patch', 'foo.install'})

    def test_validpgpkeys_need_their_key_file(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            _write(root, {'PKGBUILD': (
                'source=("https://example.org/foo.tar.xz"{,.asc})\n'
                "validpgpkeys=('31D95CAB6D80D262244A1750A47620E801E47E95') # a comment\n")})
            self.assertEqual(
                check_recipe_files.pkgbuild_files(root / 'PKGBUILD'),
                {'keys/pgp/31D95CAB6D80D262244A1750A47620E801E47E95.asc'})

    def test_broken_pkgbuild_is_an_error(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            _write(root, {'PKGBUILD': 'source=(\n'})
            with self.assertRaises(RuntimeError):
                check_recipe_files.pkgbuild_files(root / 'PKGBUILD')


class PortfileTest(unittest.TestCase):
    """Portfile patchfiles and ${filespath} paths, in files/."""

    def test_patchfiles(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            _write(root, {'Portfile': (
                'patchfiles          patch-a.diff \\\n'
                '                    patch-${branch}.diff \\\n'
                '                    {patch-c.diff patch-d.diff} ;# a comment\n'
                'if {${os.major} > 20} {\n'
                '    patchfiles-append   patch-b.diff\n'
                '    patchfiles-delete   patch-a.diff\n'
                '}\n'
                'if {$x} { patchfiles-append patch-e.diff }\n'
                'system "ed - pyconfig.h < ${filespath}/pyconfig.ed"\n')})
            self.assertEqual(check_recipe_files.portfile_files(root / 'Portfile'),
                             {'files/patch-a.diff', 'files/patch-${branch}.diff',
                              'files/patch-c.diff', 'files/patch-d.diff',
                              'files/patch-b.diff', 'files/pyconfig.ed'})

    def test_patch_sites_are_remote(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            _write(root, {'Portfile': 'patch_sites https://example.org\npatchfiles p.diff\n'})
            self.assertEqual(check_recipe_files.portfile_files(root / 'Portfile'), set())


class LinuxSdkTest(unittest.TestCase):
    """The $INC_PATH paths of the tools/jenkins scripts."""

    def test_linux_sdk(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            _write(root, {'pkg.sh': (
                'patch -p1 -i "$INC_PATH/patches/foo/fix.patch"\n'
                'patch -p1 -i "${INC_PATH}/patches/bar/bar-${BAR_VERSION}-cve.diff"\n'
                'for p in "$INC_PATH"/patches/baz/*.patch; do patch -i "$p"; done\n')})
            self.assertEqual(check_recipe_files.linux_sdk_files(root / 'pkg.sh', 'inc'),
                             {'inc/patches/foo/fix.patch',
                              'inc/patches/bar/bar-${BAR_VERSION}-cve.diff',
                              'inc/patches/baz/*.patch'})


class MissingTest(unittest.TestCase):
    """missing() reports the named files that are not tracked, patterns included."""

    def test_missing(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            tracked = _write(root, {
                'tools/MINGW-packages/mingw-w64-foo/PKGBUILD': 'source=(a.patch b.patch)\n',
                'tools/MINGW-packages/mingw-w64-foo/a.patch': '',
                'tools/MacPorts/lang/foo/Portfile': 'patchfiles patch-a.diff patch-b.diff\n',
                'tools/MacPorts/lang/foo/files/patch-a.diff': '',
                'tools/jenkins/include/scripts/pkg/foo.sh': (
                    'patch < "$INC_PATH/patches/foo/foo-${V}.diff"\n'
                    'cp -r "$INC_PATH/licenses" x\n'
                    'for p in "$INC_PATH"/patches/qux/*.patch; do patch -i "$p"; done\n'
                    'patch < "$INC_PATH/patches/bar/bar-${V}.diff"\n'),
                'tools/jenkins/include/patches/foo/foo-1.2.diff': '',
                'tools/jenkins/include/licenses/foo/LICENSE': '',
                'tools/jenkins/include/patches/qux/README': '',
            })
            # on disk but not tracked: what a .gitignore pattern leads to
            _write(root, {'tools/MINGW-packages/mingw-w64-foo/b.patch': ''})
            problems = check_recipe_files.missing(root, tracked)
            self.assertEqual(len(problems), 4, problems)
            self.assertIn('mingw-w64-foo/PKGBUILD: names b.patch,', problems[0])
            self.assertIn('lang/foo/Portfile: names files/patch-b.diff,', problems[1])
            self.assertIn('no file in git matches tools/jenkins/include/patches/bar/bar-*.diff',
                          problems[2])
            self.assertIn('no file in git matches tools/jenkins/include/patches/qux/*.patch',
                          problems[3])


class ConvertedTest(unittest.TestCase):
    """converted() reports the package repository files whose line endings git may convert."""

    def test_converted(self):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            subprocess.run(['git', 'init', '-q'], cwd=root, check=True)
            tracked = _write(root, {
                '.gitattributes': '* text=auto\n*.patch -text\nPKGBUILD eol=lf\n',
                'tools/MINGW-packages/git_sources_mirror.txt': 'x\n',
                'tools/MINGW-packages/mingw-w64-foo/PKGBUILD': 'source=(a.patch EM)\n',
                'tools/MINGW-packages/mingw-w64-foo/a.patch': 'x\n',
                'tools/MINGW-packages/mingw-w64-foo/EXTERNALLY-MANAGED': 'x\n',
                'tools/other.txt': 'x\n',
            })
            files = check_recipe_files.package_repository_files(tracked)
            self.assertEqual(files, [
                'tools/MINGW-packages/git_sources_mirror.txt',
                'tools/MINGW-packages/mingw-w64-foo/EXTERNALLY-MANAGED',
                'tools/MINGW-packages/mingw-w64-foo/PKGBUILD',
                'tools/MINGW-packages/mingw-w64-foo/a.patch'])
            problems = check_recipe_files.converted(root, files)
            self.assertEqual(len(problems), 3, problems)
            self.assertIn('MINGW-packages/git_sources_mirror.txt: its `text` attribute is auto',
                          problems[0])
            self.assertIn('mingw-w64-foo/EXTERNALLY-MANAGED: its `text` attribute is auto',
                          problems[1])
            self.assertIn('mingw-w64-foo/PKGBUILD: its `text` attribute is auto', problems[2])
            with open(root / '.gitattributes', 'a') as f:
                f.write('tools/MINGW-packages/** -text\n')
            self.assertEqual(check_recipe_files.converted(root, files), [])


class TreeTest(unittest.TestCase):
    """The repository's recipes name only files that are in git, checked out byte for byte."""

    def test_tree(self):
        root = pathlib.Path(__file__).resolve().parent.parent
        if not (root / '.git').exists():
            self.skipTest('not a git checkout')
        out = subprocess.run(['git', 'ls-files', '-z'], cwd=root, capture_output=True,
                             check=True).stdout.decode()
        tracked = {p for p in out.split('\0') if p}
        problems = check_recipe_files.missing(root, tracked)
        problems += check_recipe_files.converted(
            root, check_recipe_files.package_repository_files(tracked))
        self.assertEqual(problems, [], '\n'.join(problems))


if __name__ == '__main__':
    unittest.main()
