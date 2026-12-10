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

"""Headless test: NatronRenderer removes the lock file of the project it loaded, error exits included (#2557).

Usage: run_renderer_lock_file_test.py /path/to/NatronRenderer [--debugger]

A first NatronRenderer -t run saves an empty project p.ntp. Then each case runs
"NatronRenderer -l <script> p.ntp", whose script checks that p.ntp.lock exists while the project is
open, and:
- "raise": the script raises an exception (exit status 1);
- "nowriter": the script does nothing, and the project has no Write node to render (exit status 1);
- "sysexit": the script calls sys.exit(3) (exit status 3);
- "quit": the script calls natron.quit(0) (exit status 0);
- "foreign": the "raise" case, with a lock that another process wrote before the run (PID 1, on
  another host): NatronRenderer must leave it as it is, the lock of a session that has the project
  open.
After each run, except in the foreign case, p.ntp.lock must be gone (it stayed after the error exits,
and the next GUI session asked whether the project was open elsewhere), and p.ntp must be unchanged.

No plug-in is needed. Exit status: 0 on success, 1 on failure. --debugger runs NatronRenderer under
natron-lldb.sh, or set NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner

TIMEOUT = 120  # seconds per run

SAVE_SCRIPT = """
import sys
from NatronEngine import natron
if not app1.saveProjectAs(%r):
    sys.exit(2)
natron.quit(0)
"""

# The first line of each case's -l script: the lock of the loaded project exists
CHECK_LOCK = """
import os, sys
from NatronEngine import natron
sys.stdout.write("LOCK %%s\\n" %% ("present" if os.path.exists(%r) else "missing"))
sys.stdout.flush()
"""

CASES = [
    ("raise", 'raise RuntimeError("lock file test")\n', 1),
    ("nowriter", "", 1),
    ("sysexit", "sys.exit(3)\n", 3),
    ("quit", "natron.quit(0)\n", 0),
    ("foreign", 'raise RuntimeError("lock file test")\n', 1),
]

# The lock of another session (Project::createLockFile(): date, author, PID, host)
FOREIGN_LOCK = b"Thu Dec 10 12:00:00 2026\nsomeone\n1\nother-host.invalid"


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    renderer = argv[1]
    cmd_wrapper = natronrunner.wrapper(argv[2:])
    out_dir = tempfile.mkdtemp(prefix="natron-lock-file-test-")
    try:
        env = natronrunner.natron_env(out_dir)
        project = os.path.join(out_dir, "p.ntp")
        lock = project + ".lock"
        save = os.path.join(out_dir, "save.py")
        with open(save, "w") as f:
            f.write(SAVE_SCRIPT % project)
        status, out = natronrunner.run(cmd_wrapper + [renderer, "--no-settings", "-t", save], env, TIMEOUT)
        sys.stdout.write(out)
        if status != 0 or not os.path.isfile(project):
            print("FAILED: the project was not saved (exit status %s)" % status)
            return 1
        if os.path.exists(lock):
            print("FAILED: the lock file stays after the save run")
            return 1
        with open(project, "rb") as f:
            saved = f.read()
        ok = True
        for name, code, expected in CASES:
            print("Case %s:" % name)
            script = os.path.join(out_dir, name + ".py")
            with open(script, "w") as f:
                f.write(CHECK_LOCK % lock + code)
            if name == "foreign":
                with open(lock, "wb") as f:
                    f.write(FOREIGN_LOCK)
            status, out = natronrunner.run(cmd_wrapper + [renderer, "--no-settings", "-l", script, project], env, TIMEOUT)
            sys.stdout.write(out)
            if status is None:
                print("FAILED (%s): timeout after %d s" % (name, TIMEOUT))
                ok = False
                continue
            lines = [line.strip() for line in out.splitlines()]
            if "LOCK present" not in lines:
                print("FAILED (%s): the script did not see the lock file of the open project" % name)
                ok = False
            if status != expected:
                print("FAILED (%s): exit status %d instead of %d" % (name, status, expected))
                ok = False
            if name == "foreign":
                if not os.path.exists(lock):
                    print("FAILED (foreign): the lock of another session was removed")
                    ok = False
                else:
                    with open(lock, "rb") as f:
                        if f.read() != FOREIGN_LOCK:
                            print("FAILED (foreign): the lock of another session was changed")
                            ok = False
                    os.remove(lock)
            elif os.path.exists(lock):
                print("FAILED (%s): %s stays after the exit" % (name, lock))
                os.remove(lock)
                ok = False
            with open(project, "rb") as f:
                if f.read() != saved:
                    print("FAILED (%s): the project file was written" % name)
                    ok = False
            backups = [e for e in os.listdir(out_dir) if e.startswith("p.ntp.~")]
            if backups:
                print("FAILED (%s): backups of the project were written: %s" % (name, " ".join(backups)))
                ok = False
        if ok:
            print("renderer lock file test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
