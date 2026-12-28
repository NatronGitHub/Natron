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

"""Headless test of the end of NatronRenderer after a crash on a thread (Linux).

Usage: run_renderer_crash_status_test.py /path/to/NatronRenderer

A NatronRenderer -t script reads address 0 on a Python thread. Natron's SIGSEGV handler (Linux) prints the thread and
its backtrace, then the process must end by the signal (SIGSEGV), as without the handler, and print one report. It
called exit(1), which ran the static destructors on the crashed thread while the other threads went on: in a GUI test,
the main thread then crashed in the destroyed global thread pool of openfx-io's OpenEXR, and the test reported that
second crash too.

Exit status: 0 on success, 77 if skipped (a wrapper is set with NATRON_TEST_WRAPPER, whose debugger would catch the
signal first), 1 on failure. Tests/CMakeLists.txt registers it on Linux only, where the handler is installed.
"""

import os
import shutil
import signal
import sys
import tempfile

import natronrunner

TIMEOUT = 300  # seconds

SCRIPT = """
import ctypes, sys, threading
sys.stdout.write("crashing on a thread\\n"); sys.stdout.flush()
thread = threading.Thread(target=ctypes.string_at, args=(0,), name="CrashTest")
thread.start()
thread.join()
sys.stdout.write("the process went on after the crash\\n"); sys.stdout.flush()
"""

REPORT = "Caught segmentation fault (SIGSEGV) from thread"


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    if natronrunner.wrapper(argv[2:]):
        print("SKIP: a wrapper (NATRON_TEST_WRAPPER, --debugger) catches the signal first")
        return natronrunner.SKIP
    out_dir = tempfile.mkdtemp(prefix="natron-crash-status-test-")
    try:
        script = os.path.join(out_dir, "crash.py")
        with open(script, "w") as f:
            f.write(SCRIPT)
        # (no debugger backtraces: only the handler's report)
        env = natronrunner.natron_env(out_dir, NATRON_BACKTRACE_COMMAND=None)
        status, out = natronrunner.run([argv[1], "--no-settings", "-t", script], env, TIMEOUT)
        sys.stdout.write(out)
        if status is None:
            print("FAILED: timeout")
            return 1
        print("NatronRenderer exited with status %d" % status)
        ok = True
        if "crashing on a thread" not in out or "the process went on after the crash" in out:
            print("FAILED: the script should crash on its thread")
            ok = False
        if out.count(REPORT) != 1:
            print("FAILED: one report of the crash expected (%r), got %d" % (REPORT, out.count(REPORT)))
            ok = False
        if status != -signal.SIGSEGV:
            print("FAILED: the process should end by SIGSEGV (status %d)" % -signal.SIGSEGV)
            ok = False
        if ok:
            print("renderer crash status test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
