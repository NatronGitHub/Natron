# A PyPlug for Tests/gui/headless_pyplug_inner_values.py: version 1 of NatronTestInnerValues.py inside a PyPlug.


def getPluginID():
    return "fr.natron.test.InnerValuesOuter"


def getLabel():
    return "NatronTestInnerValuesOuter"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    inner = app.createNode("fr.natron.test.InnerValues", 1, group)
    inner.setScriptName("Inner")
    output = app.createNode("fr.inria.built-in.Output", 1, group)
    output.connectInput(0, inner)
