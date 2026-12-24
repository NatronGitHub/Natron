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

"""Headless test: NatronRenderer removes the lock file of the project it loaded, error exits included (#2557),
and never writes the project file (#2566).

Usage: run_renderer_lock_file_test.py /path/to/NatronRenderer [--debugger]

A first NatronRenderer -t run saves a project p.ntp (text) with a PyPlug, and the test makes it an older
project: one that Natron 2.5 saved with version 1 of the PyPlug, whose version 2 is on the plug-in path. The
load uses version 2 (a project saved by 2.6 keeps its version, #2950). Before 684206ae45 (#2424), the load then
saved the project: a command-line render rewrote the project file, with a backup p.ntp.~1~ (#2566). Then each case
starts from
that older project, with no backup, and runs
"NatronRenderer -l <script> p.ntp", whose script checks that p.ntp.lock exists while the project is
open, and:
- "raise": the script raises an exception (exit status 1);
- "nowriter": the script does nothing, and the project has no Write node to render (exit status 1);
- "sysexit": the script calls sys.exit(3) (exit status 3);
- "quit": the script calls natron.quit(0) (exit status 0);
- "foreign": the "raise" case, with a lock that another process wrote before the run (PID 1, on
  another host): NatronRenderer must leave it as it is, the lock of a session that has the project
  open.
After each run, the PyPlug must have been updated; except in the foreign case, p.ntp.lock must be gone
(it stayed after the error exits, and the next GUI session asked whether the project was open elsewhere); p.ntp
must be unchanged, with no backup.

No plug-in is needed. Exit status: 0 on success, 1 on failure. --debugger runs NatronRenderer under
natron-lldb.sh, or set NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import re
import shutil
import sys
import tempfile

import natronrunner

TIMEOUT = 120  # seconds per run

PYPLUG_ID = "net.natron.test.RendererLockPyPlug"

# A PyPlug, version 2: a group without nodes but its input and output (no OpenFX plug-in needed)
PYPLUG = """
from NatronEngine import *
def getPluginID():
    return %r
def getLabel():
    return "RendererLockPyPlug"
def getVersion():
    return 2
def getGrouping():
    return "Other/Test"
def createInstance(app, group):
    inp = app.createNode("fr.inria.built-in.Input", -1, group)
    out = app.createNode("fr.inria.built-in.Output", -1, group)
    out.connectInput(0, inp)
""" % PYPLUG_ID

# text: the test edits the PyPlug version that the project saved
SAVE_SCRIPT = """
import sys
import NatronEngine
from NatronEngine import natron
if not app1.createNode(%r):
    sys.exit(2)
if not app1.saveProjectAs(%r, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText):
    sys.exit(2)
natron.quit(0)
"""

PYPLUG_VERSION = b"<PythonModuleVersion>%d</PythonModuleVersion>"
# the line of the project load (ProjectPrivate::restoreFromSerialization()) for the updated PyPlug
PYPLUG_UPDATED = "uses the installed version 2; the project, saved by a Natron older than 2.6, has version 1."
# the minor Natron version of the saved project (that of the Natron that runs the test)
SAVED_BY = re.compile(rb"<VersionMinor>\d+</VersionMinor>")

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
        pyplugs = os.path.join(out_dir, "pyplugs")
        os.mkdir(pyplugs)
        with open(os.path.join(pyplugs, "NatronTestRendererLockPyPlug.py"), "w") as f:
            f.write(PYPLUG)
        env = natronrunner.natron_env(out_dir, NATRON_PLUGIN_PATH=pyplugs)
        project = os.path.join(out_dir, "p.ntp")
        lock = project + ".lock"
        save = os.path.join(out_dir, "save.py")
        with open(save, "w") as f:
            f.write(SAVE_SCRIPT % (PYPLUG_ID, project))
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
        if saved.count(PYPLUG_VERSION % 2) != 1:
            print("FAILED: the saved project does not have version 2 of the PyPlug once")
            return 1
        if len(SAVED_BY.findall(saved)) != 1:
            print("FAILED: the saved project does not have its Natron version (%s) once" % SAVED_BY.pattern.decode())
            return 1
        # an older project, saved by Natron 2.5 (its header and its nodes) with version 1 of the PyPlug
        saved = natronrunner.saved_by_natron25(saved.decode("utf-8")).encode("utf-8")
        saved = saved.replace(PYPLUG_VERSION % 2, PYPLUG_VERSION % 1)
        with open(project, "wb") as f:
            f.write(saved)
        ok = True
        for name, code, expected in CASES:
            print("Case %s:" % name)
            # each case starts from the older project, with no backup, so that a write is blamed on its case
            with open(project, "wb") as f:
                f.write(saved)
            for e in os.listdir(out_dir):
                if e.startswith("p.ntp.~"):
                    os.remove(os.path.join(out_dir, e))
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
            if PYPLUG_UPDATED not in out:
                print("FAILED (%s): the load did not update the PyPlug" % name)
                ok = False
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
