# A PyPlug for Tests/gui/headless_roto_pyplug_2_5.py (found through NATRON_PLUGIN_PATH): a RotoPaint node with a paint
# stroke, made by the script when the PyPlug is instantiated, also when a project loads.
import NatronEngine


def getPluginID():
    return "fr.natron.test.RotoPaintStroke"


def getLabel():
    return "NatronTestRotoPaintStroke"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    paint = app.createNode("fr.inria.built-in.RotoPaint", 1, group)
    paint.setScriptName("RotoPaint")
    roto = paint.getRotoContext()
    stroke = roto.createStroke(NatronEngine.Natron.RotoStrokeType.eRotoStrokeTypeSolid)
    stroke.setScriptName("Brush")
    roto.getBaseLayer().addItem(stroke)
    stroke.addStroke([(100, 100, 1, 0), (200, 120, 0.5, 0.04)])
