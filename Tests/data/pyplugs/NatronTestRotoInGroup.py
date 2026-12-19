# A PyPlug for Tests/gui/test_roto_pyplug_base_layer_removed.py (found through NATRON_PLUGIN_PATH): a Group with a Roto
# node with a square inside it, made by the script when the PyPlug is instantiated, also when a project loads.


def getPluginID():
    return "fr.natron.test.RotoInGroup"


def getLabel():
    return "NatronTestRotoInGroup"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    inner = app.createNode("fr.inria.built-in.Group", 1, group)
    inner.setScriptName("Inner")
    roto = app.createNode("fr.inria.built-in.Roto", 1, inner)
    roto.setScriptName("InnerRoto")
    square = roto.getRotoContext().createRectangle(100., 300., 200., 1)
    square.setScriptName("Square")
