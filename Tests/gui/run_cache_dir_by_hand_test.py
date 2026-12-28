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

"""GUI test: a GUI test run by hand, without --cache-dir, never uses the user's disk caches.

Usage: run_cache_dir_by_hand_test.py /path/to/Natron [--debugger]

Runs "Natron --test cache_dir_by_hand_script.py" as a test is run by hand: without --cache-dir and without
NATRON_DISK_CACHE_PATH (ctest gives the GUI tests a --cache-dir folder of the build tree). The script checks that
Natron's disk caches are in a folder of the run, in its temporary settings directory: the instance file of this
Natron process is in its Instances folder. Then this driver checks that the settings directory, and the caches
with it, were removed when Natron exited, and on Linux, where the default cache folder is
$XDG_CACHE_HOME/INRIA/Natron (XDG_CACHE_HOME is set here to a private directory), that the run wrote nothing in that
folder and none of Natron's disk caches anywhere in XDG_CACHE_HOME (other libraries, such as Mesa, fontconfig and Qt,
keep their own caches there). Before, such a run used the user's default cache folder, and the renders that a test
starts in a separate process wrote its cache version to the user's preferences, which made an installed Natron of
another cache version clear its caches.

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
SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cache_dir_by_hand_script.py")
# what Natron writes in its disk cache folder (AppManager, OfxHost, GPURenderOpenCL): the folders of the instance
# files, of the OpenFX plug-in cache, of the image caches and of the OpenCL program binaries, and the file of the cache
# version of the folder
NATRON_DISK_CACHES = {"Instances", "OFXLoadCache", "NodeCache", "DiskCache", "ViewerCache", "OpenCL",
                      "NatronCacheVersion.txt"}
# Natron's default cache folder in XDG_CACHE_HOME (QStandardPaths::CacheLocation: the organization, then the
# application, AppManager::loadInternal())
NATRON_DEFAULT_CACHE = os.path.join("INRIA", "Natron")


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
    out_dir = tempfile.mkdtemp(prefix="natron-test-mode-cache-")
    try:
        report = os.path.join(out_dir, "report.txt")
        xdg_cache = os.path.join(out_dir, "xdg-cache")
        os.mkdir(xdg_cache)
        # no OFX plug-ins: the test needs none, and the run is shorter
        env = natronrunner.natron_env(out_dir, NATRON_DISK_CACHE_PATH=None, NATRON_TESTS_CACHE_DIR=None,
                                      OFX_PLUGIN_PATH=None, XDG_CACHE_HOME=xdg_cache,
                                      NATRON_TEST_CACHE_DIR_REPORT=report)
        status, out = natronrunner.run(natron + ["--test", SCRIPT], env, TIMEOUT)
        print(out)
        if status == natronrunner.SKIP:
            return natronrunner.SKIP
        ok = True
        if status != 0:
            print("FAILED: Natron --test exited with status %s" % status)
            ok = False
        settings_dir = None
        if os.path.isfile(report):
            with open(report) as f:
                settings_dir = f.read().strip()
        if not settings_dir:
            print("FAILED: the script did not give the settings directory of the run")
            ok = False
        elif os.path.exists(settings_dir):
            print("FAILED: the settings directory of the run, and its caches, are left at exit: %s" % settings_dir)
            ok = False
        if sys.platform.startswith("linux"):
            default = os.path.join(xdg_cache, NATRON_DEFAULT_CACHE)
            left = []
            for root, dirs, files in os.walk(xdg_cache):
                def is_natron(name):
                    return name in NATRON_DISK_CACHES or os.path.join(root, name).startswith(default + os.sep)
                found = [name for name in dirs if is_natron(name)]
                # List a matching folder once, not every file in it.
                dirs[:] = [name for name in dirs if name not in found]
                left += [os.path.join(root, name) for name in found + [f for f in files if is_natron(f)]]
            if left:
                print("FAILED: the run wrote Natron's caches to the user's cache folder (XDG_CACHE_HOME): %s"
                      % ", ".join(sorted(left)))
                ok = False
        print("PASS" if ok else "FAIL")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
