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

"""Headless test of the reproducible project files (SOURCE_DATE_EPOCH).

Usage: run_reproducible_project_test.py /path/to/NatronRenderer [--debugger]

NatronRenderer -t runs the same script four times, each in its own process:
the script builds a project (a Group with a Dot inside it, a BackDrop and a
user parameter, all built-in nodes) and saves it as a text .ntp file, a
binary .ntp file and a Python project. Two runs have SOURCE_DATE_EPOCH set: their files must be
identical, byte for byte, and have the creation date of the project and the
"Saved on" date that it gives. The two runs without it must give different
.ntp files (the creation dates and the knobs ages of the nodes differ).
Project.getSourceDateEpoch() and the load of these files, which gives the
nodes new knobs ages, are tested by ProjectFileFormat.SourceDateEpoch.

Exit status: 0 on success, 1 on failure, 2 on a usage error.
--debugger runs NatronRenderer under natron-lldb.sh, or set
NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner

TIMEOUT = 300  # seconds
EPOCH = "1767225600"  # 2026-01-01 00:00 UTC
# the text and binary .ntp files, and the Python project
NAMES = ("project.ntp", "binary.ntp", "project.py")
CREATION_DATE_TAG = b"<CreationDate>%d</CreationDate>" % (int(EPOCH) * 1000)

SCRIPT = """import os

import NatronEngine

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum
app = app1
group = app.createNode("fr.inria.built-in.Group")
group.setScriptName("Group1")
dot = app.createNode("fr.inria.built-in.Dot", -1, group)
dot.setScriptName("Dot1")
backdrop = app.createNode("fr.inria.built-in.BackDrop")
backdrop.getParam("Label").setValue("reproducible")
param = group.createDoubleParam("gain", "Gain")
param.setValue(2.5)
folder = os.environ["NATRON_TEST_OUTPUT_DIR"]
assert app.saveProjectCopy(os.path.join(folder, "binary.ntp"), FORMATS.eProjectFileFormatBinary)
assert app.saveProjectAs(os.path.join(folder, "project.ntp"), FORMATS.eProjectFileFormatText)
assert app.saveProjectAsPython(os.path.join(folder, "project.py"))
"""


def _read(path):
    with open(path, "rb") as f:
        return f.read()


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    cmd_wrapper = natronrunner.wrapper(argv[2:])
    tmp_dir = tempfile.mkdtemp(prefix="natron-reproducible-project-test-")
    try:
        script = os.path.join(tmp_dir, "build_project.py")
        with open(script, "w") as f:
            f.write(SCRIPT)
        files = {}
        for label, epoch in (("epoch1", EPOCH), ("epoch2", EPOCH),
                             ("now1", None), ("now2", None)):
            out_dir = os.path.join(tmp_dir, label)
            os.mkdir(out_dir)
            env = natronrunner.natron_env(
                tmp_dir, NATRON_DISK_CACHE_PATH=os.path.join(tmp_dir, "cache"),
                NATRON_TEST_OUTPUT_DIR=out_dir, SOURCE_DATE_EPOCH=epoch)
            print("run %s (SOURCE_DATE_EPOCH %s)" % (label, epoch or "unset"))
            if natronrunner.run_ok(cmd_wrapper + [argv[1], "--no-settings", "-t", script],
                                   env, TIMEOUT) is None:
                return 1
            files[label] = {name: _read(os.path.join(out_dir, name))
                            for name in NAMES}
        failed = False
        for name in NAMES:
            if files["epoch1"][name] != files["epoch2"][name]:
                print("FAILED: the two %s saved with SOURCE_DATE_EPOCH differ" % name)
                failed = True
        if CREATION_DATE_TAG not in files["epoch1"]["project.ntp"]:
            print("FAILED: project.ntp saved with SOURCE_DATE_EPOCH doesn't have "
                  + CREATION_DATE_TAG.decode())
            failed = True
        if files["now1"]["project.ntp"] == files["now2"]["project.ntp"]:
            print("FAILED: the two project.ntp saved without SOURCE_DATE_EPOCH are identical")
            failed = True
        if CREATION_DATE_TAG in files["now1"]["project.ntp"]:
            print("FAILED: project.ntp saved without SOURCE_DATE_EPOCH has "
                  + CREATION_DATE_TAG.decode())
            failed = True
        if failed:
            for label in ("epoch1", "epoch2"):
                print("---- %s project.ntp ----" % label)
                sys.stdout.write(files[label]["project.ntp"].decode("utf-8", "replace"))
            return 1
        print("reproducible project test passed")
        return 0
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
