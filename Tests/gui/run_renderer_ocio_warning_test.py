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

"""Headless test of the warning that NatronRenderer prints when the preferences select an OpenColorIO
configuration that is not installed (#3165).

Usage: run_renderer_ocio_warning_test.py /path/to/NatronRenderer [--debugger]

The preferences of Natron 2.5 select "blender", its default, which Natron 2.6 no longer bundles. NatronRenderer prints
the warning at every start, so it is one line in a render log: the line names the configuration, the configuration used
instead, the download address of blender, the OCIO environment variable and the "Custom config" choice of the
preferences. The Natron user interface keeps the full message (Settings.MissingSavedOcioConfigIsKeptAndReported in Tests
checks its content). Before the fix, NatronRenderer printed the full message, on seven lines.

1. Preferences with ocioConfig=blender, OCIO unset: one warning line, with all of the above, and no other line of the
   message.
2. The same with OCIO set (to a built-in configuration of OpenColorIO): no warning, since OCIO is used instead of
   the preferences.

The preferences are a file of XDG_CONFIG_HOME, set to a private directory: on macOS and Windows, where the native
preferences can't be redirected, the test is skipped.

Exit status: 0 on success, 77 if skipped, 1 on failure. --debugger runs NatronRenderer under natron-lldb.sh, or set
NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner

TIMEOUT = 300  # seconds per run
PREFIX = "WARNING: OpenColorIO:"  # Dialogs::warningDialog() in a background process
BLENDER_URL = "https://github.com/NatronGitHub/OpenColorIO-Configs/releases/download/"  # NATRON_OCIO_BLENDER_CONFIG_URL

SCRIPT = """
import sys
from NatronEngine import natron
sys.stdout.write("ocio warning script ran\\n"); sys.stdout.flush()
natron.quit(0)
"""


def run(cmd, env, step):
    """Runs NatronRenderer for a step.

    Returns:
      Its output, or None (after printing why) if it failed or did not run the script.
    """
    print("=== %s" % step)
    out = natronrunner.run_ok(cmd, env, TIMEOUT)
    if out is not None and "ocio warning script ran" not in out:
        print("FAILED (%s): the script did not run" % step)
        return None
    return out


def main(argv):
    """Runs the two steps of the module docstring; returns the exit status."""
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    if not sys.platform.startswith(("linux", "freebsd", "openbsd", "netbsd")):
        print("SKIP: the native preferences can't be redirected on this system")
        return natronrunner.SKIP
    cmd_wrapper = natronrunner.wrapper(argv[2:])
    out_dir = tempfile.mkdtemp(prefix="natron-ocio-warning-test-")
    try:
        config_dir = os.path.join(out_dir, "config")
        os.makedirs(os.path.join(config_dir, "INRIA"))  # NATRON_ORGANIZATION_NAME
        with open(os.path.join(config_dir, "INRIA", "Natron.conf"), "w") as f:  # NATRON_APPLICATION_NAME
            f.write("[General]\nocioConfig=blender\n")  # saved by Natron 2.5
        script = os.path.join(out_dir, "ocio_warning.py")
        with open(script, "w") as f:
            f.write(SCRIPT)
        cmd = cmd_wrapper + [argv[1], "-t", script]
        ok = True

        env = natronrunner.natron_env(out_dir, XDG_CONFIG_HOME=config_dir, OCIO=None)
        out = run(cmd, env, "1. blender in the preferences, OCIO unset")
        if out is None:
            return 1
        lines = [line for line in out.splitlines() if line.startswith(PREFIX)]
        if len(lines) != 1:
            print("FAILED (1): %d warning lines, expected one" % len(lines))
            ok = False
        else:
            line = lines[0]
            for part in ('"blender"', BLENDER_URL, "OCIO environment variable", '"Custom config"'):
                if part not in line:
                    print("FAILED (1): the warning line does not say %r" % part)
                    ok = False
            # the bundled default configuration, if the build finds one, or none
            if "is used instead" not in line and "no configuration is used" not in line:
                print("FAILED (1): the warning line does not say which configuration is used")
                ok = False
            # the lines of the full message that follow its first one
            for part in ("uses this configuration instead", "The preferences keep \"blender\" until another"):
                if part in out:
                    print("FAILED (1): the full message is printed (%r)" % part)
                    ok = False

        env = natronrunner.natron_env(out_dir, XDG_CONFIG_HOME=config_dir, OCIO="ocio://default")
        out = run(cmd, env, "2. blender in the preferences, OCIO set")
        if out is None:
            return 1
        if PREFIX in out:
            print("FAILED (2): a warning was printed although OCIO is set")
            ok = False

        if ok:
            print("renderer OCIO warning test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
