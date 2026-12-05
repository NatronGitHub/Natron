"""The Roto shapes that a PyPlug makes while a Natron 2.5 project loads render as in Natron 2.5 (#2393, #2394); its
paint strokes don't get the Natron 2.5 brush (#2398).

Needs Tests/data/pyplugs in NATRON_PLUGIN_PATH (set by Tests/CMakeLists.txt). A project that holds a PyPlug instance
saves the PyPlug, not its nodes: its script makes them again when the project loads (when "Load PyPlugs in projects
from .py if possible" is on, the default). Its shapes are new items, which got the defaults of 2.6. While a project
saved by Natron 2.5 or earlier loads, they get the Natron 2.5 feather fall-off curve, and the "from" operator, which
was B - a colour in 2.5, becomes "minus". A new instance, and the same project saved by 2.6, keep the 2.6 defaults.
A paint stroke, which a Python script can make since 2.6 only, is a 2.6 stroke: it keeps the brush of 2.6 (Natron 2.5
brush unchecked) in both projects; the strokes of the project itself get the Natron 2.5 brush when it was saved by 2.5.
The project of the test is saved by this version, then its version is set to 2.5.0 (only the header changes).
"""
import os
import re
import tempfile

import NatronEngine
from NatronEngine import natron

import natronheadless
from natronheadless import check

PYPLUG = "fr.natron.test.RotoFrom"
STROKE_PYPLUG = "fr.natron.test.RotoPaintStroke"
FORMATS = NatronEngine.Natron.ProjectFileFormatEnum


def shape_state(app, group_name):
    """(fall-off curve, operator) of the square of the PyPlug instance group_name."""
    roto = app.getNode(group_name + ".Roto")
    check(roto is not None, "no Roto node in " + group_name)
    square = roto.getRotoContext().getItemByName("Square")
    check(square is not None, "no Square shape in " + group_name)
    curve = square.getParam("featherFallOffCurve")
    operator = square.getCompositingOperatorParam()
    return curve.getOption(curve.getValue()), operator.getOption(operator.getValue())


def stroke_brush(app, group_name):
    """Whether the stroke of the PyPlug instance group_name has the Natron 2.5 brush."""
    paint = app.getNode(group_name + ".RotoPaint")
    check(paint is not None, "no RotoPaint node in " + group_name)
    stroke = paint.getRotoContext().getItemByName("Brush")
    check(stroke is not None, "no Brush stroke in " + group_name)
    return stroke.getParam("natron25Brush").getValue()


def main(app):
    natronheadless.require_plugins("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin",
                                   "net.sf.openfx.ConstantPlugin")
    check(PYPLUG in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG)
    node = app.createNode(PYPLUG)
    check(node is not None, "createNode(%s) failed" % PYPLUG)
    name = node.getScriptName()
    check(shape_state(app, name) == ("linear", "from"), "new instance: %s" % (shape_state(app, name),))
    check(STROKE_PYPLUG in natron.getPluginIDs(), "%s not found" % STROKE_PYPLUG)
    stroke_node = app.createNode(STROKE_PYPLUG)
    check(stroke_node is not None, "createNode(%s) failed" % STROKE_PYPLUG)
    stroke_name = stroke_node.getScriptName()
    check(not stroke_brush(app, stroke_name), "new instance: the Natron 2.5 brush")
    with tempfile.TemporaryDirectory() as tmp:
        path26 = os.path.join(tmp, "project-2.6.ntp")
        check(app.saveProjectCopy(path26, FORMATS.eProjectFileFormatText), "save failed")
        with open(path26, encoding="utf-8") as f:
            text = f.read()
        check("<VersionMinor>6</VersionMinor>" in text, "not saved by 2.6")
        path25 = os.path.join(tmp, "project-2.5.ntp")
        with open(path25, "w", encoding="utf-8") as f:
            f.write(re.sub(r"<VersionMinor>6</VersionMinor>", "<VersionMinor>5</VersionMinor>", text, count=1))
        for path, expected in ((path25, ("natron25", "minus")), (path26, ("linear", "from"))):
            loaded = app.loadProject(path)
            check(loaded is not None, "could not load " + path)
            state = shape_state(loaded, name)
            check(state == expected, "%s: %s, expected %s" % (os.path.basename(path), state, expected))
            check(not stroke_brush(loaded, stroke_name), "%s: the stroke of the PyPlug has the Natron 2.5 brush"
                  % os.path.basename(path))
            app = loaded


natronheadless.run(main)
