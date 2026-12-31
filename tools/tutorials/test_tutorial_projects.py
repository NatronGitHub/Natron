#!/usr/bin/env python3
"""Unit tests of make_tutorial_projects.py, check_tutorial_project.py and of set_params, check_params, set_curve,
check_curve, set_keys, check_keys, set_colorspace, check_colorspace, finish_project and load_project of the User
Guide's Documentation/source/guide/tutorial_project.py, without Natron.

A fake NatronRenderer (a Python script) stands for Natron: it runs the generators with Python, and
for the load check prints the line of a passing project unless the project holds UNLOADABLE.

Run from anywhere:
    python3 -m unittest discover -s tools/tutorials -p 'test_*.py'
"""

from __future__ import annotations

import contextlib
import hashlib
import io
import os
import random
import stat
import subprocess
import sys
import tempfile
import textwrap
import unittest
import zipfile
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_tutorial_project as check  # noqa: E402  # pyright: ignore[reportMissingImports]  (next to this file)
import make_tutorial_projects as make  # noqa: E402  # pyright: ignore[reportMissingImports]

GUIDE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Documentation", "source", "guide")
sys.path.insert(0, GUIDE)
import tutorial_project  # noqa: E402  # pyright: ignore[reportMissingImports]  (the User Guide's generators' helper)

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
# the folder where it runs, saved in the project (as Natron 2.5 does for [Project])
LEAKS_CWD = "import os\nwith open('leak.ntp', 'wb') as f:\n    f.write(os.getcwd().encode())\n"
FAILS = "raise SystemExit('cannot create the node')\n"
UNLOADABLE = "with open('broken.ntp', 'wb') as f:\n    f.write(b'UNLOADABLE')\n"
NO_PROJECT = "with open('notes.txt', 'w') as f:\n    f.write('no project')\n"
# saves the SOURCE_DATE_EPOCH that it gets, as NatronRenderer saves its time in a project
SAVES_EPOCH = "import os\nwith open('epoch.ntp', 'w') as f:\n    f.write(os.environ['SOURCE_DATE_EPOCH'])\n"
# 2026-12-31 08:00:01 UTC (an odd second: a zip file entry holds even seconds)
EPOCH = 1798704001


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
    """write_zip: the same files give the same zip file, folders included, its entries dated by the epoch."""

    def test_reproducible(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = os.path.join(tmp, "out")
            write(os.path.join(folder, "a.ntp"), "x")
            write(os.path.join(folder, "footage", "02_3c", ".keep"), "")
            os.makedirs(os.path.join(folder, "empty"))
            first, second = os.path.join(tmp, "1.zip"), os.path.join(tmp, "2.zip")
            make.write_zip(folder, first, EPOCH)
            os.utime(os.path.join(folder, "a.ntp"), (0, 0))
            os.chmod(os.path.join(folder, "a.ntp"), 0o600)
            make.write_zip(folder, second, EPOCH)
            with open(first, "rb") as f1, open(second, "rb") as f2:
                self.assertEqual(f1.read(), f2.read())
            with zipfile.ZipFile(first) as z:
                self.assertEqual(z.namelist(), ["a.ntp", "empty/", "footage/", "footage/02_3c/", "footage/02_3c/.keep"])
                for info in z.infolist():
                    self.assertEqual(info.date_time, (2026, 12, 31, 8, 0, 0), info.filename)
                    self.assertEqual(info.create_system, 3, info.filename)
                self.assertEqual(z.getinfo("a.ntp").external_attr >> 16, 0o100644)

    def test_dates(self):
        with tempfile.TemporaryDirectory() as tmp:
            write(os.path.join(tmp, "out", "a.ntp"), "x")
            archive = os.path.join(tmp, "a.zip")
            make.write_zip(os.path.join(tmp, "out"), archive, EPOCH + 86400)
            with zipfile.ZipFile(archive) as z:
                self.assertEqual(z.getinfo("a.ntp").date_time, (2027, 1, 1, 8, 0, 0))
            # before 1980, which a zip file can't hold: 1980-01-01
            make.write_zip(os.path.join(tmp, "out"), archive, 0)
            with zipfile.ZipFile(archive) as z:
                self.assertEqual(z.getinfo("a.ntp").date_time, (1980, 1, 1, 0, 0, 0))


def git(folder: str, *args: str, epoch: int = EPOCH) -> str:
    """Runs git in a folder, with a fixed identity and a given commit time, and returns its output."""
    env = dict(os.environ, GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@example.com", GIT_COMMITTER_NAME="t",
               GIT_COMMITTER_EMAIL="t@example.com", GIT_AUTHOR_DATE="@%d +0100" % epoch,
               GIT_COMMITTER_DATE="@%d +0100" % epoch, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
    return subprocess.run(["git", "-C", folder] + list(args), env=env, check=True, capture_output=True,
                          text=True).stdout


class EpochTest(unittest.TestCase):
    """environment_epoch and commit_epoch: SOURCE_DATE_EPOCH if it is set, else the generator's commit time."""

    def test_variable(self):
        for value, epoch in ((" 1234 ", 1234), ("", None), ("4354819198", make.ZIP_LAST)):
            with mock.patch.dict(os.environ, {"SOURCE_DATE_EPOCH": value}):
                self.assertEqual(make.environment_epoch(), epoch)
        with mock.patch.dict(os.environ):
            os.environ.pop("SOURCE_DATE_EPOCH", None)
            self.assertIsNone(make.environment_epoch())
        # only ASCII digits, as Natron reads it
        for value in ("-1", "1e9", "soon", "\u0663", "\u00b2"):
            with mock.patch.dict(os.environ, {"SOURCE_DATE_EPOCH": value}):
                with self.assertRaisesRegex(ValueError, "is not a number of seconds"):
                    make.environment_epoch()
        # past the last date of a zip file entry
        for value in ("4354819199", "99999999999999999999"):
            with mock.patch.dict(os.environ, {"SOURCE_DATE_EPOCH": value}):
                with self.assertRaisesRegex(ValueError, "is past 2107-12-31 23:59:58 UTC"):
                    make.environment_epoch()

    def test_commit_time(self):
        with tempfile.TemporaryDirectory() as root, \
                mock.patch.dict(os.environ, {"GIT_CEILING_DIRECTORIES": os.path.dirname(root)}):
            generator = os.path.join(root, "doc", "tutorial", "make_a.py")
            write(generator, "")
            with self.assertRaisesRegex(ValueError, "git gives no commit time for .*: set SOURCE_DATE_EPOCH"):
                make.commit_epoch(generator)
            git(root, "init", "-q")
            with self.assertRaisesRegex(ValueError, "git gives no commit time for .*: set SOURCE_DATE_EPOCH"):
                make.commit_epoch(generator)
            git(root, "add", ".")
            git(root, "commit", "-q", "-m", "a")
            # a later commit that doesn't change the generator keeps its time
            write(os.path.join(root, "doc", "tutorial", "page.md"), "")
            git(root, "add", ".")
            git(root, "commit", "-q", "-m", "b", epoch=EPOCH + 1000)
            self.assertEqual(make.commit_epoch(generator), EPOCH)
            # a generator that is not committed yet: the time of HEAD
            write(os.path.join(root, "doc", "tutorial", "make_new.py"), "")
            self.assertEqual(make.commit_epoch(os.path.join(root, "doc", "tutorial", "make_new.py")), EPOCH + 1000)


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
        patch = mock.patch.dict(os.environ, {"SOURCE_DATE_EPOCH": str(EPOCH)})
        patch.start()
        self.addCleanup(patch.stop)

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

    def test_commit_time(self):
        # without SOURCE_DATE_EPOCH: the commit time of the generator, and an error outside a git checkout
        del os.environ["SOURCE_DATE_EPOCH"]
        os.environ["GIT_CEILING_DIRECTORIES"] = self.tmp.name
        self.generator("A/tutorial/make_epoch.py", SAVES_EPOCH)
        other = os.path.join(self.tmp.name, "openfx-io")
        write(os.path.join(other, "B", "tutorial", "make_good.py"), GOOD)
        git(self.root, "init", "-q")
        git(self.root, "add", ".")
        git(self.root, "commit", "-q", "-m", "a")
        problems = make.run_all(self.renderer, [self.root, other], self.dest, [])
        self.assertEqual(len(problems), 1, problems)
        self.assertRegex(problems[0], r"^git gives no commit time for .*make_good.py \(.*\): set SOURCE_DATE_EPOCH$")
        with zipfile.ZipFile(os.path.join(self.dest, "epoch.zip")) as z:
            # the generator got it, and the entries are dated by it
            self.assertEqual(z.read("epoch.ntp"), str(EPOCH).encode())
            self.assertEqual(z.getinfo("epoch.ntp").date_time, (2026, 12, 31, 8, 0, 0))
        self.assertFalse(os.path.exists(os.path.join(self.dest, "good.zip")))

    def test_two_runs(self):
        """An unchanged generator gives the same zip file again: later, elsewhere, after another commit."""
        del os.environ["SOURCE_DATE_EPOCH"]
        self.generator("A/tutorial/make_epoch.py",
                       SAVES_EPOCH + "os.mkdir('footage')\nopen('README.txt', 'w').close()\n")
        git(self.root, "init", "-q")
        git(self.root, "add", ".")
        git(self.root, "commit", "-q", "-m", "a")
        digests = []
        for n, zone in enumerate(("UTC", "Asia/Tokyo")):
            with mock.patch.dict(os.environ, {"TZ": zone}):
                self.dest = os.path.join(self.tmp.name, "dest%d" % n)
                self.assertEqual(self.run_all(), [])
            with open(os.path.join(self.dest, "epoch.zip"), "rb") as f:
                digests.append(hashlib.sha256(f.read()).hexdigest())
            self.generator("README.md", "change %d" % n)
            git(self.root, "add", ".")
            git(self.root, "commit", "-q", "-m", "b", epoch=EPOCH + 86400)
        self.assertEqual(digests[0], digests[1])

    def test_bad_variable(self):
        # an error, once for both roots, and no generator runs: not a traceback
        self.generator("A/tutorial/make_good.py", GOOD)
        other = os.path.join(self.tmp.name, "openfx-io")
        write(os.path.join(other, "B", "tutorial", "make_good2.py"), GOOD)
        for value, message in (("1e9", "is not a number of seconds"), ("4354819199", "is past 2107-12-31")):
            with self.subTest(value=value):
                os.environ["SOURCE_DATE_EPOCH"] = value
                self.dest = os.path.join(self.tmp.name, "dest-" + value)
                problems = make.run_all(self.renderer, [self.root, other], self.dest, [])
                self.assertEqual(len(problems), 1, problems)
                self.assertIn(message, problems[0])
                self.assertEqual(sorted(os.listdir(self.dest)), ["logs", "tutorials.txt"])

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


class HelperParam:
    """A parameter of a fake node, for tutorial_project.set_params."""

    def __init__(self, dimensions: int = 1):
        self.values = [None] * dimensions

    def getNumDimensions(self) -> int:  # noqa: N802  (Natron's name)
        return len(self.values)

    def set(self, value) -> None:
        self.values = [value] * len(self.values)

    def setValue(self, value, dimension: int) -> None:  # noqa: N802
        self.values[dimension] = value

    def getValue(self, dimension: int = 0):  # noqa: N802
        return self.values[dimension]


class HelperChoiceParam(HelperParam):
    """A choice parameter: an option ID that it lacks keeps the old value."""

    OPTIONS = ("over", "plus")

    def set(self, value) -> None:
        if isinstance(value, int):
            if 0 <= value < len(self.OPTIONS):
                self.values = [self.OPTIONS[value]]
        elif value in self.OPTIONS:
            self.values = [value]

    def getValueID(self) -> str:  # noqa: N802
        return self.values[0]

    def getNumOptions(self) -> int:  # noqa: N802
        return len(self.OPTIONS)


class HelperNode:
    """A node with a choice parameter, a colour and a number."""

    def __init__(self):
        self.params = {"operation": HelperChoiceParam(), "color": HelperParam(4), "size": HelperParam()}

    def getParam(self, name: str):  # noqa: N802
        return self.params.get(name)

    def getScriptName(self) -> str:  # noqa: N802
        return "Node1"

    def getLabel(self) -> str:  # noqa: N802
        return "Node1"

    def getPluginID(self) -> str:  # noqa: N802
        return "fr.inria.built-in.Write"


class HelperReadNode(HelperNode):
    """A Read node: its File Colorspace is the input one."""

    def getPluginID(self) -> str:  # noqa: N802
        return "fr.inria.built-in.Read"


class SetParamsTest(unittest.TestCase):
    """tutorial_project.set_params: choice option IDs, indices, tuples and lists."""

    def setUp(self):
        engine = type("NatronEngine", (), {"ChoiceParam": HelperChoiceParam})
        sys.modules["NatronEngine"] = engine  # type: ignore[assignment]
        self.addCleanup(sys.modules.pop, "NatronEngine", None)
        self.node = HelperNode()

    def test_values(self):
        """An option ID or index, a list or tuple per dimension, a number for all of them."""
        tutorial_project.set_params(self.node, {"operation": "plus", "color": [0.1, 0.2, 0.3, 1.0], "size": 3})
        self.assertEqual(self.node.params["operation"].values, ["plus"])
        self.assertEqual(self.node.params["color"].values, [0.1, 0.2, 0.3, 1.0])
        self.assertEqual(self.node.params["size"].values, [3])
        tutorial_project.set_params(self.node, {"operation": 0, "color": 0.5})
        self.assertEqual(self.node.params["operation"].values, ["over"])
        self.assertEqual(self.node.params["color"].values, [0.5] * 4)

    def test_choice_index(self):
        """A choice is set by option index; an index it lacks stops."""
        tutorial_project.set_params(self.node, {"operation": 1})
        self.assertEqual(self.node.params["operation"].values, ["plus"])
        for wrong in (2, -1):
            with self.subTest(value=wrong), self.assertRaises(SystemExit):
                tutorial_project.set_params(self.node, {"operation": wrong})
        self.assertEqual(self.node.params["operation"].values, ["plus"])

    def test_choice_other_values(self):
        """A choice takes only an option ID or index: a boolean, a float or a tuple stops."""
        for wrong in (True, 1.0, (1,), [0]):
            with self.subTest(value=wrong), self.assertRaises(SystemExit):
                tutorial_project.set_params(self.node, {"operation": wrong})
        self.assertEqual(self.node.params["operation"].values, [None])

    def test_stops(self):
        """A missing option ID, a tuple or list of the wrong length, or a missing parameter stops."""
        for values in ({"operation": "minus"}, {"color": (1.0, 1.0, 1.0)}, {"color": [1.0] * 5}, {"blur": 1}):
            with self.subTest(values=values):
                with self.assertRaises(SystemExit):
                    tutorial_project.set_params(self.node, values)


class HelperProject:
    """A loaded project that holds one node, labelled Node1."""

    def __init__(self, node):
        self.node = node

    def getChildren(self):  # noqa: N802
        return [self.node]


class CheckParamsTest(unittest.TestCase):
    """tutorial_project.check_params: option IDs, numbers within 1e-6, one number for every dimension."""

    def setUp(self):
        engine = type("NatronEngine", (), {"ChoiceParam": HelperChoiceParam})
        sys.modules["NatronEngine"] = engine  # type: ignore[assignment]
        self.addCleanup(sys.modules.pop, "NatronEngine", None)
        node = HelperNode()
        tutorial_project.set_params(node, {"operation": "plus", "color": (0.1, 0.2, 0.3, 1.0), "size": 3.0})
        self.project = HelperProject(node)

    def test_same(self):
        """The values set, a number within 1e-6 and a choice by its option ID pass."""
        tutorial_project.check_params(
            self.project, "p.ntp", "Node1", {"operation": "plus", "color": [0.1, 0.2, 0.3 + 5e-7, 1.0], "size": 3}
        )
        tutorial_project.set_params(self.project.node, {"color": 0.5})
        tutorial_project.check_params(self.project, "p.ntp", "Node1", {"color": 0.5})

    def test_differs(self):
        """Another option, a number off by more than 1e-6, a missing dimension or parameter, or no node stops."""
        for label, values in (
            ("Node1", {"operation": "over"}),
            ("Node1", {"color": (0.1, 0.2, 0.3 + 2e-6, 1.0)}),
            ("Node1", {"color": (0.1, 0.2, 0.3)}),
            ("Node1", {"color": 0.1}),
            ("Node1", {"blur": 1}),
            ("Node2", {"size": 3}),
        ):
            with self.subTest(label=label, values=values), self.assertRaises(SystemExit):
                tutorial_project.check_params(self.project, "p.ntp", label, values)


class HelperColorspaceParam(HelperChoiceParam):
    """A File Colorspace menu: option IDs are colour space names after their family, if any."""

    OPTIONS = ("Utilities/Utility - Raw Data", "Spaces/Linear sRGB \u2215 REC.709 D65", "Curves/Rec 709 Curve", "sRGB")

    def getOption(self, index: int) -> str:  # noqa: N802
        return self.OPTIONS[index]


class HelperStuckColorspaceParam(HelperColorspaceParam):
    """A File Colorspace menu that keeps its value."""

    def set(self, value) -> None:
        pass


class SetColorspaceTest(unittest.TestCase):
    """tutorial_project.set_colorspace: the first name the config has, set through the menu, marked as chosen."""

    def setUp(self):
        engine = type("NatronEngine", (), {"ChoiceParam": HelperChoiceParam})
        sys.modules["NatronEngine"] = engine  # type: ignore[assignment]
        self.addCleanup(sys.modules.pop, "NatronEngine", None)
        self.node = HelperNode()
        self.node.params["ocioOutputSpaceIndex"] = HelperColorspaceParam()
        self.node.params["ocioOutputSpaceSet"] = HelperParam()

    def test_option_is(self):
        """A name matches the option itself or the part after a family and a slash, never a part of a name."""
        self.assertTrue(tutorial_project.colorspace_option_is("Curves/Rec 709 Curve", "Rec 709 Curve"))
        self.assertTrue(tutorial_project.colorspace_option_is("sRGB", "sRGB"))
        self.assertFalse(tutorial_project.colorspace_option_is("Spaces/Linear sRGB / REC.709 D65", "sRGB"))
        # a slash of the name is a division slash in the menu; a plain slash there would be a family
        self.assertTrue(tutorial_project.colorspace_option_is("Spaces/Linear sRGB \u2215 REC.709 D65",
                                                              "Linear sRGB / REC.709 D65"))
        self.assertFalse(tutorial_project.colorspace_option_is("Spaces/Linear sRGB / REC.709 D65",
                                                               "Linear sRGB / REC.709 D65"))
        self.assertFalse(tutorial_project.colorspace_option_is("Spaces/Linear sRGB \u2215 REC.709 D65", "REC.709 D65"))
        self.assertFalse(tutorial_project.colorspace_option_is("Curves/Rec 709 Curve", "709 Curve"))

    def test_first_name_found(self):
        """Names the config lacks are skipped; the menu gets the option of the first one it has, marked as chosen."""
        tutorial_project.set_colorspace(self.node, ("nuke_rec709", "Rec 709 Curve", "sRGB"))
        self.assertEqual(self.node.params["ocioOutputSpaceIndex"].values, ["Curves/Rec 709 Curve"])
        self.assertEqual(self.node.params["ocioOutputSpaceSet"].values, [True])
        tutorial_project.set_colorspace(self.node, ("Linear sRGB / REC.709 D65",))
        self.assertEqual(self.node.params["ocioOutputSpaceIndex"].values, ["Spaces/Linear sRGB \u2215 REC.709 D65"])

    def test_without_chosen_flag(self):
        """A writer without the ocioOutputSpaceSet parameter only gets the menu set."""
        del self.node.params["ocioOutputSpaceSet"]
        tutorial_project.set_colorspace(self.node, ("sRGB",))
        self.assertEqual(self.node.params["ocioOutputSpaceIndex"].values, ["sRGB"])

    def test_read_node(self):
        """A Read node gets its input menu set and marked as chosen, and its output menu is left alone."""
        node = HelperReadNode()
        node.params.update(
            ocioInputSpaceIndex=HelperColorspaceParam(),
            ocioInputSpaceSet=HelperParam(),
            ocioOutputSpaceIndex=HelperColorspaceParam(),
        )
        tutorial_project.set_colorspace(node, ("sRGB",))
        self.assertEqual(node.params["ocioInputSpaceIndex"].values, ["sRGB"])
        self.assertEqual(node.params["ocioInputSpaceSet"].values, [True])
        self.assertEqual(node.params["ocioOutputSpaceIndex"].values, [None])

    def test_file_colorspace(self):
        """A Read node's File Colorspace is its input one, a Write node's its output one."""
        self.assertEqual(tutorial_project.file_colorspace(HelperReadNode()), "ocioInputSpace")
        self.assertEqual(tutorial_project.file_colorspace(self.node), "ocioOutputSpace")

    def test_check_colorspace(self):
        """The space set and marked as chosen passes; another space, or one not marked as chosen, stops."""
        project = HelperProject(self.node)
        tutorial_project.set_colorspace(self.node, ("Rec 709 Curve",))
        tutorial_project.check_colorspace(project, "p.ntp", "Node1", ("nuke_rec709", "Rec 709 Curve"))
        with self.assertRaises(SystemExit):
            tutorial_project.check_colorspace(project, "p.ntp", "Node1", ("sRGB",))
        self.node.params["ocioOutputSpaceSet"].set(False)
        with self.assertRaises(SystemExit):
            tutorial_project.check_colorspace(project, "p.ntp", "Node1", ("Rec 709 Curve",))
        del self.node.params["ocioOutputSpaceSet"]
        tutorial_project.check_colorspace(project, "p.ntp", "Node1", ("Rec 709 Curve",))

    def test_stops(self):
        """A config without any of the names, a menu that doesn't take the option, or a node without the menu stops."""
        with self.assertRaises(SystemExit):
            tutorial_project.set_colorspace(self.node, ("nuke_rec709", "rec709"))
        self.assertEqual(self.node.params["ocioOutputSpaceIndex"].values, [None])
        self.assertEqual(self.node.params["ocioOutputSpaceSet"].values, [None])
        self.node.params["ocioOutputSpaceIndex"] = HelperStuckColorspaceParam()
        with self.assertRaises(SystemExit):
            tutorial_project.set_colorspace(self.node, ("sRGB",))
        self.assertEqual(self.node.params["ocioOutputSpaceSet"].values, [None])
        del self.node.params["ocioOutputSpaceIndex"]
        with self.assertRaises(SystemExit):
            tutorial_project.set_colorspace(self.node, ("sRGB",))


class HelperCurveParam:
    """A parametric parameter: control points per curve; a point at an x already used is refused."""

    def __init__(self):
        self.curves = {}

    def deleteAllControlPoints(self, curve: int) -> None:  # noqa: N802
        self.curves[curve] = []

    def addControlPoint(self, curve: int, x: float, y: float):  # noqa: N802
        points = self.curves.setdefault(curve, [])
        if any(px == x for px, _ in points):
            return "eStatusFailed"
        points.append((x, y))
        points.sort()
        return "eStatusOK"

    def getNControlPoints(self, curve: int) -> int:  # noqa: N802
        return len(self.curves.get(curve, []))

    def getNthControlPoint(self, curve: int, i: int):  # noqa: N802
        x, y = self.curves[curve][i]
        return "eStatusOK", x, y, 0.0, 0.0


class HelperAnimatedParam:
    """An animated parameter: a value per frame and dimension, held after the last key."""

    def __init__(self, dimensions: int):
        self.keys = [{} for _ in range(dimensions)]

    def getNumDimensions(self) -> int:  # noqa: N802
        return len(self.keys)

    def setValueAtTime(self, value: float, frame: int, dimension: int) -> None:  # noqa: N802
        self.keys[dimension][frame] = value

    def getValueAtTime(self, frame: int, dimension: int) -> float:  # noqa: N802
        keys = self.keys[dimension]
        return keys[max(f for f in keys if f <= frame)]


class CurveAndKeysTest(unittest.TestCase):
    """tutorial_project.set_curve, check_curve, set_keys and check_keys."""

    def setUp(self):
        status = type("StatusEnum", (), {"eStatusOK": "eStatusOK"})
        engine = type(
            "NatronEngine", (), {"ChoiceParam": HelperChoiceParam, "Natron": type("Natron", (), {"StatusEnum": status})}
        )
        sys.modules["NatronEngine"] = engine  # type: ignore[assignment]
        self.addCleanup(sys.modules.pop, "NatronEngine", None)
        self.node = HelperNode()
        self.node.params.update(lookup=HelperCurveParam(), translate=HelperAnimatedParam(2))
        self.project = HelperProject(self.node)

    def test_curve(self):
        """set_curve replaces the points of one curve; check_curve stops on a moved, missing or extra point."""
        points = ((0.0, 0.0), (0.45, 0.0), (1.0, 1.0))
        tutorial_project.set_curve(self.node, "lookup", 4, ((0.5, 0.5),))
        tutorial_project.set_curve(self.node, "lookup", 4, points)
        self.assertEqual(tutorial_project.curve_points(self.node, "lookup", 4), list(points))
        close = ((0.0, 0.0), (0.45, 5e-7), (1.0, 1.0))
        tutorial_project.check_curve(self.project, "p.ntp", "Node1", "lookup", 4, close)
        for wrong in (((0.0, 0.0), (0.45, 2e-6), (1.0, 1.0)), points[:2], points + ((2.0, 1.0),)):
            with self.subTest(points=wrong), self.assertRaises(SystemExit):
                tutorial_project.check_curve(self.project, "p.ntp", "Node1", "lookup", 4, wrong)
        with self.assertRaises(SystemExit):
            tutorial_project.check_curve(self.project, "p.ntp", "Node1", "lookup", 3, points)

    def test_curve_refused(self):
        """A point that the parameter refuses stops."""
        with self.assertRaises(SystemExit):
            tutorial_project.set_curve(self.node, "lookup", 0, ((0.0, 0.0), (0.0, 1.0)))

    def test_keys(self):
        """A tuple per dimension or one number for all; check_keys stops on another value or tuple length."""
        keys = ((1, (0.0, -160.0)), (20, 3.0))
        tutorial_project.set_keys(self.node, "translate", keys)
        self.assertEqual(self.node.params["translate"].keys, [{1: 0.0, 20: 3.0}, {1: -160.0, 20: 3.0}])
        close = ((1, (0.0, -160.0 + 5e-7)), (20, 3.0))
        tutorial_project.check_keys(self.project, "p.ntp", "Node1", "translate", close)
        for wrong in (((20, (3.0, 3.1)),), ((1, 0.0),), ((20, (3.0,)),)):
            with self.subTest(keys=wrong), self.assertRaises(SystemExit):
                tutorial_project.check_keys(self.project, "p.ntp", "Node1", "translate", wrong)
        with self.assertRaises(SystemExit):
            tutorial_project.set_keys(self.node, "translate", ((1, (1.0, 2.0, 3.0)),))


class HelperPathsParam(HelperParam):
    """The projectPaths parameter: one string."""

    def __init__(self, value: str):
        super().__init__()
        self.values = [value]


class HelperApp:
    """An app that saves the names of its nodes and loads itself."""

    def __init__(self, paths: str):
        self.params = {"projectPaths": HelperPathsParam(paths), "outputFormat": HelperChoiceParam()}
        self.params["outputFormat"].set("over")
        self.nodes: list[str] = []

    def getProjectParam(self, name: str):  # noqa: N802
        return self.params.get(name)

    def saveProjectAs(self, path: str, _format) -> bool:  # noqa: N802
        """Saves the name of each node, one per line, and keeps the previous file as .~1~."""
        if os.path.exists(path):
            os.replace(path, path + ".~1~")
        write(path, "".join(name + "\n" for name in self.nodes))
        return True

    def loadProject(self, _path: str):  # noqa: N802
        return self

    def projectLoadedWithErrors(self) -> bool:  # noqa: N802
        return False

    def getChildren(self) -> list:  # noqa: N802
        return []


class SaveAndLoadTest(unittest.TestCase):
    """tutorial_project.start_project, finish_project and load_project."""

    PATHS = "<Name>OCIO</Name><Value>%s</Value><Name>Project</Name><Value>%s</Value>"

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.target = os.path.join(self.tmp.name, "p.ntp")
        engine = mock.MagicMock(ChoiceParam=HelperChoiceParam)
        sys.modules["NatronEngine"] = engine
        self.addCleanup(sys.modules.pop, "NatronEngine", None)

    def test_finish(self):
        """The nodes made after the first save are saved; only a backup of its own is removed."""
        for had_backup in (False, True):
            with self.subTest(had_backup=had_backup):
                app = HelperApp(self.PATHS % ("/opt/ocio", "/p"))
                if had_backup:
                    write(self.target + ".~1~", "the user's")
                self.assertEqual(tutorial_project.start_project(app, self.target), had_backup)
                app.nodes.append("Read1")
                tutorial_project.finish_project(app, self.target, had_backup)
                with open(self.target, encoding="utf-8") as f:
                    self.assertEqual(f.read(), "Read1\n")
                self.assertEqual(os.path.exists(self.target + ".~1~"), had_backup)

    def test_load_checks_project(self):
        """load_project stops when Natron did not set [Project] again."""
        app = HelperApp(self.PATHS % ("", "/p"))
        self.assertIs(tutorial_project.load_project(app, self.target, "over"), app)
        for paths in (self.PATHS % ("", ""), "<Name>OCIO</Name><Value></Value>"):
            with self.subTest(paths=paths), self.assertRaisesRegex(SystemExit, r"\[Project\] is not set"):
                tutorial_project.load_project(HelperApp(paths), self.target, "over")


if __name__ == "__main__":
    unittest.main()
