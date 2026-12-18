#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

"""Unit tests of run_render_soak_test.py that need no NatronRenderer: the backtraces that NatronRenderer prints itself
(NATRON_BACKTRACE_COMMAND, #2189), and the watchdog, which must not take them for a stall.

Usage: check_render_soak_script.py (ctest: RenderSoakScriptTest). A child Python plays NatronRenderer.
"""

import os
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import run_render_soak_test as soak  # noqa: E402  pylint: disable=wrong-import-position


class BacktraceSections(unittest.TestCase):
    """backtrace_sections(): the lines of each backtrace, an unfinished one included."""

    def test_sections(self):
        lines = ["frame 1", soak.BACKTRACE_BEGIN + ": SIGABRT, on thread 12 (0xc)", "Thread 1", "#0 abort",
                 soak.BACKTRACE_END + " (status 0)", "frame 2", soak.BACKTRACE_BEGIN + ": second", "#0 unfinished"]
        self.assertEqual(lines[1:5] + lines[6:], soak.backtrace_sections(lines))

    def test_none(self):
        self.assertEqual([], soak.backtrace_sections(["frame 1", "frame 2"]))


class BacktraceCommand(unittest.TestCase):
    """backtrace_command(): gdb attached to NatronRenderer, quoted for each system, or None."""

    def setUp(self):
        patcher = mock.patch.dict(os.environ)
        patcher.start()
        self.addCleanup(patcher.stop)
        os.environ.pop("NATRON_BACKTRACE_COMMAND", None)

    def test_wrapped_or_no_gdb(self):
        self.assertIsNone(soak.backtrace_command(True))
        with mock.patch.dict(os.environ, {"SOAK_GDB": ""}), mock.patch("shutil.which", return_value=None):
            self.assertIsNone(soak.backtrace_command(False))

    def test_environment_is_kept(self):
        with mock.patch.dict(os.environ, {"NATRON_BACKTRACE_COMMAND": "my-debugger %p"}):
            self.assertEqual("my-debugger %p", soak.backtrace_command(True))

    def test_command(self):
        gdb = os.path.join(tempfile.gettempdir(), "a dir", "gdb")
        for platform in ("linux", "win32"):
            with mock.patch.dict(os.environ, {"SOAK_GDB": gdb}), mock.patch.object(sys, "platform", platform):
                cmd = soak.backtrace_command(False)
            self.assertIn(" -p %p ", cmd)
            self.assertIn("thread apply all bt", cmd)
            if platform == "linux":
                # run with /bin/sh: the path with a space stays one word
                self.assertEqual(gdb, shlex.split(cmd)[0])
            else:
                self.assertTrue(cmd.startswith('"%s" ' % gdb), cmd)
        with mock.patch.object(sys, "platform", "darwin"):
            self.assertIsNone(soak.backtrace_command(False))


class BacktraceWindowWatchdog(soak.Watchdog):
    """A Watchdog whose stall timeout applies only from the child's BACKTRACE_BEGIN line to its BACKTRACE_END line.

    Before and after them, the child's Python starts and exits, which takes more than the 1 s stall timeout on a
    loaded machine (ctest -j): those get START_EXIT_GRACE instead, so only the silence inside the backtrace is tested.
    _follow() reads stall_timeout with the lock held, so self.lines is safe to read here.
    """

    START_EXIT_GRACE = 60.

    @property
    def stall_timeout(self):
        begun = any(line.startswith(soak.BACKTRACE_BEGIN) for line in self.lines)
        ended = any(line.startswith(soak.BACKTRACE_END) for line in self.lines)
        return self._stall_timeout if begun and not ended else self.START_EXIT_GRACE

    @stall_timeout.setter
    def stall_timeout(self, value):
        self._stall_timeout = value


class WatchdogDuringBacktrace(unittest.TestCase):
    """A child that is silent for longer than the stall timeout: a stall, unless it is printing its backtraces."""

    def run_child(self, code, watchdog_class=soak.Watchdog):
        with tempfile.TemporaryDirectory() as work:
            log = os.path.join(work, "log.txt")  # not in out_dir, whose files are the progress of a render
            out_dir = os.path.join(work, "out")
            os.makedirs(out_dir)
            watchdog = watchdog_class([sys.executable, "-c", code], dict(os.environ), out_dir, 1., log, False)
            with mock.patch.object(soak, "dump_backtraces", return_value="(backtraces)"):
                status, stalled, _ = watchdog.run()
            return status, stalled, watchdog.output_lines()

    def test_backtrace_is_not_a_stall(self):
        # 4 s of silence inside the backtrace, past the 1 s stall timeout: only the backtrace's own timeout applies
        code = ("import sys, time; print(%r, flush=True); time.sleep(4); print(%r, flush=True)"
                % (soak.BACKTRACE_BEGIN + ": test", soak.BACKTRACE_END + " (status 0)"))
        status, stalled, lines = self.run_child(code, BacktraceWindowWatchdog)
        self.assertFalse(stalled)
        self.assertEqual(0, status)
        self.assertEqual(2, len(soak.backtrace_sections(lines)))

    def test_silence_is_a_stall(self):
        status, stalled, _ = self.run_child("import time; time.sleep(30)")
        self.assertTrue(stalled)
        self.assertIsNone(status)


class CacheDirOption(unittest.TestCase):
    """A Natron without --cache-dir (a package built before it): the runs give NATRON_DISK_CACHE_PATH only."""

    def setUp(self):
        patcher = mock.patch.object(soak.natronrunner, "CACHE_DIR_OPTION", True)
        patcher.start()
        self.addCleanup(patcher.stop)

    @staticmethod
    def fake_natron(usage):
        """A command that prints usage for -h, as Natron -h prints its options."""
        return [sys.executable, "-c", "import sys; print(%r if sys.argv[1:] == ['-h'] else 'not -h')" % usage]

    def test_detected(self):
        self.assertTrue(soak.natronrunner.has_cache_dir_option(self.fake_natron("  --cache-dir <folder>\n  -v")))
        self.assertFalse(soak.natronrunner.has_cache_dir_option(self.fake_natron("  --clear-cache\n  -v")))

    def test_commands(self):
        env = {"NATRON_DISK_CACHE_PATH": "/tmp/cache"}
        cmd = ["NatronRenderer", "-w", "Write1", "p.ntp"]
        self.assertEqual(["NatronRenderer", "--cache-dir", "/tmp/cache"] + cmd[1:],
                         soak.natronrunner.with_cache_dir(cmd, env))
        soak.natronrunner.CACHE_DIR_OPTION = False
        self.assertEqual(cmd, soak.natronrunner.with_cache_dir(cmd, env))
        self.assertEqual(cmd, soak.Watchdog(cmd, env, "out", 10, "log.txt", False).cmd)


class SetupFailure(unittest.TestCase):
    """The soak stops when every run of the first full cycle failed without a stall (#2737)."""

    def setUp(self):
        self.work = tempfile.mkdtemp(prefix="soak-check-")
        self.addCleanup(shutil.rmtree, self.work, ignore_errors=True)
        self.summary = os.path.join(self.work, "job-summary.md")

    def soak(self, args, results, job_summary=True):
        """Runs run_soak() with the runs giving results in turn (a fake one_run()); returns (status, runs)."""
        opts = soak.parse_args(["NatronRenderer"] + (["--job-summary", self.summary] if job_summary else []) + args)
        runs = []

        def one_run(index, renderer, wrapper, work, graph, setup, driver, config, opts, with_stats):
            runs.append((graph, driver, config))
            return {"run": index, "graph": graph, "driver": driver, "config": config, "frames": 10, "writers": 1,
                    "stats": with_stats, "result": results[min(index, len(results) - 1)], "seconds": 1.,
                    "longest_gap": 1., "details": ""}

        with mock.patch.object(soak, "one_run", one_run), \
                mock.patch.object(soak, "setup_baymax", return_value=[]), \
                mock.patch.object(soak, "setup_graph", return_value=("p.ntp", {"Write1": "w#.png"})), \
                mock.patch.object(soak, "write_input_sequence"):
            status = soak.run_soak(renderer="NatronRenderer", wrapper=[], work=self.work, opts=opts)
        return status, runs

    def job_summary(self):
        with open(self.summary) as f:
            return f.read()

    def test_one_combination(self):
        # BayMax alone, one configuration (render soak run 48808732798): the first cycle is 3 runs
        status, runs = self.soak(["--graphs", "baymax", "--configs", "parallel2", "--runs", "100"], ["FAIL"])
        self.assertEqual(1, status)
        self.assertEqual(3, len(runs))
        self.assertIn("SOAK STOPPED: every one of the 3 runs", self.job_summary())

    def test_full_cycle(self):
        # 2 graphs x 2 drivers x 2 configurations: every pair runs once in the first 8 runs
        status, runs = self.soak(["--graphs", "writers,sequential", "--configs", "default,1thread",
                                  "--runs", "100"], ["FAIL"])
        self.assertEqual(1, status)
        self.assertEqual(8, len(runs))
        self.assertEqual(8, len(set(runs)))

    def test_a_stall_or_a_pass_keeps_it_going(self):
        for first in ("STALL", "ok"):
            with self.subTest(first=first):
                status, runs = self.soak(["--graphs", "baymax", "--configs", "parallel2", "--runs", "6"],
                                         [first, "FAIL"])
                self.assertEqual(1, status)
                self.assertEqual(6, len(runs))
                self.assertNotIn("SOAK STOPPED", self.job_summary())

    def test_no_job_summary(self):
        # without --job-summary (the ctest runs, in CI jobs that have a job summary too), nothing is written
        status, _ = self.soak(["--graphs", "baymax", "--configs", "parallel2", "--runs", "100"], ["FAIL"],
                              job_summary=False)
        self.assertEqual(1, status)
        self.assertFalse(os.path.exists(self.summary))

    def test_passed(self):
        status, runs = self.soak(["--graphs", "baymax", "--configs", "parallel2", "--runs", "4"], ["ok"])
        self.assertEqual(0, status)
        self.assertEqual(4, len(runs))
        self.assertIn("Soak: 4 runs, 0 failed (0 stalls)", self.job_summary())


if __name__ == "__main__":
    unittest.main(verbosity=2)
