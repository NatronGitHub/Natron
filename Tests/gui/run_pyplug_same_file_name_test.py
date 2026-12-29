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

"""Two PyPlugs with the same file name in two directories of the PyPlug search path.

Usage: run_pyplug_same_file_name_test.py /path/to/NatronRenderer [--debugger]

Python imports only one module of each name, so Natron loads the PyPlug of the first directory and skips the other
one. The skipped one used to be named in the debug output only, and a project saved by Natron 2.5 with the skipped
PyPlug was made by the other PyPlug's script, which has another plug-in ID, without a word:

1. With only the second directory in NATRON_PLUGIN_PATH, a project with a node of its PyPlug is saved, then made a
   project of Natron 2.5 (natronrunner.saved_by_natron25()).
2. With both directories, the first one first: the error log (printed by NatronRenderer) names both files, with
   native separators, only the first PyPlug is registered, and the project of 1. lists its node as not installed,
   which keeps the saved PyPlug ID and is not made by the first PyPlug's script.

Exit status: 0 on success, 1 on failure. --debugger runs NatronRenderer under natron-lldb.sh, or set
NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner

TIMEOUT = 300  # seconds per run
MODULE = "NatronTestSameFileName"
FIRST_ID = "net.natron.test.SameFileNameFirst"
SECOND_ID = "net.natron.test.SameFileNameSecond"

# a PyPlug that makes a Dot named after it: the nodes of a PyPlug node tell which script made them
PYPLUG = """from NatronEngine import *
def getPluginID():
    return '%(id)s'
def getLabel():
    return 'SameFileName'
def getVersion():
    return 1
def getGrouping():
    return 'Other/Test'
def createInstance(app, group):
    app.createNode('fr.inria.built-in.Input', -1, group)
    dot = app.createNode('fr.inria.built-in.Dot', -1, group)
    dot.setScriptName('%(dot)s')
    app.createNode('fr.inria.built-in.Output', -1, group)
"""

SAVE = """
import sys
import NatronEngine
from NatronEngine import natron
app = natron.getInstance(0)
node = app.createNode(%(id)r)
assert node is not None, "createNode(%(id)s) failed"
node.setScriptName("SameFileName1")
assert app.saveProjectAs(%(path)r, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText), "the save failed"
sys.stdout.write("same file name script ran\\n"); sys.stdout.flush()
natron.quit(0)
"""

LOAD = """
import sys
from NatronEngine import natron
ids = natron.getPluginIDs()
sys.stdout.write("registered first: %%s, second: %%s\\n" %% (%(first)r in ids, %(second)r in ids))
app = natron.getInstance(0).loadProject(%(path)r)
assert app is not None, "loadProject failed"
node = app.getNode("SameFileName1")
assert node is not None, "no node SameFileName1"
sys.stdout.write("loaded node: %%s, made: %%s\\n" %% (node.getPluginID(),
                 ",".join(sorted(n.getScriptName() for n in node.getChildren()))))
sys.stdout.write("same file name script ran\\n"); sys.stdout.flush()
natron.quit(0)
"""


def native(path):
    """Returns the path as Natron writes it in its messages.

    Natron writes paths with QDir::toNativeSeparators(): with backslashes on Windows, where Python (MSYS2's included)
    may give forward slashes.
    """
    return path.replace("/", "\\") if os.name == "nt" else path


def run(cmd, env, step):
    """Runs NatronRenderer for a step; returns its output, or None (after printing why) if it failed."""
    print("=== %s" % step)
    out = natronrunner.run_ok(cmd, env, TIMEOUT)
    if out is not None and "same file name script ran" not in out:
        print("FAILED (%s): the script did not run to its end" % step)
        return None
    return out


def write(path, text):
    """Writes text to the file path."""
    with open(path, "w") as f:
        f.write(text)


def main(argv):
    """Runs the two steps of the module docstring; returns the exit status."""
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    cmd_wrapper = natronrunner.wrapper(argv[2:])
    out_dir = tempfile.mkdtemp(prefix="natron-pyplug-same-file-name-test-")
    try:
        first = os.path.join(out_dir, "first")
        second = os.path.join(out_dir, "second")
        for d, pyplug_id, dot in ((first, FIRST_ID, "madeByFirst"), (second, SECOND_ID, "madeBySecond")):
            os.makedirs(d)
            write(os.path.join(d, MODULE + ".py"), PYPLUG % {"id": pyplug_id, "dot": dot})
        project = os.path.join(out_dir, "project.ntp")
        project25 = os.path.join(out_dir, "project25.ntp")
        save_script = os.path.join(out_dir, "save.py")
        write(save_script, SAVE % {"id": SECOND_ID, "path": project})
        load_script = os.path.join(out_dir, "load.py")
        write(load_script, LOAD % {"first": FIRST_ID, "second": SECOND_ID, "path": project25})
        ok = True

        env = natronrunner.natron_env(out_dir, NATRON_PLUGIN_PATH=second, PYTHONDONTWRITEBYTECODE="1")
        if run(cmd_wrapper + [argv[1], "--no-settings", "-t", save_script], env, "1. save with the second PyPlug") is None:
            return 1
        with open(project) as f:
            write(project25, natronrunner.saved_by_natron25(f.read()))

        env = natronrunner.natron_env(out_dir, NATRON_PLUGIN_PATH=os.pathsep.join([first, second]),
                                      PYTHONDONTWRITEBYTECODE="1")
        out = run(cmd_wrapper + [argv[1], "--no-settings", "-t", load_script], env, "2. load with both directories")
        if out is None:
            return 1
        warnings = [line for line in out.splitlines() if "is not loaded" in line and MODULE in line]
        if len(warnings) != 1:
            print("FAILED (2): %d lines name the hidden PyPlug, expected one" % len(warnings))
            ok = False
        else:
            for d in (first, second):
                if native(os.path.join(d, MODULE + ".py")) not in warnings[0]:
                    print("FAILED (2): the warning does not name %s" % native(os.path.join(d, MODULE + ".py")))
                    ok = False
        if "registered first: True, second: False" not in out:
            print("FAILED (2): only the first PyPlug should be registered")
            ok = False
        listed = "(%s): uses version 1, saved in the project; the PyPlug is not installed" % SECOND_ID
        if listed not in out:
            print("FAILED (2): the load doesn't list the node as not installed (%r)" % listed)
            ok = False
        if "madeByFirst" in out.split("loaded node:", 1)[-1].split("\n", 1)[0]:
            print("FAILED (2): the node was made by the first PyPlug's script")
            ok = False
        if ("loaded node: %s," % SECOND_ID) not in out:
            print("FAILED (2): the node doesn't keep the saved PyPlug ID")
            ok = False

        if ok:
            print("PyPlug same file name test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
