# A PyPlug of built-in nodes that places its nodes (Input -> Dot -> Output), for the round trip of the Python projects
# (Tests/gui/run_ntp_python_roundtrip_test.py adds this directory to NATRON_PLUGIN_PATH, and loads
# Tests/data/PyPlugInnerLayout-2.6.ntp): a project saved by NatronRenderer keeps the positions of the nodes of a node
# that this script made, as a Python project keeps them.


def getPluginID():
    return "fr.natron.test.InnerLayout"


def getLabel():
    return "NatronTestInnerLayout"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    source = app.createNode("fr.inria.built-in.Input", 1, group)
    source.setScriptName("Source")
    source.setPosition(0., 0.)
    dot = app.createNode("fr.inria.built-in.Dot", 1, group)
    dot.setScriptName("Dot1")
    dot.setPosition(10., 100.)
    dot.connectInput(0, source)
    output = app.createNode("fr.inria.built-in.Output", 1, group)
    output.setScriptName("Output1")
    output.setPosition(0., 200.)
    output.connectInput(0, dot)
