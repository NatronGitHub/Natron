# A PyPlug that passes its input through (Input -> NoOp -> Output), for Tests/gui/test_graph_par_reformat.py (found
# through NATRON_PLUGIN_PATH): created with a node selected, it is connected once the nodes inside it exist, with
# the PAR of its input, not before, with the project's.


def getPluginID():
    return "fr.natron.test.PassThrough"


def getLabel():
    return "NatronTestPassThrough"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    source = app.createNode("fr.inria.built-in.Input", 1, group)
    source.setScriptName("Source")
    noop = app.createNode("net.sf.openfx.NoOpPlugin", -1, group)
    noop.connectInput(0, source)
    output = app.createNode("fr.inria.built-in.Output", 1, group)
    output.connectInput(0, noop)
