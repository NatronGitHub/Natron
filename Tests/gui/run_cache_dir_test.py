#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2023 The Natron developers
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

"""Headless test: --cache-dir keeps the cache version of the folder in the folder, not in the preferences (#2276).

Usage: run_cache_dir_test.py /path/to/NatronRenderer [--debugger]

Each step runs "NatronRenderer --no-settings --cache-dir FOLDER -t script.py" (the script quits), with
NATRON_DISK_CACHE_PATH set to another folder, which the option overrides:
1. FOLDER is new: the run writes the cache version to FOLDER/NatronCacheVersion.txt, and the restore file of
   the DiskCache cache at exit.
2. A marker file is added to FOLDER/DiskCache (a restore only removes the unreferenced files of the 256
   sub-folders; clearing the cache removes the whole folder). Same version: the caches are restored, the
   marker stays.
3. Without the version file (a folder of an earlier Natron, which kept the version in the preferences): the
   caches are restored (each restore file has its version), the marker stays, and the file is written.
4. The version file says another version: the caches are cleared (the marker is gone), and the file is
   rewritten with the version of this Natron.
5. A --cache-dir folder that can't be created (below a file): NatronRenderer prints an error and exits with
   a non-zero status, instead of using another folder (perhaps the user's caches).
In steps 1 to 4, nothing is written to the folder of NATRON_DISK_CACHE_PATH, and on Linux, where the
preferences are a file of XDG_CONFIG_HOME (set to a private directory), the cache version
(NatronCacheVersionSettingsKey) is not written to them. On macOS and Windows, the native preferences can't
be redirected: DiskCacheLocation.CacheVersionFileOfTheFolder (Tests) checks the version file of the folder.
Before #2276, a test run recorded its cache version in the user's preferences, and the next start of an
installed Natron of another cache version cleared its disk caches.

Exit status: 0 on success, 1 on failure.
--debugger runs NatronRenderer under natron-lldb.sh, or set NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner

TIMEOUT = 300  # seconds per run
VERSION_FILE = "NatronCacheVersion.txt"  # kNatronCacheVersionFileName (Global/GlobalDefines.h)
CACHE_VERSION_KEY = "NatronCacheVersionSettingsKey"  # kNatronCacheVersionSettingsKey (Global/GlobalDefines.h)

SCRIPT = """
import sys
from NatronEngine import natron
sys.stdout.write("cache dir script ran\\n"); sys.stdout.flush()
natron.quit(0)
"""


def read(path):
    """The content of the file at path, stripped, or None if there is no such file."""
    if not os.path.isfile(path):
        return None
    with open(path) as f:
        return f.read().strip()


class Steps:
    """The runs of NatronRenderer and the checks common to all of them."""

    def __init__(self, renderer, cmd_wrapper, out_dir):
        self.out_dir = out_dir
        self.folder = os.path.join(out_dir, "cache")
        self.env_folder = os.path.join(out_dir, "env-cache")
        self.config_dir = os.path.join(out_dir, "config")
        os.makedirs(self.config_dir)
        self.script = os.path.join(out_dir, "cache_dir.py")
        with open(self.script, "w") as f:
            f.write(SCRIPT)
        self.cmd = cmd_wrapper + [renderer, "--no-settings", "--cache-dir", self.folder, "-t", self.script]
        self.env = natronrunner.natron_env(out_dir, NATRON_DISK_CACHE_PATH=self.env_folder,
                                           XDG_CONFIG_HOME=self.config_dir)
        self.ok = True

    def fail(self, step, message):
        print("FAILED (%s): %s" % (step, message))
        self.ok = False

    def run_impossible_folder(self, step):
        """Runs NatronRenderer with a --cache-dir folder below a file: it must fail, without using another folder."""
        print("=== %s" % step)
        not_a_folder = os.path.join(self.out_dir, "file")
        with open(not_a_folder, "w") as f:
            f.write("not a folder\n")
        cmd = list(self.cmd)
        cmd[cmd.index("--cache-dir") + 1] = os.path.join(not_a_folder, "cache")
        status, out = natronrunner.run(cmd, self.env, TIMEOUT)
        sys.stdout.write(out)
        if status is None:
            self.fail(step, "timeout")
            return
        print("NatronRenderer exited with status %d" % status)
        if status == 0 or "cache dir script ran" in out:
            self.fail(step, "NatronRenderer ran, with another cache folder")
        if "--cache-dir: cannot create the folder" not in out:
            self.fail(step, "no error message")
        if os.path.exists(self.env_folder):
            self.fail(step, "the folder of NATRON_DISK_CACHE_PATH was used")

    def run(self, step):
        """Runs NatronRenderer; returns True if it ran and the common checks passed."""
        print("=== %s" % step)
        status, out = natronrunner.run(self.cmd, self.env, TIMEOUT)
        sys.stdout.write(out)
        if status is None:
            self.fail(step, "timeout")
            return False
        print("NatronRenderer exited with status %d" % status)
        if status != 0 or "cache dir script ran" not in out:
            self.fail(step, "the script did not run")
            return False
        if os.path.exists(os.path.join(self.env_folder, VERSION_FILE)):
            self.fail(step, "the folder of NATRON_DISK_CACHE_PATH was used, not the one of --cache-dir")
        if sys.platform.startswith("linux"):
            for d, _, names in os.walk(self.config_dir):
                for name in names:
                    with open(os.path.join(d, name), "rb") as f:
                        if CACHE_VERSION_KEY.encode() in f.read():
                            self.fail(step, "%s was written to %s" % (CACHE_VERSION_KEY, os.path.join(d, name)))
        return True


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    out_dir = tempfile.mkdtemp(prefix="natron-cache-dir-test-")
    try:
        steps = Steps(argv[1], natronrunner.wrapper(argv[2:]), out_dir)
        version_path = os.path.join(steps.folder, VERSION_FILE)
        marker = os.path.join(steps.folder, "DiskCache", "marker.txt")

        if not steps.run("new folder"):
            return 1
        version = read(version_path)
        if version is None or not version.isdigit():
            steps.fail("new folder", "no cache version in %s: %r" % (version_path, version))
            return 1
        if not os.path.isfile(os.path.join(steps.folder, "DiskCache", "restoreFile.ntc")):
            steps.fail("new folder", "no restore file in %s" % os.path.join(steps.folder, "DiskCache"))

        with open(marker, "w") as f:
            f.write("restored, not cleared\n")
        if steps.run("same version"):
            if not os.path.isfile(marker):
                steps.fail("same version", "the caches were cleared, not restored")
            if read(version_path) != version:
                steps.fail("same version", "the version file says %r, not %r" % (read(version_path), version))

        os.remove(version_path)
        if steps.run("no version file"):
            if not os.path.isfile(marker):
                steps.fail("no version file", "the caches were cleared, not restored")
            if read(version_path) != version:
                steps.fail("no version file", "the version file says %r, not %r" % (read(version_path), version))

        with open(version_path, "w") as f:
            f.write("%d\n" % (int(version) + 100))
        if steps.run("other version"):
            if os.path.exists(marker):
                steps.fail("other version", "the caches were not cleared")
            if read(version_path) != version:
                steps.fail("other version", "the version file says %r, not %r" % (read(version_path), version))

        steps.run_impossible_folder("folder that can't be created")

        if not sys.platform.startswith("linux"):
            print("(the preferences are not checked on this platform: "
                  "see DiskCacheLocation.CacheVersionFileOfTheFolder)")
        if steps.ok:
            print("cache dir test passed")
        return 0 if steps.ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
