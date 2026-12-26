# A PyPlug for Tests/gui/headless_pyplug_inner_values.py (found through NATRON_PLUGIN_PATH).
# A "gain" parameter whose expression follows the PyPlug's "amount" parameter; a Roto node with a
# feathered square, and whose opacity parameter follows "amount"; a Merge node, with a parameter
# that is not at its default value and an expression; a Group with a Roto node inside it, whose
# opacity is an alias of the PyPlug's "subOpacity" parameter; a Tracker with a track.


def getPluginID():
    return "fr.natron.test.InnerValues"


def getLabel():
    return "NatronTestInnerValues"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    amount = group.createDoubleParam("amount", "Amount")
    amount.setDefaultValue(0.5)
    amount.restoreDefaultValue()
    sub_opacity = group.createDoubleParam("subOpacity", "Sub Opacity")
    sub_opacity.setDefaultValue(1.)
    sub_opacity.restoreDefaultValue()
    gain = group.createDoubleParam("gain", "Gain")
    gain.setExpression("thisNode.amount.get() * 2", False)
    group.refreshUserParamsGUI()

    roto = app.createNode("fr.inria.built-in.Roto", 1, group)
    roto.setScriptName("Roto")
    bezier = roto.getRotoContext().createBezier(100., 100., 1)
    for x, y in ((300., 100.), (300., 300.), (100., 300.)):
        bezier.addControlPoint(x, y)
    bezier.setCurveFinished(True)
    bezier.setScriptName("Square")
    bezier.getFeatherDistanceParam().set(10.)
    # a script that is not a PyPlug exported by Natron 2.6 sets the shape that it just made through the node, as in
    # Natron 2.5, which selected the new shape (see Roto.createBezier())
    roto.getParam("opacity").setExpression("thisGroup.amount.get()", False)

    other = app.createNode("net.sf.openfx.MergePlugin", -1, group)
    other.setScriptName("Other")
    other.getParam("maskInvert").set(True)
    other.getParam("mix").setExpression("thisGroup.amount.get()", False)

    sub = app.createNode("fr.inria.built-in.Group", 1, group)
    sub.setScriptName("Sub")
    sub_roto = app.createNode("fr.inria.built-in.Roto", 1, sub)
    sub_roto.setScriptName("SubRoto")
    group.getParam("subOpacity").setAsAlias(sub_roto.getParam("opacity"))

    tracker = app.createNode("fr.inria.built-in.Tracker", 1, group)
    tracker.setScriptName("Tracker")
    track = tracker.getTrackerContext().createTrack(False)
    track.setScriptName("corner")
    track.getParam("centerPoint").setValue(10., 0)
    track.getParam("centerPoint").setValue(20., 1)

    output = app.createNode("fr.inria.built-in.Output", 1, group)
    output.connectInput(0, roto)
