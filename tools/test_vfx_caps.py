#!/usr/bin/env python3
"""Unit tests of vfx_caps.py, and its check of the tree: nothing that the repository pins is past
its VFX Reference Platform cap.

Run with:
    python3 -m unittest discover -s tools -p 'test_vfx_caps.py'
"""

from __future__ import annotations

import contextlib
import io
import pathlib
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import vfx_caps  # noqa: E402  (next to this file)


def _tree(root: pathlib.Path, files: list[str], dirs: list[str] = ()) -> pathlib.Path:
    for name in files:
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_bytes(b'')
    for name in dirs:
        (root / name).mkdir(parents=True, exist_ok=True)
    return root


def _run(argv: list[str]) -> tuple[int, str]:
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        status = vfx_caps.main(argv)
    return status, out.getvalue()


class CapTest(unittest.TestCase):
    """exceeds_cap compares the version series with the cap."""

    def test_cases(self):
        for version, cap, expected in [
                ('2.6.0', '2.6', False), ('2.7.0', '2.6', True), ('2.5.1', '2.6', False),
                ('2.10.0', '2.6', True), ('3.13.18', '3.13', False), ('3.14.2', '3.13', True),
                ('3.9', '3.13', False), ('1.91.0', '1.91', False), ('1.93.0', '1.91', True),
                ('2023.2.0', '2023', False), ('2024.0', '2023', True), ('3', '3.5', False),
                ('?', '2.6', False), ('1:1.91.0-1', '1.91', False), ('2:1.93.0-1', '1.91', True)]:
            with self.subTest(version=version, cap=cap):
                self.assertEqual(vfx_caps.exceeds_cap(version, cap), expected)


class PackageTest(unittest.TestCase):
    """package_versions reads the versions from the names of a package's files."""

    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)

    def found(self, root: pathlib.Path) -> set[tuple[str, str]]:
        return {(c, v) for c, v, _ in vfx_caps.package_versions(root)}

    def test_linux(self):
        root = _tree(self.tmp / 'Natron-2.6.0-Linux-x86_64', [
            'lib/libpython3.11.so.1.0', 'lib/libOpenEXR-3_5.so.33', 'lib/libImath-3_2.so.30',
            'lib/libOpenColorIO.so.2.6', 'lib/libboost_serialization.so.1.91.0',
            'lib/libtbb.so.12', 'lib/libpng16.so.16'], ['lib/python3.11/site-packages'])
        self.assertEqual(self.found(root), {
            ('Python', '3.11'), ('OpenEXR', '3.5'), ('Imath', '3.2'), ('OpenColorIO', '2.6'),
            ('Boost', '1.91')})
        self.assertEqual(_run(['package', '--platform', 'linux', str(root)])[0], 0)

    def test_macos(self):
        app = self.tmp / 'Natron.app/Contents'
        _tree(app, ['Frameworks/libOpenEXR-3_6.33.dylib', 'Frameworks/libOpenColorIO.2.6.dylib',
                    'Frameworks/libImath-3_2.30.dylib',
                    'Frameworks/Python.framework/Versions/3.11/Python',
                    'Frameworks/Python.framework/Versions/3.11/lib/python3.11/os.py'],
              ['Frameworks/Python.framework/Versions/3.11/lib/python3.11/site-packages/'
               'numpy-2.5.5.dist-info'])
        self.assertEqual(self.found(self.tmp / 'Natron.app'), {
            ('OpenEXR', '3.6'), ('OpenColorIO', '2.6'), ('Imath', '3.2'), ('Python', '3.11'),
            ('NumPy', '2.5.5')})
        status, out = _run(['package', '--platform', 'macos', str(self.tmp / 'Natron.app')])
        self.assertEqual(status, 1)
        self.assertIn('::error::macos: OpenEXR 3.6', out)
        self.assertIn('::error::macos: NumPy 2.5.5', out)
        self.assertNotIn('macos: Python', out)

    def test_macos_symlinks(self):
        """A symlink to a library is not counted again under its own name."""
        root = _tree(self.tmp / 'app', ['lib/libOpenEXR-3_5.33.dylib'])
        (root / 'lib/libOpenEXR-3_7.dylib').symlink_to('libOpenEXR-3_5.33.dylib')
        self.assertEqual(self.found(root), {('OpenEXR', '3.5')})

    def test_windows(self):
        root = _tree(self.tmp / 'Natron-2.6.0-Windows-x86_64', [
            'bin/libpython3.14.dll', 'bin/libOpenColorIO_2_6.dll', 'bin/libOpenEXR-3_5.dll',
            'bin/libboost_serialization-mt.dll'], ['lib/python3.14'])
        self.assertEqual(self.found(root), {('Python', '3.14'), ('OpenColorIO', '2.6'),
                                            ('OpenEXR', '3.5')})
        # in a Qt 5 package, MSYS2's Python 3.14 fails
        status, out = _run(['package', '--platform', 'windows', str(root)])
        self.assertEqual(status, 1)
        self.assertIn('::error::windows: Python 3.14', out)
        # in a Qt 6 package (RB-2.7), it is a known exception on Windows: a warning, not a failure
        (root / 'bin/Qt6Core.dll').write_text('')
        status, out = _run(['package', '--platform', 'windows', str(root)])
        self.assertEqual(status, 0)
        self.assertIn('::warning::windows: Python 3.14', out)
        # the same Python elsewhere fails, Qt 6 or not
        self.assertEqual(_run(['package', '--platform', 'linux', str(root)])[0], 1)

    def test_python_dll(self):
        root = _tree(self.tmp / 'w', ['bin/python313.dll', 'bin/python311.zip'])
        self.assertEqual(self.found(root), {('Python', '3.13'), ('Python', '3.11')})

    def test_not_a_directory(self):
        with self.assertRaises(SystemExit) as raised, \
                contextlib.redirect_stderr(io.StringIO()):
            vfx_caps.main(['package', '--platform', 'linux', str(self.tmp / 'none')])
        self.assertEqual(raised.exception.code, 2)


class TreeTest(unittest.TestCase):
    """tree_versions reads the pins of each platform; the repository's are within their caps."""

    def test_repository(self):
        rows = vfx_caps.tree_versions()
        platforms = {(p, c) for p, c, _, _ in rows}
        for expected in [('linux', 'Python'), ('linux', 'Boost'), ('linux', 'OpenEXR'),
                         ('linux', 'Imath'), ('linux', 'OpenColorIO'),
                         ('macos', 'OpenColorIO'), ('macos', 'Boost'), ('macos', 'Python'),
                         ('windows', 'Boost')]:
            self.assertIn(expected, platforms)
        status, out = _run(['tree'])
        self.assertEqual(status, 0, out)

    def test_past_cap(self):
        tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp)
        top = pathlib.Path(vfx_caps.__file__).resolve().parent.parent
        for rel in ['tools/jenkins/include/scripts/pkg', 'tools/MacPorts/graphics/opencolorio',
                    'tools/tart', 'tools/MINGW-packages/mingw-w64-boost']:
            (tmp / rel).mkdir(parents=True)
        for script in ['boost.sh', 'python3.sh', 'ilmbase.sh', 'openexr.sh', 'opencolorio.sh']:
            shutil.copy(top / 'tools/jenkins/include/scripts/pkg' / script,
                        tmp / 'tools/jenkins/include/scripts/pkg' / script)
        (tmp / 'tools/jenkins/include/scripts/pkg/openexr.sh').write_text('EXR_VERSION=3.6.0\n')
        (tmp / 'tools/MacPorts/graphics/opencolorio/Portfile').write_text(
            'name opencolorio\nversion             2.7.0\nrevision            0\n')
        (tmp / 'tools/tart/provision.sh').write_text(
            '# boost193 is mentioned outside bundle_roots: not shipped\n'
            'bundle_roots() {\n    echo dbus boost191 python$pyv\n}\n'
            'case x in qt5) pyver=3.11 ;; qt6) pyver=3.13 ;; esac\n')
        (tmp / 'tools/MINGW-packages/mingw-w64-boost/PKGBUILD').write_text(
            '_realname=boost\npkgver=1.93.0\npkgrel=1\n')
        rows = {(p, c, v) for p, c, v, _ in vfx_caps.tree_versions(tmp)}
        self.assertIn(('linux', 'OpenEXR', '3.6.0'), rows)
        self.assertIn(('macos', 'OpenColorIO', '2.7.0'), rows)
        self.assertIn(('macos', 'Boost', '1.91'), rows)
        self.assertNotIn(('macos', 'Boost', '1.93'), rows)
        self.assertIn(('windows', 'Boost', '1.93.0'), rows)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            status = vfx_caps.report(vfx_caps.tree_versions(tmp))
        self.assertEqual(status, 1)
        for text in ['linux: OpenEXR 3.6.0', 'macos: OpenColorIO 2.7.0', 'windows: Boost 1.93.0']:
            self.assertIn(text, out.getvalue())


if __name__ == '__main__':
    unittest.main()
