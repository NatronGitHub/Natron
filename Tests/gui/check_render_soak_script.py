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


class WatchdogDuringBacktrace(unittest.TestCase):
    """A child that is silent for longer than the stall timeout: a stall, unless it is printing its backtraces."""

    def run_child(self, code):
        with tempfile.TemporaryDirectory() as work:
            log = os.path.join(work, "log.txt")  # not in out_dir, whose files are the progress of a render
            out_dir = os.path.join(work, "out")
            os.makedirs(out_dir)
            watchdog = soak.Watchdog([sys.executable, "-c", code], dict(os.environ), out_dir, 1., log, False)
            with mock.patch.object(soak, "dump_backtraces", return_value="(backtraces)"):
                status, stalled, _ = watchdog.run()
            return status, stalled, watchdog.output_lines()

    def test_backtrace_is_not_a_stall(self):
        code = ("import sys, time; print(%r, flush=True); time.sleep(4); print(%r, flush=True)"
                % (soak.BACKTRACE_BEGIN + ": test", soak.BACKTRACE_END + " (status 0)"))
        status, stalled, lines = self.run_child(code)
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


if __name__ == "__main__":
    unittest.main(verbosity=2)
