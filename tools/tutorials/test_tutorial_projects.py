#!/usr/bin/env python3
"""Unit tests of make_tutorial_projects.py and check_tutorial_project.py, without Natron.

A fake NatronRenderer (a Python script) stands for Natron: it runs the generators with Python, and
for the load check prints the line of a passing project unless the project holds UNLOADABLE.

Run from anywhere:
    python3 -m unittest discover -s tools/tutorials -p 'test_*.py'
"""

from __future__ import annotations

import contextlib
import io
import os
import random
import stat
import sys
import tempfile
import textwrap
import unittest
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_tutorial_project as check  # noqa: E402  # pyright: ignore[reportMissingImports]  (next to this file)
import make_tutorial_projects as make  # noqa: E402  # pyright: ignore[reportMissingImports]

FAKE_RENDERER = """\
#!%s
import os, runpy, sys
script = sys.argv[sys.argv.index("-t") + 1]
path = os.environ.get("TUTORIAL_CHECK_NTP")
if path:
    with open(path, "rb") as f:
        if b"UNLOADABLE" in f.read():
            print("cannot load " + path)
            sys.exit(1)
    print(%r)
else:
    runpy.run_path(script, run_name="__main__")
"""

# Generators: the name of the tutorial folder and file, and the body of the script.
GOOD = "with open('good.ntp', 'wb') as f:\n    f.write(b'\\x05<Value>[Project]/footage/a.exr</Value>')\n"
OWN_ZIP = textwrap.dedent("""\
    import zipfile
    with zipfile.ZipFile('own-tutorial.zip', 'w') as z:
        z.writestr('own.ntp', b'[Project]/plate.exr')
        z.writestr('footage/', b'')
    with open('own.ntp', 'wb') as f:
        f.write(b'not published: only the zip file is')
    """)
# the folder where it runs, saved in the project (as Natron#3097 does for [Project])
LEAKS_CWD = "import os\nwith open('leak.ntp', 'wb') as f:\n    f.write(os.getcwd().encode())\n"
FAILS = "raise SystemExit('cannot create the node')\n"
UNLOADABLE = "with open('broken.ntp', 'wb') as f:\n    f.write(b'UNLOADABLE')\n"
NO_PROJECT = "with open('notes.txt', 'w') as f:\n    f.write('no project')\n"


def write(path: str, text: str) -> None:
    """Writes a text file, creating its folder."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


class IsAbsoluteTest(unittest.TestCase):
    """is_absolute: Unix, Windows and UNC paths."""

    def test_paths(self):
        for path in ("/home/a.exr", "\\\\server\\share\\a.exr", "C:\\a.exr", "d:/a.exr"):
            self.assertTrue(check.is_absolute(path), path)
        for path in ("[Project]/a.exr", "footage/a.exr", "a.exr", "C:a.exr", ""):
            self.assertFalse(check.is_absolute(path), path)


class AbsolutePathsTest(unittest.TestCase):
    """absolute_paths: the folders given, the usual roots, and nothing else."""

    def test_forbidden_folder(self):
        forbidden = check.forbidden_folders(["/srv/build/out/", ""])
        self.assertEqual(check.absolute_paths(b"\x10/srv/build/out/x.ntp\x00", forbidden), ["/srv/build/out/x.ntp"])

    def test_short_folders_left_out(self):
        self.assertEqual(check.forbidden_folders(["/", "/a"]), [])

    def test_usual_roots(self):
        data = (b"\x05<Value>/home/runner/work/a.exr</Value>\x07/Users/me/x\x00C:\\Users\\me\\x\x00"
                b"D:/a/Natron/Natron/y\x00/tmp/z")
        self.assertEqual(check.absolute_paths(data, []),
                         ["/home/runner/work/a.exr", "/Users/me/x", "C:\\Users\\me\\x", "D:/a/Natron/Natron/y", "/tmp/z"])

    def test_relative_paths_and_urls(self):
        data = (b"<Value>[Project]/footage/a.exr</Value> https://example.org/usr/share x/home/y "
                b"</Value><Name>OCIO</Name><Value></Value> 1/var")
        self.assertEqual(check.absolute_paths(data, []), [])

    def test_random_bytes(self):
        # the numbers of a binary project: 4 MB of random bytes hold no false match
        data = random.Random(3103).randbytes(4 << 20)
        self.assertEqual(check.absolute_paths(data, check.forbidden_folders(["/work/out"])), [])


class ZipProjectsTest(unittest.TestCase):
    """zip_projects: entries inside the zip, and at least one .ntp."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)

    def zip(self, *names: str) -> str:
        archive = os.path.join(self.tmp.name, "t.zip")
        with zipfile.ZipFile(archive, "w") as z:
            for name in names:
                z.writestr(name, b"")
        folder = os.path.join(self.tmp.name, "x")
        os.mkdir(folder)
        return archive

    def test_projects(self):
        ntps, problems = check.zip_projects(self.zip("b.ntp", "footage/", "a.ntp"), os.path.join(self.tmp.name, "x"))
        self.assertEqual(problems, [])
        self.assertEqual([os.path.basename(p) for p in ntps], ["a.ntp", "b.ntp"])

    def test_outside_entries(self):
        for name in ("../a.ntp", "/a.ntp", "footage/../../a.ntp"):
            with self.subTest(name=name):
                ntps, problems = check.zip_projects(self.zip(name, "b.ntp"), os.path.join(self.tmp.name, "x"))
                self.assertEqual(ntps, [])
                self.assertIn("is not a relative path", problems[0])
                os.rmdir(os.path.join(self.tmp.name, "x"))

    def test_no_project(self):
        ntps, problems = check.zip_projects(self.zip("footage/"), os.path.join(self.tmp.name, "x"))
        self.assertEqual(ntps, [])
        self.assertIn("no .ntp file", problems[0])


class FakeParam:
    """A parameter of a node, as the NatronEngine classes give it."""

    def __init__(self, value: str, default: str = "", table: list[list[str]] | None = None):
        self.value, self.default, self.table = value, default, table or []

    def getValue(self) -> str:
        return self.value

    def getDefaultValue(self) -> str:
        return self.default

    def getTable(self) -> list[list[str]]:
        return self.table


class FakeEngine:
    """The parameter classes of the NatronEngine module."""

    class FileParam(FakeParam):
        pass

    class OutputFileParam(FakeParam):
        pass

    class PathParam(FakeParam):
        pass

    class StringParam(FakeParam):
        pass


class PathValuesTest(unittest.TestCase):
    """path_values: the paths of the file parameters that are not at their default value."""

    def test_files(self):
        self.assertEqual(check.path_values(FakeEngine.FileParam("[Project]/a.exr"), FakeEngine), ["[Project]/a.exr"])
        self.assertEqual(check.path_values(FakeEngine.OutputFileParam("/tmp/o.exr"), FakeEngine), ["/tmp/o.exr"])
        self.assertEqual(check.path_values(FakeEngine.FileParam(""), FakeEngine), [])

    def test_default_value(self):
        # e.g. an OCIO config file parameter, whose default is the $OCIO of this machine: not saved in the project
        self.assertEqual(check.path_values(FakeEngine.FileParam("/opt/ocio/config.ocio", "/opt/ocio/config.ocio"),
                                           FakeEngine), [])

    def test_not_a_file(self):
        self.assertEqual(check.path_values(FakeEngine.StringParam("/home/x"), FakeEngine), [])

    def test_multi_path_table(self):
        # rows [name, path]: only the paths
        table = [["Footage", "[Project]/footage"], ["Out", "/tmp/out"], ["Empty", ""]]
        self.assertEqual(check.path_values(FakeEngine.PathParam("x", table=table), FakeEngine),
                         ["[Project]/footage", "/tmp/out"])

    def test_string_list(self):
        # one column of names, which are not paths
        self.assertEqual(check.path_values(FakeEngine.PathParam("x", table=[["red"], ["green"]]), FakeEngine), [])

    def test_plain_path(self):
        self.assertEqual(check.path_values(FakeEngine.PathParam("[Project]/luts"), FakeEngine), ["[Project]/luts"])


class FindGeneratorsTest(unittest.TestCase):
    """find_generators: make_*.py with "tutorial" in their path, not in hidden folders or submodules."""

    def test_find(self):
        with tempfile.TemporaryDirectory() as root:
            for rel in ("ScreenKeyer/doc/tutorial/make_project.py", "Documentation/source/guide/make_tutorials-hsv.py",
                        "Documentation/source/devel/PythonTutorials/make_roto.py", "tests/make_archive.py",
                        "ScreenKeyer/doc/tutorial/figures.py", ".github/tutorial/make_x.py",
                        "SupportExt/tutorial/make_y.py", "SupportExt/.git"):
                write(os.path.join(root, rel), "")
            found = [os.path.relpath(p, root) for p in make.find_generators(root)]
        self.assertEqual(found, ["Documentation/source/devel/PythonTutorials/make_roto.py",
                                 "Documentation/source/guide/make_tutorials-hsv.py",
                                 "ScreenKeyer/doc/tutorial/make_project.py"])


class WriteZipTest(unittest.TestCase):
    """write_zip: the same files give the same zip file, folders included."""

    def test_reproducible(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = os.path.join(tmp, "out")
            write(os.path.join(folder, "a.ntp"), "x")
            write(os.path.join(folder, "footage", "02_3c", ".keep"), "")
            os.makedirs(os.path.join(folder, "empty"))
            first, second = os.path.join(tmp, "1.zip"), os.path.join(tmp, "2.zip")
            make.write_zip(folder, first)
            os.utime(os.path.join(folder, "a.ntp"), (0, 0))
            make.write_zip(folder, second)
            with open(first, "rb") as f1, open(second, "rb") as f2:
                self.assertEqual(f1.read(), f2.read())
            with zipfile.ZipFile(first) as z:
                self.assertEqual(z.namelist(), ["a.ntp", "empty/", "footage/", "footage/02_3c/", "footage/02_3c/.keep"])


class RunAllTest(unittest.TestCase):
    """run_all with the fake NatronRenderer: what is published, and every kind of failure."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.renderer = os.path.join(self.tmp.name, "bin", "NatronRenderer")
        write(self.renderer, FAKE_RENDERER % (sys.executable, check.PASSED))
        os.chmod(self.renderer, os.stat(self.renderer).st_mode | stat.S_IXUSR)
        self.root = os.path.join(self.tmp.name, "openfx-misc")
        self.dest = os.path.join(self.tmp.name, "dest")

    def generator(self, rel: str, body: str) -> None:
        write(os.path.join(self.root, rel), body)

    def run_all(self) -> list[str]:
        return make.run_all(self.renderer, [self.root], self.dest, [])

    def test_published(self):
        self.generator("Good/tutorial/make_good.py", GOOD)
        self.generator("Own/doc/tutorial/make_project.py", OWN_ZIP)
        self.assertEqual(self.run_all(), [])
        self.assertEqual(sorted(n for n in os.listdir(self.dest) if n.endswith(".zip")), ["good.zip", "own-tutorial.zip"])
        with zipfile.ZipFile(os.path.join(self.dest, "good.zip")) as z:
            self.assertEqual(z.namelist(), ["good.ntp"])
        with zipfile.ZipFile(os.path.join(self.dest, "own-tutorial.zip")) as z:
            self.assertEqual(z.namelist(), ["own.ntp", "footage/"])
        with open(os.path.join(self.dest, "tutorials.txt"), encoding="utf-8") as f:
            self.assertEqual(f.read(), "good.zip openfx-misc/Good/tutorial/make_good.py\n"
                             "own-tutorial.zip openfx-misc/Own/doc/tutorial/make_project.py\n")

    def test_failures(self):
        self.generator("A/tutorial/make_leak.py", LEAKS_CWD)
        self.generator("B/tutorial/make_fails.py", FAILS)
        self.generator("C/tutorial/make_broken.py", UNLOADABLE)
        self.generator("D/tutorial/make_none.py", NO_PROJECT)
        self.generator("E/tutorial/make_good.py", GOOD)
        problems = self.run_all()
        self.assertEqual(len(problems), 4, problems)
        self.assertRegex(problems[0], r"^openfx-misc/A/tutorial/make_leak.py: leak.zip:leak.ntp: absolute path /")
        # the zip file by its name, not by the temporary folder where it was checked
        self.assertNotIn("tutorial-projects.", problems[0].split(" absolute path ")[0])
        self.assertRegex(problems[1], r"make_fails.py failed \(NatronRenderer exit status 1\):\n.*cannot create the node")
        self.assertRegex(problems[2], r"broken.zip:broken.ntp: the load check failed .*\n.*cannot load")
        self.assertRegex(problems[3], r"none.zip: no .ntp file in it")
        # the generator that passed is still published
        self.assertEqual(sorted(n for n in os.listdir(self.dest) if n.endswith(".zip")), ["good.zip"])

    def test_same_zip_name(self):
        self.generator("A/tutorial/make_good.py", GOOD)
        self.generator("B/tutorial/make_good.py", GOOD)
        problems = self.run_all()
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("good.zip is also made by openfx-misc/A/tutorial/make_good.py", problems[0])

    def test_zip_names(self):
        for n, name in enumerate(("My tutorial.zip", "-x.zip", "caf\u00e9.zip")):
            with self.subTest(name=name):
                # one root and one destination for each name
                self.root = os.path.join(self.tmp.name, "root%d" % n, "openfx-misc")
                self.dest = os.path.join(self.tmp.name, "dest%d" % n)
                self.generator("A/tutorial/make_project.py",
                               "import zipfile\nwith zipfile.ZipFile(%r, 'w') as z:\n    z.writestr('a.ntp', b'')\n" % name)
                problems = self.run_all()
                self.assertEqual(len(problems), 1, problems)
                self.assertIn("is not a valid zip file name", problems[0])
                self.assertFalse(os.path.exists(os.path.join(self.dest, name)))

    def test_no_generator(self):
        self.generator("A/tutorial/figures.py", "")
        problems = self.run_all()
        self.assertEqual(problems, ["no tutorial project generator in %s" % self.root])
        with open(os.path.join(self.dest, "tutorials.txt"), encoding="utf-8") as f:
            self.assertEqual(f.read(), "")

    def test_main_status(self):
        self.generator("A/tutorial/make_good.py", GOOD)
        self.assertEqual(make.main(["run", "--renderer", self.renderer, "--out", self.dest, self.root]), 0)
        self.assertEqual(check.main(["--renderer", self.renderer, os.path.join(self.dest, "good.zip")]), 0)
        self.generator("B/tutorial/make_fails.py", FAILS)
        stderr = io.StringIO()
        with contextlib.redirect_stderr(stderr):
            self.assertEqual(make.main(["run", "--renderer", self.renderer, "--out", self.dest, self.root]), 1)
        self.assertIn("Error: openfx-misc/B/tutorial/make_fails.py failed", stderr.getvalue())


if __name__ == "__main__":
    unittest.main()
