"""A project restores the values that it saved for the nodes inside a PyPlug instance (#2488).

Needs Tests/data/pyplugs in NATRON_PLUGIN_PATH (set by Tests/CMakeLists.txt), which has two versions of the PyPlug
(NatronTestInnerValues.py and NatronTestInnerValuesV2.py) and a PyPlug that makes it
(NatronTestInnerValuesOuter.py). When a project loads a PyPlug instance from its script ("Load PyPlugs in projects
from .py if possible", the default), the script makes the nodes inside it, then the values that the project saved
for them, and for the PyPlug node's own parameters, replace the script's: parameters (also set back to their default
value), Roto shapes (also when all of them were removed: the empty base layer is saved), tracks, expressions (also
changed or removed), in a Group or a PyPlug inside the PyPlug too, and the aliases that the script made are kept.
The version of the PyPlug that the project saved is used, although a newer one is installed. An instance that was
not edited has the script's values. A saved node that the script doesn't make, or makes with another plug-in, keeps
the script's values, and that is not an error of the load. A project saved with another version of the PyPlug than
the one found loads the instance from the nodes that it saved, with their values. In a project saved by Natron 2.5
the saved values go over the script's. A Python project (.py), which writes each PyPlug instance as its Group,
restores the whole state of its nodes too.
Skipped without openfx-misc's Roto, Merge, Transform and CornerPin (the PyPlug has a Roto node and a Tracker).
"""
import os
import re
import tempfile

import NatronEngine
from NatronEngine import natron

import natronheadless
import natronrunner
from natronheadless import check

PYPLUG = "fr.natron.test.InnerValues"
OUTER = "fr.natron.test.InnerValuesOuter"
FORMATS = NatronEngine.Natron.ProjectFileFormatEnum


def state(app, name):
    """The values inside the PyPlug instance name that the test edits, and the number of Roto shapes."""
    roto = app.getNode(name + ".Roto")
    other = app.getNode(name + ".Other")
    sub_roto = app.getNode(name + ".Sub.SubRoto")
    tracker = app.getNode(name + ".Tracker")
    check(None not in (roto, other, sub_roto, tracker), "the nodes of %s are missing" % name)
    items = roto.getRotoContext().getBaseLayer().getChildren()
    square = roto.getRotoContext().getItemByName("Square")
    check(square is not None, "no Square shape in " + name)
    track = tracker.getTrackerContext().getTrackByName("corner")
    check(track is not None, "no corner track in " + name)
    center = track.getParam("centerPoint")

    def with_expression(param):
        return (param.getExpression(0)[0], param.getValue())

    return {
        "gain": with_expression(app.getNode(name).getParam("gain")),
        "premultiply": roto.getParam("premultiply").getValue(),
        "feather": square.getFeatherDistanceParam().getValue(),
        "opacity": with_expression(square.getOpacityParam()),
        "otherMaskInvert": other.getParam("maskInvert").getValue(),
        "otherMix": with_expression(other.getParam("mix")),
        "subPremultiply": sub_roto.getParam("premultiply").getValue(),
        "subOpacity": sub_roto.getParam("opacity").getValue(),
        "track": (center.getValue(0), center.getValue(1)),
        "shapes": len(items),
    }


SCRIPT_STATE = {"gain": ("thisNode.amount.get() * 2", 1.),
                "premultiply": False, "feather": 10., "opacity": ("thisGroup.amount.get()", 0.5),
                "otherMaskInvert": True, "otherMix": ("thisGroup.amount.get()", 0.5),
                "subPremultiply": False, "subOpacity": 1., "track": (10., 20.), "shapes": 1}
# amount 0.75 and subOpacity 0.4 (the parameters of the PyPlug node), the others inside it
EDITED_STATE = {"gain": ("", 0.2),
                "premultiply": True, "feather": 25., "opacity": ("thisGroup.amount.get() / 2", 0.375),
                "otherMaskInvert": False, "otherMix": ("", 0.3),
                "subPremultiply": True, "subOpacity": 0.4, "track": (15., 20.), "shapes": 1}


def edit(app, name):
    """The edits that a user may make with a Python script (the panels of the nodes inside a PyPlug are disabled)."""
    app.getNode(name).getParam("amount").set(0.75)
    app.getNode(name).getParam("subOpacity").set(0.4)
    app.getNode(name).getParam("gain").setExpression("", False)
    app.getNode(name).getParam("gain").set(0.2)
    roto = app.getNode(name + ".Roto")
    roto.getParam("premultiply").set(True)
    roto.getRotoContext().getItemByName("Square").getFeatherDistanceParam().set(25.)
    roto.getRotoContext().getItemByName("Square").getOpacityParam().setExpression("thisGroup.amount.get() / 2", False)
    other = app.getNode(name + ".Other")
    other.getParam("maskInvert").set(False)  # its default value
    other.getParam("mix").setExpression("", False)
    other.getParam("mix").set(0.3)
    app.getNode(name + ".Sub.SubRoto").getParam("premultiply").set(True)
    center = app.getNode(name + ".Tracker").getTrackerContext().getTrackByName("corner").getParam("centerPoint")
    center.setValue(15., 0)
    check(state(app, name) == EDITED_STATE, "edited %s: %s" % (name, state(app, name)))


def shape_count(app, name):
    """The number of shapes of the Roto node inside the PyPlug instance name."""
    roto = app.getNode(name + ".Roto")
    check(roto is not None, "no Roto node in " + name)
    return len(roto.getRotoContext().getBaseLayer().getChildren())


def load(app, path):
    """Loads path; returns the new app."""
    loaded = app.loadProject(path)
    check(loaded is not None, "could not load " + path)
    return loaded


def write(path, text):
    """Writes text to path; returns path."""
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    return path


def main(app):
    natronheadless.require_plugins("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin",
                                   *natronheadless.TRACKER_PLUGINS)
    for plugin in (PYPLUG, OUTER):
        check(plugin in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % plugin)
    # version 1 (version 2 is installed too)
    edited = app.createNode(PYPLUG, 1)
    unedited = app.createNode(PYPLUG, 1)
    outer = app.createNode(OUTER, 1)
    check(None not in (edited, unedited, outer), "createNode(%s) failed" % PYPLUG)
    edited_name, unedited_name = edited.getScriptName(), unedited.getScriptName()
    nested_name = outer.getScriptName() + ".Inner"
    # an instance whose Roto node has none of the shapes that the script made: the project keeps it empty (#2540:
    # its empty base layer is saved and restored)
    emptied = app.createNode(PYPLUG, 1)
    check(emptied is not None, "createNode(%s) failed" % PYPLUG)
    emptied_name = emptied.getScriptName()
    emptied_roto = app.getNode(emptied_name + ".Roto").getRotoContext()
    emptied_roto.getBaseLayer().removeItem(emptied_roto.getItemByName("Square"))
    check(shape_count(app, emptied_name) == 0, "the Square shape of %s is not removed" % emptied_name)
    check(state(app, edited_name) == SCRIPT_STATE, "new instance: %s" % (state(app, edited_name),))
    check(state(app, nested_name) == SCRIPT_STATE, "new nested instance: %s" % (state(app, nested_name),))
    edit(app, edited_name)
    edit(app, nested_name)

    with tempfile.TemporaryDirectory() as tmp:
        ntp = os.path.join(tmp, "project.ntp")
        check(app.saveProjectCopy(ntp, FORMATS.eProjectFileFormatText), "save failed")
        py = os.path.join(tmp, "project.py")
        check(app.saveProjectCopy(py, FORMATS.eProjectFileFormatPython), "save as .py failed")
        with open(ntp, encoding="utf-8") as f:
            text = f.read()

        app = load(app, ntp)
        check(not app.projectLoadedWithErrors(), "the project loaded with errors")
        check(state(app, edited_name) == EDITED_STATE, "edited instance, reloaded: %s" % (state(app, edited_name),))
        check(state(app, unedited_name) == SCRIPT_STATE,
              "unedited instance, reloaded (version 1): %s" % (state(app, unedited_name),))
        check(state(app, nested_name) == EDITED_STATE, "nested instance, reloaded: %s" % (state(app, nested_name),))
        check(shape_count(app, emptied_name) == 0,
              "emptied Roto, reloaded: %d shapes" % shape_count(app, emptied_name))
        # the alias that the script made is still there
        app.getNode(edited_name).getParam("subOpacity").set(0.6)
        check(app.getNode(edited_name + ".Sub.SubRoto").getParam("opacity").getValue() == 0.6,
              "the alias of subOpacity is lost")

        # a saved node that the script doesn't make (here renamed in the file): a line in the log, the others are
        # restored
        text_renamed, count = re.subn(r"<Plugin_script_name>SubRoto</Plugin_script_name>",
                                      "<Plugin_script_name>SubRotoOld</Plugin_script_name>", text, count=1)
        check(count == 1, "no SubRoto in the saved project")
        app = load(app, write(os.path.join(tmp, "renamed.ntp"), text_renamed))
        check(not app.projectLoadedWithErrors(), "a node that the script doesn't make is an error of the load")
        expected = dict(EDITED_STATE, subPremultiply=False)
        check(state(app, edited_name) == expected, "renamed SubRoto: %s" % (state(app, edited_name),))

        # a saved node that the script makes with another plug-in (here changed in the file): the script's values
        text_plugin, count = re.subn(r"(<Plugin_script_name>Roto</Plugin_script_name>\s*"
                                     r"<Plugin_id>)fr\.inria\.built-in\.Roto<",
                                     r"\g<1>fr.inria.built-in.RotoPaint<", text)
        check(count == 4, "%d Roto nodes in the saved project" % count)
        app = load(app, write(os.path.join(tmp, "plugin.ntp"), text_plugin))
        check(not app.projectLoadedWithErrors(), "a node made with another plug-in is an error of the load")
        expected = dict(EDITED_STATE, premultiply=False, feather=10., opacity=("thisGroup.amount.get()", 0.75))
        check(state(app, edited_name) == expected, "Roto saved as RotoPaint: %s" % (state(app, edited_name),))

        # a saved node that the script makes with another major version of its plug-in (here changed in the file)
        text_major, count = re.subn(r"(<Plugin_script_name>Other</Plugin_script_name>"
                                    r"(?:(?!<Plugin_major_version>).)*<Plugin_major_version>)(\d+)<",
                                    lambda m: "%s%d<" % (m.group(1), int(m.group(2)) + 1), text, flags=re.DOTALL)
        check(count == 4, "%d Merge nodes in the saved project" % count)
        app = load(app, write(os.path.join(tmp, "major.ntp"), text_major))
        check(not app.projectLoadedWithErrors(), "a node made with another major version is an error of the load")
        expected = dict(EDITED_STATE, otherMaskInvert=True, otherMix=("thisGroup.amount.get()", 0.75))
        check(state(app, edited_name) == expected,
              "Merge saved with another major version: %s" % (state(app, edited_name),))

        # saved with another version of the PyPlug: the instance is loaded from the nodes that the project saved
        text_version, count = re.subn(r"(<PythonModule>[^<]*NatronTestInnerValues\.py</PythonModule>\s*"
                                      r"<PythonModuleVersion>)1(</PythonModuleVersion>)", r"\g<1>0\g<2>", text)
        check(count == 4, "%d instances of %s in the saved project" % (count, PYPLUG))
        app = load(app, write(os.path.join(tmp, "other-version.ntp"), text_version))
        check(not app.projectLoadedWithErrors(), "another saved version is an error of the load")
        check(state(app, edited_name) == EDITED_STATE, "other version: %s" % (state(app, edited_name),))
        check(state(app, nested_name) == EDITED_STATE, "nested, other version: %s" % (state(app, nested_name),))

        # saved by Natron 2.5, which didn't save every parameter with an expression: the saved values go over the
        # script's, which keeps its expressions (also that of the PyPlug's gain) and the value that was set back to its
        # default. The shapes are those of the file, whose expressions a project of Natron 2.5 doesn't give them (it
        # only copied there the expression of the node's parameter, which their selection showed): the Square has its
        # saved value
        app = load(app, write(os.path.join(tmp, "natron-2.5.ntp"), natronrunner.saved_by_natron25(text)))
        check(not app.projectLoadedWithErrors(), "the Natron 2.5 project loaded with errors")
        expected = dict(EDITED_STATE, gain=("thisNode.amount.get() * 2", 1.5), opacity=("", 1.), otherMaskInvert=True,
                        otherMix=("thisGroup.amount.get()", 0.75))
        check(state(app, edited_name) == expected, "Natron 2.5: %s" % (state(app, edited_name),))
        check(state(app, nested_name) == expected, "Natron 2.5, nested: %s" % (state(app, nested_name),))

        # a Python project writes each PyPlug instance as its Group, with its nodes (also those of a Group inside it,
        # the Roto shapes and the tracks)
        app = load(app, py)
        check(state(app, edited_name) == EDITED_STATE, ".py: %s" % (state(app, edited_name),))
        check(state(app, unedited_name) == SCRIPT_STATE, ".py, unedited instance: %s" % (state(app, unedited_name),))
        check(state(app, nested_name) == EDITED_STATE, ".py, nested: %s" % (state(app, nested_name),))
        check(shape_count(app, emptied_name) == 0, ".py, emptied Roto: %d shapes" % shape_count(app, emptied_name))


natronheadless.run(main)
