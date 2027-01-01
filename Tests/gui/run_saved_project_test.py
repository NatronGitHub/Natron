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

"""GUI test: a saved project stays saved: no auto-save marks it as modified later.

Usage: run_saved_project_test.py /path/to/Natron [--debugger]

Runs saved_project_script.py with --no-dialogs and an auto-save delay of 1 s. (Natron --test, which runs the
test_*.py scripts, and NatronRenderer have no auto-saves.) The script checks that, once the delay is over, the project
is not modified and has no auto-save after its first save, a Save As in another folder, a save from another thread and
a save whose beforeProjectSave callback changes the project; and that a change is still auto-saved, also after a failed
save or a copy. The project has a file in [Project], which a Save As in another folder rewrites, and an expression that
reads that folder, which must follow it. Before, the first save and a Save As in another folder, which set [Project],
scheduled an auto-save: 5 s later by default, the project was modified again with nothing changed.

Exit status: 0 on success, 77 if skipped (no display, or in CI without NATRON_GUI_TESTS=1), 1 on failure.
--debugger runs Natron under natron-lldb.sh, or set NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner
from run_gui_smoke_test import has_display

TIMEOUT = 300  # seconds
SCRIPT = os.path.join(natronrunner.HERE, "saved_project_script.py")


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    if os.environ.get("CI") and os.environ.get("NATRON_GUI_TESTS") != "1":
        print("SKIP: GUI tests in CI need NATRON_GUI_TESTS=1")
        return natronrunner.SKIP
    if not has_display():
        print("SKIP: no display")
        return natronrunner.SKIP
    natron = natronrunner.wrapper(argv[2:]) + [argv[1]]
    out_dir = os.path.realpath(tempfile.mkdtemp(prefix="natron-saved-project-"))
    try:
        projects = os.path.join(out_dir, "projects")
        os.mkdir(projects)
        # no OFX plug-ins: the test needs none, and the run is shorter
        env = natronrunner.natron_env(out_dir, OFX_PLUGIN_PATH=None, NATRON_TEST_OUTDIR=projects)
        ok = natronrunner.run_ok(natron + ["--no-dialogs", "--no-settings",
                                           "--setting", "useStdOFXPluginsLocation=False",
                                           "--setting", "autoSaveDelay=1", SCRIPT], env, TIMEOUT) is not None
        print("PASS" if ok else "FAIL")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
