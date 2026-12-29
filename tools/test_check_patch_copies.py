#!/usr/bin/env python3
"""Tests of check_patch_copies.py, on made-up trees, and on this tree (its copies must agree)."""

import contextlib
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_patch_copies  # noqa: E402  (after the path)

GIT_COPY = '''From 0123 Mon Sep 17 00:00:00 2001
Subject: [PATCH] centre the half-size pixels

---
 src/a.cpp | 2 +-
 1 file changed

diff --git a/src/a.cpp b/src/a.cpp
index 16cc98a..91af33b 100644
--- a/src/a.cpp
+++ b/src/a.cpp
@@ -31,3 +31,3 @@ void f()
 int x;
-int y = 1;
+int y = 2;
-- 
2.47.0
'''
MACPORTS_COPY = '''Centre the half-size pixels (a description, then the -p0 diff).
Upstream-status: not submitted

--- src/a.cpp.orig\t2026-12-01 10:00:00.000000000 +0100
+++ src/a.cpp\t2026-12-01 10:01:00.000000000 +0100
@@ -31,3 +31,3 @@ void g()
 int x;
-int y = 1;
+int y = 2;
'''
OTHER_CHANGE = MACPORTS_COPY.replace('int y = 2;', 'int y = 3;')


class TestCheckPatchCopies(unittest.TestCase):
    """check_patch_copies.check on trees made in a temporary directory."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = self._tmp.name

    def tearDown(self):
        self._tmp.cleanup()

    def write(self, path, text):
        """Write TEXT to the file PATH of the tree."""
        path = os.path.join(self.root, path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)

    def test_copies_that_differ_only_in_their_form_agree(self):
        self.write('tools/MacPorts/graphics/libraw/files/patch-a.diff', MACPORTS_COPY)
        self.write('tools/MINGW-packages/mingw-w64-libraw/patch-a.diff', GIT_COPY)
        without_signature = GIT_COPY.split('-- \n2.47')[0]
        self.write('tools/jenkins/include/patches/LibRaw/patch-a.diff', without_signature)
        self.assertEqual(check_patch_copies.check(self.root, known={}), [])

    def test_a_changed_copy_is_reported(self):
        self.write('tools/MacPorts/graphics/libraw/files/patch-a.diff', OTHER_CHANGE)
        self.write('tools/jenkins/include/patches/LibRaw/patch-a.diff', GIT_COPY)
        report = check_patch_copies.check(self.root, known={})
        self.assertTrue(report and report[0].startswith('patch-a.diff: the copies differ'), report)
        self.assertIn('    -+int y = 3;', report)
        self.assertIn('    ++int y = 2;', report)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(check_patch_copies.main(['check_patch_copies.py', self.root]), 1)

    def test_hunk_lines_that_look_like_file_headers_are_compared(self):
        # a removed "-- comment" line is "--- comment", an added "++ x" line is "+++ x"
        lua = ('--- x.lua\n+++ x.lua\n@@ -1,3 +1,4 @@\n'
               '--- keep the old limit of %d\n+-- new limit\n ctx\n+++ added\n')
        self.write('tools/MacPorts/lang/lua/files/patch-x.diff', lua % 10)
        self.write('tools/jenkins/include/patches/Lua/patch-x.diff', lua % 99)
        report = check_patch_copies.check(self.root, known={})
        self.assertTrue(report and report[0].startswith('patch-x.diff: the copies differ'), report)
        self.assertEqual(check_patch_copies.normalize(lua % 10)[3:],
                         ['--- keep the old limit of 10', '+-- new limit', ' ctx', '+++ added'])

    def test_a_known_difference_is_not_reported_until_it_is_gone(self):
        self.write('tools/MacPorts/graphics/libraw/files/patch-a.diff', OTHER_CHANGE)
        self.write('tools/jenkins/include/patches/LibRaw/patch-a.diff', GIT_COPY)
        self.assertEqual(check_patch_copies.check(self.root, known={'patch-a.diff': 'why'}), [])
        self.write('tools/MacPorts/graphics/libraw/files/patch-a.diff', MACPORTS_COPY)
        self.assertEqual(check_patch_copies.check(self.root, known={'patch-a.diff': 'why'}),
                         ['patch-a.diff: its copies agree now: remove it from KNOWN_DIFFERENCES'])

    def test_the_overlays_own_diffs_and_single_copies_are_not_compared(self):
        self.write('tools/MacPorts/graphics/libraw/Portfile.patch', MACPORTS_COPY)
        self.write('tools/MacPorts/graphics/oiio/Portfile.patch', OTHER_CHANGE)
        self.write('tools/MINGW-packages/mingw-w64-a/PKGBUILD.patch', MACPORTS_COPY)
        self.write('tools/MINGW-packages/mingw-w64-b/PKGBUILD.patch', OTHER_CHANGE)
        self.write('tools/jenkins/include/patches/LibRaw/patch-b.diff', OTHER_CHANGE)
        self.write('Documentation/patch-b.diff', GIT_COPY)
        self.assertEqual(check_patch_copies.find_copies(self.root), {})
        self.assertEqual(check_patch_copies.main(['check_patch_copies.py', self.root]), 0)

    def test_usage_without_docstrings(self):
        # python -OO drops the docstrings: the usage message must not need one
        doc = check_patch_copies.__doc__
        check_patch_copies.__doc__ = None
        try:
            with contextlib.redirect_stderr(io.StringIO()) as err:
                self.assertEqual(check_patch_copies.main(['check_patch_copies.py', 'a', 'b']), 2)
            self.assertIn('usage', err.getvalue())
        finally:
            check_patch_copies.__doc__ = doc

    def test_usage_errors(self):
        with contextlib.redirect_stderr(io.StringIO()):
            missing = os.path.join(self.root, 'none')
            self.assertEqual(check_patch_copies.main(['check_patch_copies.py', missing]), 2)
            self.assertEqual(check_patch_copies.main(['check_patch_copies.py', 'a', 'b']), 2)


class TestThisTree(unittest.TestCase):
    """The copies of this tree agree, apart from KNOWN_DIFFERENCES, which are all still real."""

    def test_this_tree(self):
        root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
        self.assertEqual(check_patch_copies.check(root), [])


if __name__ == '__main__':
    unittest.main()
