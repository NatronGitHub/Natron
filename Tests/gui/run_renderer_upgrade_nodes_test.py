#!/usr/bin/env python3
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

"""Headless test of NatronRenderer --upgrade-nodes.

Usage: run_renderer_upgrade_nodes_test.py /path/to/NatronRenderer /path/to/test/OfxPlugins [--debugger]

A first NatronRenderer run saves a project with four nodes of the test
plug-in net.natron.test.Majors (Tests/OfxTestPlugin), which has majors 1
and 2: "src" (major 2), "old" (major 1, with shared = 5 and onlyInMajor1 = 3,
a parameter that major 2 lacks, and src as its input), "inner" (major 1,
inside the Group "group") and "latest" (major 2, downstream of old).
NatronRenderer --upgrade-nodes upgraded.ntp project.ntp must then exit with
status 0, print one report for each node of major 1 ("old" and
"group.inner" upgraded from version 1 to version 2, with onlyInMajor1 among
the parameters not carried over, and changedDefault, left at its default,
among the defaults that changed), print nothing for the nodes of major 2,
and save upgraded.ntp, leaving project.ntp unchanged. A last run loads
upgraded.ntp: every node is at major 2, "old" keeps shared = 5, the old
default of changedDefault (1) and its input,
and the others keep their names and places. --upgrade-nodes without a file
name, with -t, with -w or with a frame range is refused (exit status 1,
nothing saved).

Exit status: 0 on success, 1 on failure (also when the test plug-in is not
in /path/to/test/OfxPlugins), 2 on a usage error.
--debugger runs NatronRenderer under natron-lldb.sh, or set
NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner

PLUGIN_ID = "net.natron.test.Majors"
TIMEOUT = 120  # seconds, for each run of NatronRenderer

# Saves the project to NATRON_UPGRADE_PROJECT
MAKE_SCRIPT = """
import os
import sys
from NatronEngine import natron
app = natron.getInstance(0)
src = app.createNode("%(id)s", 2)
src.setScriptName("src")
old = app.createNode("%(id)s", 1)
old.setScriptName("old")
old.getParam("shared").setValue(5.)
old.getParam("onlyInMajor1").setValue(3.)
old.connectInput(0, src)
group = app.createNode("fr.inria.built-in.Group")
group.setScriptName("group")
inner = app.createNode("%(id)s", 1, group)
inner.setScriptName("inner")
latest = app.createNode("%(id)s", 2)
latest.setScriptName("latest")
latest.connectInput(0, old)
assert app.saveProjectAs(os.environ["NATRON_UPGRADE_PROJECT"])
print("project saved")
sys.exit(0)  # NatronRenderer would look for a Write node to render
""" % {"id": PLUGIN_ID}

# Loads NATRON_UPGRADE_PROJECT and checks its nodes
CHECK_SCRIPT = """
import os
import sys
from NatronEngine import natron
app = natron.getInstance(0)
loaded = app.loadProject(os.environ["NATRON_UPGRADE_PROJECT"])
assert loaded is not None
old = loaded.getNode("old")
inner = loaded.getNode("group.inner")
latest = loaded.getNode("latest")
assert old and inner and latest
versions = [n.getPluginMajorVersion() for n in (loaded.getNode("src"), old, inner, latest)]
assert versions == [2, 2, 2, 2], versions
assert old.getParam("shared").getValue() == 5.
assert old.getParam("changedDefault").getValue() == 1.
assert old.getParam("onlyInMajor1") is None
assert old.getInput(0) == loaded.getNode("src")
assert latest.getInput(0) == old
print("upgraded project checked")
sys.exit(0)
"""

EXPECTED_LINES = [
    "old (Majors, %s): upgraded from version 1 to version 2." % PLUGIN_ID,
    "group.inner (Majors, %s): upgraded from version 1 to version 2." % PLUGIN_ID,
    "Parameters not carried over: ",
    "onlyInMajor1 (not in version 2)",
    "Defaults changed, old values kept: changedDefault (1 in version 1, 2 in version 2)",
    "The upgraded project is saved as ",
]


def run_script(renderer, cmd_wrapper, env, out_dir, name, script, marker):
    """Writes script to out_dir/name and runs it with NatronRenderer.

    Returns:
      True if it exited with status 0 and printed marker.
    """
    path = os.path.join(out_dir, name)
    with open(path, "w") as f:
        f.write(script)
    out = natronrunner.run_ok(cmd_wrapper + [renderer, "--no-settings", path], env, TIMEOUT)
    if out is None:
        return False
    if marker not in out:
        print("FAILED: %s did not print %r" % (name, marker))
        return False
    return True


def check_refused(renderer, cmd_wrapper, env, name, args, upgraded):
    """Runs NatronRenderer with args, which it must refuse.

    Returns:
      True if it exited with status 1 and did not save upgraded.
    """
    print("=== %s" % name)
    status, out = natronrunner.run(cmd_wrapper + [renderer, "--no-settings"] + args, env, TIMEOUT)
    sys.stdout.write(out)
    ok = True
    if status != 1:
        print("FAILED (%s): the exit status should be 1, not %s" % (name, status))
        ok = False
    if os.path.exists(upgraded):
        print("FAILED (%s): %s was saved" % (name, upgraded))
        ok = False
    return ok


def main(argv):
    if len(argv) < 3:
        sys.stderr.write(__doc__)
        return 2
    renderer = argv[1]
    plugin_dir = argv[2]
    if not os.path.isdir(os.path.join(plugin_dir, "NatronTestPlugin.ofx.bundle")):
        # it is built with the Tests: missing, it is a broken build, not a reason to skip
        print("FAILED: the test plug-in is not in %s" % plugin_dir)
        return 1
    cmd_wrapper = natronrunner.wrapper(argv[3:])
    out_dir = tempfile.mkdtemp(prefix="natron-upgrade-nodes-test-")
    try:
        project = os.path.join(out_dir, "project.ntp")
        upgraded = os.path.join(out_dir, "upgraded.ntp")
        env = natronrunner.natron_env(out_dir, OFX_PLUGIN_PATH=plugin_dir, NATRON_UPGRADE_PROJECT=project)
        print("=== saving the project")
        if not run_script(renderer, cmd_wrapper, env, out_dir, "make.py", MAKE_SCRIPT, "project saved"):
            return 1
        with open(project, "rb") as f:
            original = f.read()

        ok = True
        ok = check_refused(renderer, cmd_wrapper, env, "--upgrade-nodes without a file name",
                           [project, "--upgrade-nodes"], upgraded) and ok
        ok = check_refused(renderer, cmd_wrapper, env, "--upgrade-nodes with -t",
                           ["-t", "--upgrade-nodes", upgraded, project], upgraded) and ok
        ok = check_refused(renderer, cmd_wrapper, env, "--upgrade-nodes with -w",
                           ["--upgrade-nodes", upgraded, "-w", "latest", project], upgraded) and ok
        ok = check_refused(renderer, cmd_wrapper, env, "--upgrade-nodes with a frame range",
                           ["--upgrade-nodes", upgraded, project, "1-10"], upgraded) and ok

        print("=== --upgrade-nodes")
        out = natronrunner.run_ok(cmd_wrapper + [renderer, "--no-settings", "--upgrade-nodes", upgraded, project],
                                  env, TIMEOUT)
        if out is None:
            return 1
        for line in EXPECTED_LINES:
            if line not in out:
                print("FAILED: the output does not contain %r" % line)
                ok = False
        if "latest (Majors, %s): version 2 is the latest version." % PLUGIN_ID in out:
            # only the nodes with a later major are listed
            print("FAILED: the node already at the latest version is listed")
            ok = False
        with open(project, "rb") as f:
            if f.read() != original:
                print("FAILED: the original project was changed")
                ok = False
        if not os.path.isfile(upgraded):
            print("FAILED: %s was not saved" % upgraded)
            return 1

        print("=== loading the upgraded project")
        env["NATRON_UPGRADE_PROJECT"] = upgraded
        if not run_script(renderer, cmd_wrapper, env, out_dir, "check.py", CHECK_SCRIPT, "upgraded project checked"):
            ok = False
        if ok:
            print("renderer upgrade nodes test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
