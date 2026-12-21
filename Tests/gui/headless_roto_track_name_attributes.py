"""Roto items named with a Python keyword, and tracks whose names are equal once made script-friendly, keep their
Python attributes (#3069).

- Natron declares each Roto item to Python as an attribute of <node>.roto, under the attributes of its layers
  (app1.RotoPaint1.roto.Layer1.Bezier1). A keyword is a name that Natron 2.5 allowed and that this version keeps
  (RotoItem::setScriptName(), RotoItem::load()), but "roto.Layer1.if = ..." is a SyntaxError: such an item, and the
  items of such a layer, had no attribute, and a rename or a removal printed the error. The attributes are now set,
  read and deleted with setattr(), getattr() and delattr() for a keyword.
- Track.setScriptName() checked that no other track had the name it was given, not the name that it sets (a space
  becomes "_"): "a b" renamed a track "a_b" where another track had that name, which took its attribute.

Skipped without openfx-misc's Roto, Merge and Constant, which the RotoPaint node needs to render its items, and its
Transform and CornerPin, which the Tracker creates inside it.
"""

import __main__  # app1, whose attributes Natron declares (natron.getInstance(0) is another App object)
import os
import tempfile

import NatronEngine

import natronheadless

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum
ROTOPAINT_PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.ConstantPlugin")
TRACKER_PLUGINS = ("net.sf.openfx.TransformPlugin", "net.sf.openfx.CornerPinPlugin")  # inside every Tracker
check = natronheadless.check


def attribute(roto, item):
    """The Python attribute of item under roto (app1.RotoPaint1.roto), found from the names of its layers."""
    names = []
    while item is not None:
        names.insert(0, item.getScriptName())
        item = item.getParentLayer()
    value = roto
    for name in names:
        check(hasattr(value, name), "no attribute %r on the way to %s" % (name, ".".join(names)))
        value = getattr(value, name)
    return value


def check_item(app, node_name, path):
    """The item of the RotoPaint node node_name whose names, from the base layer down, are path has its attribute."""
    node = app.getNode(node_name)
    item = node.getRotoContext().getItemByName(path[-1])
    check(item is not None, "no Roto item %r" % path[-1])
    found = attribute(getattr(__main__.app1, node_name).roto, item)
    check(found.getScriptName() == path[-1], "the attribute of %r is the item %r" % (path, found.getScriptName()))
    names = []
    parent = item
    while parent is not None:
        names.insert(0, parent.getScriptName())
        parent = parent.getParentLayer()
    check(names == path, "the item %r is at %r" % (path[-1], names))


def check_roto(app, root):
    node = app.createNode("fr.inria.built-in.RotoPaint")
    check(node is not None, "createNode(RotoPaint) failed")
    node.setScriptName("RotoPaint1")
    context = node.getRotoContext()
    base = context.getBaseLayer().getScriptName()
    layer = context.createLayer()
    _, output = natronheadless.output_of(layer.setScriptName, "if")
    natronheadless.check_no_python_error(output, "naming a layer if")
    check_item(app, "RotoPaint1", [base, "if"])
    bezier = context.createBezier(10., 10., 1)
    bezier.setCurveFinished(True)
    _, output = natronheadless.output_of(layer.addItem, bezier)
    natronheadless.check_no_python_error(output, "moving a shape into the layer if")
    _, output = natronheadless.output_of(bezier.setScriptName, "None")
    natronheadless.check_no_python_error(output, "naming a shape None")
    check_item(app, "RotoPaint1", [base, "if", "None"])
    # a rename deletes the attribute of the old name
    _, output = natronheadless.output_of(bezier.setScriptName, "renamed")
    natronheadless.check_no_python_error(output, "renaming the shape None")
    check(not hasattr(getattr(getattr(__main__.app1.RotoPaint1.roto, base), "if"), "None"),
          "the attribute of the old name None is still there")
    _, output = natronheadless.output_of(bezier.setScriptName, "class")
    natronheadless.check_no_python_error(output, "naming a shape class")
    check_item(app, "RotoPaint1", [base, "if", "class"])

    # saved and loaded again
    path = os.path.join(root, "roto.ntp")
    check(app.saveProjectAs(path, FORMATS.eProjectFileFormatText), "could not save " + path)
    loaded, output = natronheadless.output_of(app.loadProject, path)
    check(loaded is not None, "could not load " + path)
    natronheadless.check_no_python_error(output, "loading " + path)
    check_item(loaded, "RotoPaint1", [base, "if"])
    check_item(loaded, "RotoPaint1", [base, "if", "class"])

    # removed: the attribute goes
    loaded_layer = loaded.getNode("RotoPaint1").getRotoContext().getItemByName("if")
    shape = loaded.getNode("RotoPaint1").getRotoContext().getItemByName("class")
    _, output = natronheadless.output_of(loaded_layer.removeItem, shape)
    natronheadless.check_no_python_error(output, "removing the shape class")
    check(not hasattr(getattr(getattr(__main__.app1.RotoPaint1.roto, base), "if"), "class"),
          "the attribute of the removed shape is still there")
    return loaded


def check_tracks(app):
    tracker = app.createNode("fr.inria.built-in.Tracker")
    tracker.setScriptName("Tracker1")
    context = tracker.getTrackerContext()
    first = context.createTrack(False)
    first.setScriptName("a_b")
    second = context.createTrack(False)
    second.setScriptName("other")
    second.setScriptName("a b")
    names = [track.getScriptName() for track in context.getAllTracks()]
    check(names == ["a_b", "other"], "the tracks are %r: two tracks have the name a_b" % names)
    found = __main__.app1.Tracker1.tracker.a_b
    check(found.getScriptName() == "a_b" and found.getParam("centerPoint") is not None, "no attribute a_b")
    check(__main__.app1.Tracker1.tracker.other.getScriptName() == "other",
          "the attribute other is not the second track")


def main(app):
    natronheadless.require_plugins(*(ROTOPAINT_PLUGINS + TRACKER_PLUGINS))
    with tempfile.TemporaryDirectory() as root:
        check_tracks(app)
        check_roto(app, root)


natronheadless.run(main)
