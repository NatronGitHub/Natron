"""The expression that a PyPlug exported by Natron 2.5 sets on a parameter of its Roto node goes to the last shape that
its script made, as in Natron 2.5 (#3156).

Natron 2.5 selected each shape that Roto.createBezier() made, so that the last one followed the parameters of the
node, and its PyPlug exporter wrote the expressions of the nodes after their shapes: the last shape rendered with the
node's expression (Natron 2.5.0 renders a selected shape with the Translate expression "frame * 10" at 200 on frame
20). Natron 2.6 doesn't select a shape that a script makes, and an expression on the node's parameter goes to the
selected shapes: the script of a PyPlug exported by Natron 2.5 (its header says so) gives it to its last shape, unless
the script made a layer after it (Natron 2.5 then selected the layer, and the shape kept its own Translate). Needs
Tests/data/pyplugs in NATRON_PLUGIN_PATH (set by Tests/CMakeLists.txt). Skipped without openfx-misc's Roto.
"""
import natronheadless
from NatronEngine import natron
from natronheadless import check

PYPLUG = "fr.natron.test.RotoExpression25"


def main(app):
    natronheadless.require_plugins("net.sf.openfx.RotoPlugin")
    check(PYPLUG in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG)
    group = app.createNode(PYPLUG, 1)
    check(group is not None, "createNode(%s) failed" % PYPLUG)
    for node, name, expression, at20 in (("Roto", "A", "", 0.), ("Roto", "B", "frame * 10", 200.), ("RotoL", "C", "", 0.)):
        roto = app.getNode(group.getScriptName() + "." + node)
        check(roto is not None, "no node %s in the PyPlug" % node)
        shape = roto.getRotoContext().getItemByName(name)
        check(shape is not None, "no shape " + name)
        translate = shape.getParam("translate")
        check(translate.getExpression(0)[0] == expression,
              "%s: Translate expression %r, not %r" % (name, translate.getExpression(0)[0], expression))
        check(translate.getValueAtTime(20, 0) == at20,
              "%s: Translate %g at frame 20, not %g" % (name, translate.getValueAtTime(20, 0), at20))


natronheadless.run(main)
