# A copy of a PyPlug node made by its installed script keeps the edits made inside it (#2541): its script makes the nodes
# again, then the copied state of each node replaces the script's, as when a project loads (#2488). The paste
# (NodeGraphPrivate::pasteNode()) used to restore the PyPlug node's own parameters only, so the pasted node had the
# values of the script. The PyPlug is Tests/data/pyplugs/NatronTestInnerValues.py (NATRON_PLUGIN_PATH, set by
# Tests/CMakeLists.txt). Skipped without openfx-misc's Roto, Merge, Transform and CornerPin (the PyPlug has a Roto node
# and a Tracker).
from natrontest import *

PYPLUG = "fr.natron.test.InnerValues"

for plugin in ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.TransformPlugin",
               "net.sf.openfx.CornerPinPlugin"):
    require_plugin(plugin)
check(PYPLUG in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG)


def inner_state(node):
    """The values inside the PyPlug instance node that the test edits."""
    name = node.getScriptName()
    roto = app.getNode(name + ".Roto")
    other = app.getNode(name + ".Other")
    check(roto is not None and other is not None, "the nodes of %s are missing" % name)
    square = roto.getRotoContext().getItemByName("Square")
    check(square is not None, "no Square shape in " + name)
    mix = other.getParam("mix")
    return {
        "premultiply": roto.getParam("premultiply").getValue(),
        "feather": square.getFeatherDistanceParam().getValue(),
        "otherMaskInvert": other.getParam("maskInvert").getValue(),
        "otherMix": (mix.getExpression(0)[0], mix.getValue()),
    }


node = app.createNode(PYPLUG, 1)
check(node is not None, "createNode(%s) failed" % PYPLUG)
wait_idle()
script_state = inner_state(node)
roto = app.getNode(node.getScriptName() + ".Roto")
roto.getParam("premultiply").set(not script_state["premultiply"])
roto.getRotoContext().getItemByName("Square").getFeatherDistanceParam().set(25.)
other = app.getNode(node.getScriptName() + ".Other")
other.getParam("maskInvert").set(False)  # its default value, which the script changed
other.getParam("mix").setExpression("", False)
other.getParam("mix").set(0.3)
edited = inner_state(node)
check(edited != script_state, "the edits changed nothing: %s" % (edited,))

app.clearSelection()
app.selectNode(node, True)
app.copySelectedNodes()
before = set(n.getScriptName() for n in app.getChildren())
app.pasteNodes()
wait_idle()
# (app.getChildren() also lists the internal nodes of the Roto nodes, which the paste makes too)
new = [n for n in app.getChildren() if n.getScriptName() not in before and n.getPluginID() == PYPLUG]
check(len(new) == 1, "the paste created %d nodes of %s" % (len(new), PYPLUG))
copy = new[0]
check(inner_state(copy) == edited, "the copy has %s, the copied node %s" % (inner_state(copy), edited))
