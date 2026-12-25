# A PyPlug for Tests/gui/test_page_secret_tab.py (found through NATRON_PLUGIN_PATH): a net.natron.test.PageSecret node,
# "Inner", connected to the Output.


def getPluginID():
    return "fr.natron.test.PageSecret"


def getLabel():
    return "NatronTestPageSecret"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    inner = app.createNode("net.natron.test.PageSecret", -1, group)
    inner.setScriptName("Inner")
    output = app.createNode("fr.inria.built-in.Output", 1, group)
    output.setScriptName("Output")
    output.connectInput(0, inner)
