"""The Roto shapes of a PyPlug render as in Natron 2.5 when a Natron 2.5 project loads (#2393, #2394); its paint
strokes don't get the Natron 2.5 brush (#2398).

Needs Tests/data/pyplugs in NATRON_PLUGIN_PATH (set by Tests/CMakeLists.txt). When a project loads a PyPlug instance
(with "Load PyPlugs in projects from .py if possible" on, the default), its script makes its nodes again, then the
project's values go over theirs, Roto shapes included (#2488), unless the project saved another version of the
PyPlug. While a project saved by Natron 2.5 or earlier loads, both the shapes of the project and those that a script
makes get the Natron 2.5 feather fall-off curve (unless a curve was saved), and the "from" operator, which was
B - a colour in 2.5, becomes "minus". A new instance, and the same project saved by 2.6, keep the 2.6 defaults.
A paint stroke, which a Python script can make since 2.6 only, is a 2.6 stroke: it keeps the brush of 2.6 (Natron 2.5
brush unchecked) in both projects; the strokes of the project itself get the Natron 2.5 brush when it was saved by 2.5.
The project of the test is saved by this version, then made a Natron 2.5 project: its version is set to 2.5.0 and its
shapes lose their fall-off curve, which 2.5 didn't have. A copy saved with version 0 of the RotoFrom PyPlug has the
shapes that the script makes during the load. Each project, once saved again by 2.6, loads with the same shapes: the
nodes inside the PyPlug are saved, and their values replace those of its script when the project loads (#2468).
"""
import os
import re
import tempfile

import NatronEngine
from NatronEngine import natron

import natronheadless
import natronrunner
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


def as_saved_by_2_5(text):
    """The project text of Natron 2.6 as Natron 2.5 would have saved it: its header and nodes, and no fall-off curve."""
    text = natronrunner.saved_by_natron25(text)
    curve = re.compile(r"<NbItems>(\d+)</NbItems>((?:(?!<NbItems>).)*?)<Item>\s*<Name>featherFallOffCurve</Name>"
                       r".*?</Item>\s*", re.DOTALL)
    text, count = curve.subn(lambda m: "<NbItems>%d</NbItems>%s" % (int(m.group(1)) - 1, m.group(2)), text)
    check(count >= 1, "no fall-off curve in the project")
    return text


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
        check("<VersionMinor>%d</VersionMinor>" % natron.getNatronVersionMinor() in text, "not saved by this version")
        text25 = as_saved_by_2_5(text)
        path25 = os.path.join(tmp, "project-2.5.ntp")
        with open(path25, "w", encoding="utf-8") as f:
            f.write(text25)
        # the shapes that the script makes: the project saved another version of the PyPlug (NatronRenderer answers
        # "yes" to "use the other version?")
        text25_script, count = re.subn(r"(NatronTestRotoFrom\.py</PythonModule>\s*<PythonModuleVersion>)1<",
                                       r"\g<1>0<", text25)
        check(count == 1, "%d RotoFrom instances in the project" % count)
        path25_script = os.path.join(tmp, "project-2.5-script.ntp")
        with open(path25_script, "w", encoding="utf-8") as f:
            f.write(text25_script)
        for path, expected in ((path25, ("natron25", "minus")), (path25_script, ("natron25", "minus")),
                               (path26, ("linear", "from"))):
            loaded = app.loadProject(path)
            check(loaded is not None, "could not load " + path)
            state = shape_state(loaded, name)
            check(state == expected, "%s: %s, expected %s" % (os.path.basename(path), state, expected))
            check(not stroke_brush(loaded, stroke_name), "%s: the stroke of the PyPlug has the Natron 2.5 brush"
                  % os.path.basename(path))
            app = loaded
            # saved again, by this version: the project saves the nodes inside the PyPlug, which keep their state when
            # it loads again, after the script made them as 2.6 nodes (#2468)
            resaved = path[:-len(".ntp")] + "-resaved.ntp"
            check(app.saveProjectCopy(resaved, FORMATS.eProjectFileFormatText), "save of %s failed" % resaved)
            loaded = app.loadProject(resaved)
            check(loaded is not None, "could not load " + resaved)
            state = shape_state(loaded, name)
            check(state == expected, "%s: %s, expected %s" % (os.path.basename(resaved), state, expected))
            app = loaded


natronheadless.run(main)
