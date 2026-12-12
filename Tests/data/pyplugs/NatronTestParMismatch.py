# A PyPlug whose createInstance() connects a Merge to inputs with different pixel aspect ratios, for
# Tests/gui/headless_connect_par_reformat.py (found through NATRON_PLUGIN_PATH): Effect.connectInput() connects them
# as saved, with a warning, while a PyPlug is created, instead of raising ValueError.


def getPluginID():
    return "fr.natron.test.ParMismatch"


def getLabel():
    return "NatronTestParMismatch"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def set_option(param, option):
    options = list(param.getOptions())
    param.set(options.index(option))


def createInstance(app, group):
    rect = app.createNode("net.sf.openfx.Rectangle", -1, group)
    rect.setScriptName("Rect")
    anamorphic = app.createNode("net.sf.openfx.Reformat", -1, group)
    anamorphic.setScriptName("Anamorphic")
    set_option(anamorphic.getParam("reformatType"), "box")
    set_option(anamorphic.getParam("resize"), "distort")
    anamorphic.getParam("boxSize").set(960, 1080)
    anamorphic.getParam("boxPar").set(2.)
    anamorphic.getParam("boxFixed").set(True)
    anamorphic.connectInput(0, rect)
    merge = app.createNode("net.sf.openfx.MergePlugin", -1, group)
    merge.setScriptName("Merge")
    merge.connectInput(0, rect)  # B
    merge.connectInput(1, anamorphic)  # A
    output = group.getNode("Output1")
    if output is None:
        output = app.createNode("fr.inria.built-in.Output", 1, group)
    output.connectInput(0, merge)
