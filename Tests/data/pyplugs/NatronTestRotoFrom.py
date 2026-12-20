# A PyPlug for Tests/gui/headless_roto_pyplug_2_5.py and Tests/gui/test_roto_pyplug_base_layer_removed.py (found
# through NATRON_PLUGIN_PATH): a Roto node with a feathered square whose operator is "from", made by the script when the
# PyPlug is instantiated, also when a project loads.


def getPluginID():
    return "fr.natron.test.RotoFrom"


def getLabel():
    return "NatronTestRotoFrom"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    roto = app.createNode("fr.inria.built-in.Roto", 1, group)
    roto.setScriptName("Roto")
    bezier = roto.getRotoContext().createBezier(100., 100., 1)
    for x, y in ((300., 100.), (300., 300.), (100., 300.)):
        bezier.addControlPoint(x, y)
    bezier.setCurveFinished(True)
    bezier.setScriptName("Square")
    bezier.getFeatherDistanceParam().set(10.)
    operator = bezier.getCompositingOperatorParam()
    operator.set(list(operator.getOptions()).index("from"))
