#!/usr/bin/env python3
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2026 The Natron developers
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

"""Headless test of App.saveProjectAsPython() and of loading its file.

Usage: run_project_python_test.py /path/to/NatronRenderer [--debugger]

1. "NatronRenderer -t build.py" builds a project with built-in nodes only
   (no OpenFX plug-in is needed): project settings (frame range and rate, an
   added format, a project path, an afterProjectLoad callback), a Dot, a
   Backdrop, a Group with an Input, an Output and a Dot, user parameters with
   keyframes (one linear, one with its own tangents) and an expression, a
   parametric curve, a large whole-number value, connections, and a Read of a
   small image if the openfx-io plug-ins are found (OFX_PLUGIN_PATH). (NatronRenderer keeps the
   node positions, sizes and colours that the script sets.)
   It saves it with app.saveProjectAsPython() to first.py, and writes the
   state of the project (every node, parameter and project parameter) to
   built.json. Then, after a save as text.ntp, app.saveProjectAs(savedas.py)
   without a format must write the same file (the extension gives the
   format), and give the project the Python format.
2. "NatronRenderer -t load.py" loads first.py with app.loadProject(), checks
   that the afterProjectLoad callback ran and that
   app.projectLoadedWithErrors() is False, writes the state to loaded.json and
   saves the project again to second.py, which must be first.py
   (idempotence). NatronRenderer has no Viewers, but keeps those of a Python
   project (#2241): a project with Viewers at the top level and in a Group,
   as the GUI saves it, is saved as viewers.ntp, whose Viewers must have their
   inputs and positions, and as viewers2.py, which must be the script that
   viewers.ntp is saved as; after a rename of one input and the deletion of
   the other, the Viewers saved have the new name and no input; a project
   that creates its Viewer without a name, and connects and places it only
   when it exists, keeps it, without its input and position. With the
   openfx-misc plug-ins, a project
   with Roto shapes in a sub-layer is loaded and saved three times: the
   second and third files must be the same, and the shape keeps its
   parameters. The
   loaded project has the Python format: app.saveProject()
   writes first.py again, and app.saveProjectAs(savedasntp.ntp) without a
   format writes an .ntp file (the binary-by-default preference). It also checks that app.loadProject() refuses a PyPlug and
   a plain script.
3. "NatronRenderer -t -l onload.py first.py" loads first.py from the command
   line, as a project, checks that the afterProjectLoad callback ran (an
   init.py in the PyPlug directory defines it, since onload.py runs after the
   callback), and writes the state to cli.json.

The three states must be the same.

Exit status: 0 on success, 1 on failure, 2 on a usage error.
--debugger runs NatronRenderer under natron-lldb.sh, or set
NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import json
import os
import shutil
import sys
import tempfile
import xml.etree.ElementTree as ET

import natronprojectpython
import natronrunner


def _compare(label, expected, got):
    """Prints the differences between two states (dicts).

    Returns:
      True if they are the same.
    """
    if expected == got:
        return True
    print("FAILED: %s: the state differs from the built project" % label)
    _print_differences("", expected, got)
    return False


def _print_differences(path, expected, got):
    """Prints the differences between two JSON values, recursively.

    Args:
      path: the location of the values in the state, e.g. "/nodes/Dot1".
      expected: the value of the built project.
      got: the value of the loaded project.
    """
    if isinstance(expected, dict) and isinstance(got, dict):
        for key in sorted(set(expected) | set(got)):
            if key not in got:
                print("  %s/%s: missing" % (path, key))
            elif key not in expected:
                print("  %s/%s: unexpected" % (path, key))
            else:
                _print_differences("%s/%s" % (path, key), expected[key],
                                   got[key])
    elif expected != got:
        print("  %s: %r, expected %r" % (path, got, expected))


def _viewers(path):
    """Reads the Viewers of a text .ntp file.

    Args:
      path: the file.

    Returns:
      (inputs, positions): by script-name, the inputs of each Viewer of the
      node collections ({input label: node name}), and by fully qualified
      name, the position (x, y) of each node of the GUI data.
    """
    root = ET.parse(path).getroot()
    inputs = {}
    positions = {}
    for element in root.iter():
        if element.findtext("Plugin_id") == natronrunner.VIEWER_PLUGIN_ID.decode():
            items = element.find("Inputs_map").findall("item")
            inputs[element.findtext("Plugin_script_name")] = {
                item.findtext("first"): item.findtext("second") for item in items}
        elif element.find("X_position") is not None:
            positions[element.findtext("Name")] = (
                float(element.findtext("X_position")),
                float(element.findtext("Y_position")))
    return inputs, positions


def _check_viewers(files):
    """Checks the Viewers that NatronRenderer kept from Python projects (#2241).

    Args:
      files: the paths, see natronprojectpython.write_test_files().

    Returns:
      True if they have their inputs and positions.
    """
    ok = True
    inputs, positions = _viewers(files["viewersntp"])
    expected = {"Viewer1": {"1": "Dot1"}, "InnerViewer": {"2": "Dot2"}}
    if inputs != expected:
        print("FAILED: viewers.ntp: the Viewers are %r, expected %r"
              % (inputs, expected))
        ok = False
    for name, position in (("Viewer1", (10., 20.)),
                           ("Group1.InnerViewer", (30., 40.))):
        if positions.get(name) != position:
            print("FAILED: viewers.ntp: %s is at %r, expected %r"
                  % (name, positions.get(name), position))
            ok = False
    # the .ntp and the Python routes write the same script, which sets them
    with open(files["viewerspy"], "rb") as f:
        python = f.read()
    with open(files["viewersntppy"], "rb") as f:
        if f.read() != python:
            print("FAILED: viewers.ntp and viewers.py were not saved as the "
                  "same Python project")
            ok = False
    for line in (b'group.setViewerWithoutGui("Viewer1", {0: "Dot1"}, 10, 20)',
                 b'groupgroup.setViewerWithoutGui("InnerViewer", {1: "Dot2"}, '
                 b'30, 40)'):
        if line not in python:
            print("FAILED: viewers2.py does not have %s" % line.decode())
            ok = False
    if not ok:
        print("viewers2.py:\n" + python.decode())
    # renamed and deleted inputs
    inputs, _ = _viewers(files["viewersedited"])
    expected = {"Viewer1": {"1": "Renamed"}, "InnerViewer": {}}
    if inputs != expected:
        print("FAILED: viewersedited.ntp: the Viewers are %r, expected %r"
              % (inputs, expected))
        ok = False
    # a Viewer created without a name, set only when it exists: kept, but
    # not its input or its position
    inputs, positions = _viewers(files["withviewerntp"])
    if inputs != {"Viewer1": {}} or "Viewer1" in positions:
        print("FAILED: withviewer.ntp: the Viewers are %r, at %r"
              % (inputs, positions))
        ok = False
    return ok


def _check_results(files):
    """Compares the three states, and the files saved from them.

    Args:
      files: the paths, see natronprojectpython.write_test_files().

    Returns:
      True if everything matches.
    """
    states = {}
    for name in ("built", "loaded", "cli"):
        with open(files[name], encoding="utf-8") as f:
            states[name] = json.load(f)
    ok = _compare("app.loadProject()", states["built"], states["loaded"])
    ok = _compare("command line", states["built"], states["cli"]) and ok
    with open(files["first"], "rb") as f:
        first = f.read()
    with open(files["second"], "rb") as f:
        if f.read() != first:
            print("FAILED: the project loaded from first.py was not saved"
                  " as the same file")
            ok = False
    with open(files["savedas"], "rb") as f:
        if f.read() != first:
            print("FAILED: saveProjectAs(savedas.py) and"
                  " saveProjectAsPython() wrote different files")
            ok = False
    if not ok:
        print("first.py:\n" + first.decode())
    return ok


def main(argv):
    """Runs the test, see the module docstring.

    Returns:
      The exit status.
    """
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    renderer = natronrunner.wrapper(argv[2:]) + [argv[1], "--no-settings"]
    tmp_dir = os.path.realpath(
        tempfile.mkdtemp(prefix="natron-project-python-test-"))
    try:
        env = natronrunner.natron_env(
            tmp_dir, NATRON_DISK_CACHE_PATH=os.path.join(tmp_dir, "cache"))
        files = natronprojectpython.write_test_files(tmp_dir, env)
        run = natronprojectpython.run_renderer
        if not (run(renderer + ["-t", files["build"]], env)
                and run(renderer + ["-t", files["load"]], env)
                and run(renderer + ["-t", "-l", files["onload"],
                                    files["first"]], env)):
            return 1
        if not _check_results(files) or not _check_viewers(files):
            return 1
        print("project python test passed")
        return 0
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
