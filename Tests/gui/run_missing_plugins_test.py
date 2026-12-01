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

"""Headless test of the projects with missing plug-ins (#2134, #2174).

Usage: run_missing_plugins_test.py /path/to/NatronRenderer [--debugger]

The project is Tests/data/ProjectGuiData.ntp (saved by the GUI, with GUI
data), where Dot1, at the top level, and Group1.Dot3 have a plug-in that
doesn't exist. NatronRenderer:

- renders it: the load fails (exit status 1), and the error names both nodes,
  their plug-in, and the --missing-plugins option;
- loads it from a script, with app.loadProject(): without the missingPlugins
  argument, it fails; with eMissingPluginsActionDelete, the nodes are deleted
  and the project lost something; with eMissingPluginsActionPlaceholder, they
  are placeholder nodes, nothing is lost, and a copy saved as text is the
  copy saved from the original project, with the same two plug-in IDs
  replaced (parameters, connections, GUI data: all are kept);
- with --missing-plugins delete or placeholder, app.loadProject() without the
  argument does what the option says.

Exit status: 0 on success, 1 on failure, 2 on a usage error.
--debugger runs NatronRenderer under natron-lldb.sh, or set
NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import json
import os
import shutil
import sys
import tempfile

import natronrunner

TIMEOUT = 300  # seconds

MISSING_ID = b"fr.inria.built-in.NoSuchPlugin"
PLACEHOLDER_ID = "fr.inria.built-in.Placeholder"

# Run by NatronRenderer -t: loads NATRON_TEST_PROJECT once per step of
# NATRON_TEST_STEPS (comma-separated: "default", "delete", "placeholder"),
# and writes what it finds to NATRON_TEST_OUTPUT (JSON). "original" saves a
# text copy of the project to NATRON_TEST_COPY_ORIGINAL, "placeholder" to
# NATRON_TEST_COPY.
SCRIPT = r"""
import json
import os
import traceback

import NatronEngine
from NatronEngine import natron

ACTIONS = {
    "delete": NatronEngine.Natron.MissingPluginsActionEnum.eMissingPluginsActionDelete,
    "placeholder": NatronEngine.Natron.MissingPluginsActionEnum.eMissingPluginsActionPlaceholder,
}
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText


def plugin(node):
    return None if node is None else node.getPluginID()


status = 1
try:
    a = natron.getInstance(0)
    project = os.environ["NATRON_TEST_PROJECT"]
    results = {}
    for step in os.environ["NATRON_TEST_STEPS"].split(","):
        if step in ACTIONS:
            loaded = a.loadProject(project, ACTIONS[step])
        else:
            loaded = a.loadProject(project)
        if loaded is None:
            results[step] = None
            continue
        a = loaded
        group = a.getNode("Group1")
        results[step] = {
            "Dot1": plugin(a.getNode("Dot1")),
            "Dot2": plugin(a.getNode("Dot2")),
            "Group1.Dot3": plugin(group.getNode("Dot3") if group else None),
            "Dot2.input": (a.getNode("Dot2").getInput(0).getScriptName()
                           if a.getNode("Dot2").getInput(0) else None),
            "errors": a.projectLoadedWithErrors(),
        }
        copy = os.environ.get("NATRON_TEST_COPY_" + step.upper())
        if copy:
            results[step]["saved"] = a.saveProjectCopy(copy, TEXT)
    a.resetProject()
    with open(os.environ["NATRON_TEST_OUTPUT"], "w") as f:
        json.dump(results, f)
    status = 0
except BaseException:
    traceback.print_exc()
natron.quit(status)
"""

ORIGINAL = {"Dot1": "fr.inria.built-in.Dot", "Dot2": "fr.inria.built-in.Dot",
            "Group1.Dot3": "fr.inria.built-in.Dot", "Dot2.input": "Dot1",
            "errors": False}
DELETED = {"Dot1": None, "Dot2": "fr.inria.built-in.Dot",
           "Group1.Dot3": None, "Dot2.input": None, "errors": True}
PLACEHOLDERS = {"Dot1": PLACEHOLDER_ID, "Dot2": "fr.inria.built-in.Dot",
                "Group1.Dot3": PLACEHOLDER_ID, "Dot2.input": "Dot1",
                "errors": False}


def _with_missing_plugins(data):
    """data, where Dot1 and Group1.Dot3 have the plug-in MISSING_ID."""
    replace = natronrunner.replace_first
    dot, missing = natronrunner.DOT_PLUGIN_TAG, natronrunner.MISSING_PLUGIN_TAG
    data = replace(data, dot, missing,
                   after=b"<Plugin_script_name>Dot1</Plugin_script_name>")
    return replace(data, dot, missing,
                   after=b"<Plugin_script_name>Dot3</Plugin_script_name>")


class MissingPluginsTest:
    """The checks; the failures are collected in self.failures."""

    def __init__(self, natron, cmd_wrapper, tmp_dir):
        self.natron = natron
        self.cmd_wrapper = cmd_wrapper
        self.tmp_dir = tmp_dir
        self.failures = []
        self.project = os.path.join(tmp_dir, "project.ntp")
        self.script = os.path.join(tmp_dir, "missing_plugins.py")
        with open(self.script, "w") as f:
            f.write(SCRIPT)
        with open(natronrunner.GUI_TEST_PROJECT, "rb") as f:
            self.original = f.read()
        self.missing = _with_missing_plugins(self.original)

    def check(self, ok, message):
        if not ok:
            print("FAILED: " + message)
            self.failures.append(message)

    def env(self, **variables):
        return natronrunner.natron_env(
            self.tmp_dir,
            NATRON_DISK_CACHE_PATH=os.path.join(self.tmp_dir, "cache"),
            NATRON_TEST_PROJECT=self.project,
            NATRON_TEST_OUTPUT=os.path.join(self.tmp_dir, "out.json"),
            **variables)

    def write_project(self, data):
        with open(self.project, "wb") as f:
            f.write(data)

    def run_script(self, options, steps, **variables):
        """Runs the script with steps; returns its results, or None."""
        output = natronrunner.run_ok(
            self.cmd_wrapper + [self.natron, "--no-settings"] + options +
            ["-t", self.script],
            self.env(NATRON_TEST_STEPS=",".join(steps), **variables),
            TIMEOUT)
        if output is None:
            self.check(False, "%s %s: the script failed" % (options, steps))
            return None
        with open(os.path.join(self.tmp_dir, "out.json")) as f:
            return json.load(f)

    def test_render_fails(self):
        """NatronRenderer project.ntp fails, and names the nodes."""
        self.write_project(self.missing)
        status, output = natronrunner.run(
            self.cmd_wrapper + [self.natron, "--no-settings", self.project],
            self.env(), TIMEOUT)
        sys.stdout.write(output)
        self.check(status == 1, "render: exit status %r, expected 1" % status)
        for text in ("Dot1: the plug-in %s" % MISSING_ID.decode(),
                     "Group1.Dot3: the plug-in %s" % MISSING_ID.decode(),
                     "--missing-plugins"):
            self.check(text in output, "render: no %r in the output" % text)

    def test_load_project(self):
        """app.loadProject(), with and without missingPlugins."""
        original_copy = os.path.join(self.tmp_dir, "original-copy.ntp")
        placeholder_copy = os.path.join(self.tmp_dir, "placeholder-copy.ntp")
        # the same file name and folder, which the project saves
        self.write_project(self.original)
        results = self.run_script([], ["original"],
                                  NATRON_TEST_COPY_ORIGINAL=original_copy)
        if results is None:
            return
        self.check(results.get("original") == dict(ORIGINAL, saved=True),
                   "original: %r" % results.get("original"))
        self.write_project(self.missing)
        results = self.run_script([], ["default", "delete", "placeholder"],
                                  NATRON_TEST_COPY_PLACEHOLDER=placeholder_copy)
        if results is None:
            return
        self.check(results.get("default") is None,
                   "default: %r, expected a failed load"
                   % results.get("default"))
        self.check(results.get("delete") == DELETED,
                   "delete: %r" % results.get("delete"))
        self.check(results.get("placeholder") == dict(PLACEHOLDERS,
                                                      saved=True),
                   "placeholder: %r" % results.get("placeholder"))
        with open(original_copy, "rb") as f:
            expected = _with_missing_plugins(f.read())
        with open(placeholder_copy, "rb") as f:
            saved = f.read()
        self.check(saved == expected,
                   "the copy saved with placeholders differs from the "
                   "original copy with the plug-ins replaced")

    def test_option(self):
        """--missing-plugins is the default of app.loadProject()."""
        self.write_project(self.missing)
        for option, expected in (("delete", DELETED),
                                 ("placeholder", PLACEHOLDERS)):
            results = self.run_script(["--missing-plugins", option],
                                      ["default"])
            if results is not None:
                self.check(results.get("default") == expected,
                           "--missing-plugins %s: %r"
                           % (option, results.get("default")))


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    cmd_wrapper = natronrunner.wrapper(argv[2:])
    tmp_dir = tempfile.mkdtemp(prefix="natron-missing-plugins-test-")
    try:
        test = MissingPluginsTest(argv[1], cmd_wrapper, tmp_dir)
        test.test_render_fails()
        test.test_load_project()
        test.test_option()
        if test.failures:
            print("%d failure(s)" % len(test.failures))
            return 1
        print("missing plug-ins test passed")
        return 0
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
