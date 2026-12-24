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

"""Headless test: the Time Offset Mode menu of the viewer toolbar of Roto and RotoPaint (Clone and Reveal tools) has
its own label and tooltip, not those of the Time Offset field, and keeps the script name that Natron 2.5 gave it,
timeOffsetSpinbox2: a project saved by Natron 2.5.0 with the Time Offset at 7 and the mode Absolute
(Tests/data/RotoTimeOffsetMode-2.5.ntp, made by RotoTimeOffsetMode-2.5.py) loads both.
"""

import os
import shutil
import tempfile

import natronheadless
from natronheadless import check

DATA = os.path.join(os.path.dirname(os.path.abspath(natronheadless.__file__)), os.pardir, "data")


def check_mode_menu(node, what):
    """The Time Offset field and the Time Offset Mode menu of node, with their labels and tooltips."""
    offset = node.getParam("timeOffsetSpinbox")
    mode = node.getParam("timeOffsetSpinbox2")
    check(type(offset).__name__ == "IntParam", f"{what}: timeOffsetSpinbox is {offset!r}")
    check(type(mode).__name__ == "ChoiceParam", f"{what}: timeOffsetSpinbox2 is {mode!r}")
    check(offset.getLabel() == "Time Offset", f"{what}: the Time Offset label is {offset.getLabel()!r}")
    check(mode.getLabel() == "Time Offset Mode", f"{what}: the Time Offset Mode label is {mode.getLabel()!r}")
    check(mode.getHelp() != offset.getHelp(), f"{what}: the menu has the tooltip of the field")
    check(mode.getOptions() == ["Relative", "Absolute"], f"{what}: the mode options are {mode.getOptions()!r}")
    return offset, mode


def main(app):
    # The Roto and RotoPaint nodes render through these openfx-misc plug-ins, and can't be created or loaded
    # without them (Node::createRotoContextConditionnally()).
    natronheadless.require_plugins("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin",
                                   "net.sf.openfx.ConstantPlugin")

    tmp = tempfile.mkdtemp(prefix="natron-test-timeoffset25-")
    try:
        source = os.path.join(tmp, "RotoTimeOffsetMode-2.5.ntp")  # a copy: loading writes a lock file next to it
        shutil.copy(os.path.join(DATA, "RotoTimeOffsetMode-2.5.ntp"), source)
        loaded = app.loadProject(source)
        check(loaded is not None, "could not load " + source)
        paint = loaded.getNode("RotoPaint1")
        check(paint is not None, "no RotoPaint1")
        offset, mode = check_mode_menu(paint, "the 2.5 project")
        check(offset.getValue() == 7, f"the Time Offset of the 2.5 project is {offset.getValue()}")
        check(mode.getValue() == 1, f"the Time Offset Mode of the 2.5 project is {mode.getOption(mode.getValue())!r}")

        for pluginID in ("fr.inria.built-in.Roto", "fr.inria.built-in.RotoPaint"):
            node = loaded.createNode(pluginID)
            check(node is not None, f"createNode({pluginID}) failed")
            check_mode_menu(node, pluginID)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


natronheadless.run(main)
