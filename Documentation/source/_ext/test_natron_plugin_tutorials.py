#!/usr/bin/env python3
"""Unit tests of natron_plugin_tutorials.py, the copy of the openfx-misc tutorials into the User Guide.

Run from anywhere (git is needed, no network):
    python3 -m unittest discover -s Documentation/source/_ext -p 'test_natron_plugin_tutorials.py'
"""

import os
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import natron_plugin_tutorials as npt  # noqa: E402  (next to this file)

COMMIT = "0123456789abcdef0123456789abcdef01234567"
TUTORIAL = """\
# Foo tutorial

![a figure](doc/tutorial/fig.png) ![a link](doc/tutorial/leak.png) and `foo-tutorial.zip`.
"""


def _make_source(root):
    """A small openfx-misc: Foo's tutorial, a figure, a symlinked figure and a symlinked tutorial."""
    os.makedirs(os.path.join(root, "Foo", "doc", "tutorial"))
    os.makedirs(os.path.join(root, "Bar"))
    with open(os.path.join(root, "Foo", "Foo-tutorial.md"), "w", encoding="utf-8") as f:
        f.write(TUTORIAL)
    with open(os.path.join(root, "Foo", "doc", "tutorial", "fig.png"), "wb") as f:
        f.write(b"png")
    secret = os.path.join(os.path.dirname(root), "secret.txt")
    with open(secret, "w", encoding="utf-8") as f:
        f.write("secret\n")
    os.symlink(secret, os.path.join(root, "Foo", "doc", "tutorial", "leak.png"))
    os.symlink(secret, os.path.join(root, "Bar", "Bar-tutorial.md"))


class SplitFencesTest(unittest.TestCase):

    def test_longer_closing_fence(self):
        # CommonMark: a closing fence is at least as long as the opening one
        text = "````\n[f](doc/x.png)\n`````\n[g](doc/y.png)\n"
        self.assertEqual(npt._split_fences(text),
                         [(False, ""), (True, "````\n[f](doc/x.png)\n`````\n"), (False, "[g](doc/y.png)\n")])
        out, _figures = npt.rewrite(text, "Foo/Foo-tutorial.md", COMMIT, lambda p: True)
        self.assertIn("[f](doc/x.png)", out)
        self.assertIn("[g](foo-tutorial/y.png)", out)

    def test_shorter_or_other_fence_does_not_close(self):
        text = "````\n```\n~~~~\n[f](doc/x.png)\n````\n"
        self.assertEqual(npt._split_fences(text), [(False, ""), (True, text), (False, "")])


class RegularFilesTest(unittest.TestCase):

    def test_modes(self):
        ls_tree = ("100644 blob %s\tA/A-tutorial.md\0"
                   "100755 blob %s\tA/doc/run.py\0"
                   "120000 blob %s\tB/B-tutorial.md\0"
                   "160000 commit %s\tSupportExt\0"
                   "100644 blob %s\tC/with space\tand tab.png\0") % ((COMMIT,) * 5)
        self.assertEqual(npt.regular_files(ls_tree),
                         {"A/A-tutorial.md", "A/doc/run.py", "C/with space\tand tab.png"})


class SymlinkTest(unittest.TestCase):
    """A symbolic link of openfx-misc, to a tutorial or a figure, is never read or copied."""

    def check(self, dest):
        self.assertEqual(sorted(os.listdir(dest)), ["foo-tutorial", "foo-tutorial.md"])
        self.assertEqual(os.listdir(os.path.join(dest, "foo-tutorial")), ["fig.png"])
        with open(os.path.join(dest, "foo-tutorial.md"), encoding="utf-8") as f:
            page = f.read()
        self.assertIn("](foo-tutorial/fig.png)", page)
        self.assertNotIn("](foo-tutorial/leak.png)", page)
        self.assertIn("/blob/", page)

    def test_from_checkout(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = os.path.join(tmp, "openfx-misc")
            dest = os.path.join(tmp, "dest")
            _make_source(source)
            os.makedirs(dest)
            npt.from_checkout(dest, source)
            self.check(dest)

    def test_from_commit(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = os.path.join(tmp, "openfx-misc.git")  # REPO_URL + ".git"
            dest = os.path.join(tmp, "dest")
            _make_source(source)
            os.makedirs(dest)
            git = ["git", "-c", "user.name=t", "-c", "user.email=t@t", "-c", "commit.gpgsign=false"]
            subprocess.run(git + ["init", "-q", source], check=True)
            # served as GitHub does: partial clones, and any commit by its hash
            for key in ("uploadpack.allowFilter", "uploadpack.allowAnySHA1InWant"):
                subprocess.run(["git", "-C", source, "config", key, "true"], check=True)
            subprocess.run(git + ["-C", source, "add", "-A"], check=True)
            subprocess.run(git + ["-C", source, "commit", "-q", "-m", "t"], check=True)
            commit = subprocess.run(["git", "-C", source, "rev-parse", "HEAD"], check=True,
                                    capture_output=True, text=True).stdout.strip()
            with mock.patch.object(npt, "REPO_URL", "file://" + source[:-len(".git")]):
                npt.from_commit(dest, commit)
            self.check(dest)


class PlaceholderTest(unittest.TestCase):

    def placeholder(self, confdir):
        with open(os.path.join(confdir, npt.FOLDER, npt.PLACEHOLDER_NAME), encoding="utf-8") as f:
            return f.read()

    def test_without_myst_no_command(self):
        # the documentation bundled with Natron: no developer command in the page
        with tempfile.TemporaryDirectory() as confdir:
            result = npt.prepare(confdir, False)
            self.assertEqual(result["exclude_patterns"], [npt.FOLDER + "/*.md"])
            page = self.placeholder(confdir)
            self.assertIn("this build of the documentation does not include them", page)
            self.assertNotIn("python3", page)
            self.assertNotIn("pip", page)

    def test_not_copied_gives_command(self):
        with tempfile.TemporaryDirectory() as confdir:
            npt.prepare(confdir, True)
            self.assertIn("natron_plugin_tutorials.py", self.placeholder(confdir))


if __name__ == "__main__":
    unittest.main()
