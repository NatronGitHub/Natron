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

"""Headless test: connecting an input with another pixel aspect ratio from Python (OFX image effects 3.8).

A Merge does not support inputs with different pixel aspect ratios. With a square-pixel input on B:
- Effect.canConnectInput() is False for an anamorphic (PAR 2) input on A, and Effect.connectInput() raises
  ValueError, naming both nodes and their PARs, and leaves A unconnected;
- Effect.connectInput() returns False, without raising, when the connection is not possible otherwise (A is
  already connected);
- Effect.connectInputWithReformat() inserts a Reformat that resamples it to PAR 1, and returns it; it connects
  directly and returns None when no Reformat is needed;
- a Python project and a PyPlug (Tests/data/pyplugs/NatronTestParMismatch.py) that connect such inputs still load,
  with the inputs connected as saved, also through a node whose PAR comes from upstream (a NoOp, whose PAR is only
  known once the graph is complete).
Needs openfx-misc (Rectangle, Merge, Reformat).
"""

import os
import tempfile

import natronheadless

RECTANGLE = "net.sf.openfx.Rectangle"
MERGE = "net.sf.openfx.MergePlugin"
REFORMAT = "net.sf.openfx.Reformat"
NOOP = "net.sf.openfx.NoOpPlugin"
PYPLUG = "fr.natron.test.ParMismatch"

# A Python project with the same connections (Effect.connectInput() as Natron writes them)
PROJECT = """# -*- coding: utf-8 -*-
# Natron Project


def set_option(param, option):
    options = list(param.getOptions())
    param.set(options.index(option))


def createProject(app):
    rect = app.createNode("net.sf.openfx.Rectangle", -1, app)
    rect.setScriptName("Rect")
    anamorphic = app.createNode("net.sf.openfx.Reformat", -1, app)
    anamorphic.setScriptName("Anamorphic")
    set_option(anamorphic.getParam("reformatType"), "box")
    set_option(anamorphic.getParam("resize"), "distort")
    anamorphic.getParam("boxSize").set(960, 1080)
    anamorphic.getParam("boxPar").set(2.)
    anamorphic.getParam("boxFixed").set(True)
    anamorphic.connectInput(0, rect)
    merge = app.createNode("net.sf.openfx.MergePlugin", -1, app)
    merge.setScriptName("Merge")
    merge.connectInput(0, rect)
    merge.connectInput(1, anamorphic)
    noop = app.createNode("net.sf.openfx.NoOpPlugin", -1, app)
    noop.setScriptName("NoOp")
    noop.connectInput(0, anamorphic)
    merge2 = app.createNode("net.sf.openfx.MergePlugin", -1, app)
    merge2.setScriptName("Merge2")
    merge2.connectInput(0, rect)
    merge2.connectInput(1, noop)


if __name__ == "__main__":
    createProject(app)
"""


def input_index(node, label):
    """The input of node with that label."""
    for i in range(node.getMaxInputCount()):
        if node.getInputLabel(i) == label:
            return i
    raise AssertionError("%s has no input %s" % (node.getScriptName(), label))


def anamorphic_rectangle(app, name):
    """A Rectangle and a Reformat of it to PAR 2 (the box keeps its displayed size); returns both."""
    rect = app.createNode(RECTANGLE)
    rect.setScriptName(name + "Rect")
    anamorphic = app.createNode(REFORMAT)
    anamorphic.setScriptName(name + "Anamorphic")
    natronheadless.set_option(anamorphic, "reformatType", "box")
    natronheadless.set_option(anamorphic, "resize", "distort")
    fmt = rect.getOutputFormat()
    anamorphic.getParam("boxSize").set((fmt.x2 - fmt.x1) // 2, fmt.y2 - fmt.y1)
    anamorphic.getParam("boxPar").set(2.)
    anamorphic.getParam("boxFixed").set(True)
    natronheadless.check(anamorphic.connectInput(0, rect), "could not connect the Reformat to the Rectangle")
    natronheadless.check(anamorphic.getPixelAspectRatio() == 2.,
                         "the anamorphic Reformat has PAR %g" % anamorphic.getPixelAspectRatio())
    return rect, anamorphic


def check_interactive(app):
    """connectInput() raises, canConnectInput() is False, connectInputWithReformat() inserts a Reformat."""
    rect, anamorphic = anamorphic_rectangle(app, "Interactive")
    merge = app.createNode(MERGE)
    a = input_index(merge, "A")
    b = input_index(merge, "B")
    natronheadless.check(merge.canConnectInput(b, rect), "B: canConnectInput() is False")
    natronheadless.check(merge.connectInput(b, rect), "B: connectInput() failed")

    natronheadless.check(not merge.canConnectInput(a, anamorphic),
                         "A: canConnectInput() is True for an input with another PAR")
    try:
        merge.connectInput(a, anamorphic)
    except ValueError as e:
        message = str(e)
        for part in (anamorphic.getLabel(), merge.getLabel(), " 2", " 1", "connectInputWithReformat"):
            natronheadless.check(part in message, "the ValueError does not say %r: %s" % (part, message))
    else:
        raise AssertionError("connectInput() did not raise ValueError for an input with another PAR")
    natronheadless.check(merge.getInput(a) is None, "A was connected: %r" % merge.getInput(a))

    reformat = merge.connectInputWithReformat(a, anamorphic)
    natronheadless.check(reformat is not None, "connectInputWithReformat() returned None")
    natronheadless.check(reformat.getPluginID() == REFORMAT, "it returned a %s" % reformat.getPluginID())
    natronheadless.check(merge.getInput(a) == reformat, "A is %r, not the Reformat" % merge.getInput(a))
    natronheadless.check(reformat.getInput(0) == anamorphic, "the Reformat's input is %r" % reformat.getInput(0))
    natronheadless.check(reformat.getPixelAspectRatio() == 1.,
                         "the Reformat has PAR %g" % reformat.getPixelAspectRatio())
    fmt, rect_fmt = reformat.getOutputFormat(), rect.getOutputFormat()
    natronheadless.check((fmt.x2 - fmt.x1, fmt.y2 - fmt.y1) == (rect_fmt.x2 - rect_fmt.x1, rect_fmt.y2 - rect_fmt.y1),
                         "the Reformat's format is %dx%d" % (fmt.x2 - fmt.x1, fmt.y2 - fmt.y1))
    natronheadless.check("PAR 2 to 1" in reformat.getLabel(), "the Reformat's label: %r" % reformat.getLabel())

    # A is connected: connectInput() returns False for the other PAR too, without raising
    natronheadless.check(not merge.connectInput(a, anamorphic), "connectInput() replaced the connected A")
    natronheadless.check(merge.getInput(a) == reformat, "A is %r, not the Reformat" % merge.getInput(a))

    # no Reformat needed: connected directly, None
    other = app.createNode(MERGE)
    natronheadless.check(other.connectInputWithReformat(input_index(other, "B"), rect) is None,
                         "a Reformat was inserted for a first input")
    natronheadless.check(other.getInput(input_index(other, "B")) == rect, "the first input was not connected")
    # a connection that is not possible (A is connected): ValueError, no Reformat created
    count = len(app.getChildren())
    try:
        merge.connectInputWithReformat(a, rect)
    except ValueError:
        pass
    else:
        raise AssertionError("connectInputWithReformat() on a connected input did not raise ValueError")
    natronheadless.check(len(app.getChildren()) == count, "a node was created by a failed connectInputWithReformat()")


def check_loads(app):
    """A Python project and a PyPlug connect inputs with different PARs as saved."""
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "par_mismatch.py")
        with open(path, "w") as f:
            f.write(PROJECT)
        loaded = app.loadProject(path)
        natronheadless.check(loaded is not None, "could not load " + path)
        merge = loaded.getNode("Merge")
        natronheadless.check(merge is not None, "the project has no Merge")
        natronheadless.check(merge.getInput(1) == loaded.getNode("Anamorphic"),
                             "the project's Merge A is %r" % merge.getInput(1))
        natronheadless.check(merge.getInput(0) == loaded.getNode("Rect"),
                             "the project's Merge B is %r" % merge.getInput(0))
        noop, merge2 = loaded.getNode("NoOp"), loaded.getNode("Merge2")
        natronheadless.check(merge2.getInput(1) == noop, "the project's Merge2 A is %r" % merge2.getInput(1))
        natronheadless.check(noop.getPixelAspectRatio() == 2., "the NoOp has PAR %g" % noop.getPixelAspectRatio())
        app = loaded

    if PYPLUG not in natronheadless.natron.getPluginIDs():
        raise AssertionError("the test PyPlug %s is not found (NATRON_PLUGIN_PATH=%s)"
                             % (PYPLUG, os.environ.get("NATRON_PLUGIN_PATH", "")))
    group = app.createNode(PYPLUG)
    natronheadless.check(group is not None, "could not create the PyPlug")
    merge = group.getNode("Merge")
    natronheadless.check(merge is not None, "the PyPlug has no Merge")
    natronheadless.check(merge.getInput(1) == group.getNode("Anamorphic"), "the PyPlug's Merge A is %r" % merge.getInput(1))
    return app


def main(app):
    """Runs the checks."""
    natronheadless.require_plugins(RECTANGLE, MERGE, REFORMAT, NOOP)
    check_interactive(app)
    check_loads(app)


natronheadless.run(main)
