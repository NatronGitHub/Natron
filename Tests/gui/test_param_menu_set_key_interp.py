# Functional test of the interpolation of the keyframes that the right-click menu of a parameter sets, as the user
# does: "Set Key" gives a new keyframe the parameter's interpolation, the one that the plug-in set
# (kOfxParamInterpType, net.natron.test.ParamInterpType from Tests/OfxTestPlugin: "linearDouble" is Linear), or
# Natron's (Constant on "plainInt", an integer parameter without the property); "Set Key (all dimensions)" keeps the
# interpolation of a dimension's keyframe at that time and gives the others the parameter's, and its undo gives that
# keyframe back (it removed it). "Set key on all parameters" (the menu of the panel's settings button) does the same on
# every animated param, and so does its undo.
import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
PLUGIN = "net.natron.test.ParamInterpType"
K = NatronEngine.Natron.KeyframeTypeEnum

require_plugin(PLUGIN)
node = app.createNode(PLUGIN)
check(node is not None, "createNode(%s) failed" % PLUGIN)
panel = node.getScriptName()
open_settings_panel(node)


def menu(param_name, item):
    """Right-click the first field of a parameter and choose item; fail if the menu has no such item."""
    NatronGuiTest.clearDialogLog()
    context_menu(param_field(param_name), item)
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["type"] == "menu" and log[0]["answer"] == item,
          "the menu of %s did not run %r: %r" % (param_name, item, log))


app.timelineSetTime(5)
wait_idle()
for name, expected in (("plainInt", K.eKeyframeTypeConstant), ("linearDouble", K.eKeyframeTypeLinear),
                       ("plainDouble", K.eKeyframeTypeSmooth)):
    menu(name, "Set Key")
    param = node.getParam(name)
    check(param.getNumKeys(0) == 1, "%s: Set Key gave %d keys" % (name, param.getNumKeys(0)))
    got = param.getInterpolationAtTime(5.0)
    check(got == expected, "%s: Set Key gave a %r keyframe, expected %r" % (name, got, expected))

# a 2D param with a keyframe in its first dimension, made Catmull-Rom: Set Key (all dimensions) keeps it
param = node.getParam("linearDouble2D")
param.setValueAtTime(1.5, 5, 0)
param.setInterpolationAtTime(5.0, K.eKeyframeTypeCatmullRom, 0)
wait_idle()
menu("linearDouble2D", "Set Key (all dimensions)")
got = (param.getInterpolationAtTime(5.0, 0), param.getInterpolationAtTime(5.0, 1))
check(got == (K.eKeyframeTypeCatmullRom, K.eKeyframeTypeLinear),
      "linearDouble2D: after Set Key (all dimensions), the keyframes are %r" % (got,))
check(param.getNumKeys(1) == 1,
      "linearDouble2D: Set Key (all dimensions) gave dimension 1 %d keys" % param.getNumKeys(1))

# its undo removes the keyframe that it added, and gives back the one that was there
undo(panel)
check(param.getNumKeys(1) == 0, "linearDouble2D: after the undo, dimension 1 has %d keys" % param.getNumKeys(1))
check(param.getNumKeys(0) == 1 and param.getInterpolationAtTime(5.0, 0) == K.eKeyframeTypeCatmullRom,
      "linearDouble2D: after the undo, dimension 0 has %d keys (%r)" % (param.getNumKeys(0),
                                                                        param.getInterpolationAtTime(5.0, 0)))
check(abs(param.getValueAtTime(5.0, 0) - 1.5) < 1e-9,
      "linearDouble2D: after the undo, %r" % param.getValueAtTime(5.0, 0))
redo(panel)
check(param.getNumKeys(1) == 1, "linearDouble2D: after the redo, dimension 1 has %d keys" % param.getNumKeys(1))
check(param.getInterpolationAtTime(5.0, 0) == K.eKeyframeTypeCatmullRom,
      "linearDouble2D: after the redo, dimension 0 is %r" % (param.getInterpolationAtTime(5.0, 0),))

# Set key on all parameters, at 8, where only dimension 0 of linearDouble2D has a keyframe (Catmull-Rom)
app.timelineSetTime(8)
param.setValueAtTime(2.5, 8, 0)
param.setInterpolationAtTime(8.0, K.eKeyframeTypeCatmullRom, 0)
wait_idle()
SINGLE = (("plainInt", K.eKeyframeTypeConstant), ("linearDouble", K.eKeyframeTypeLinear),
          ("plainDouble", K.eKeyframeTypeSmooth))
# the slot of the settings button's menu item
check(QtCore.QMetaObject.invokeMethod(settings_panel(node), "setKeyOnAllParameters"), "setKeyOnAllParameters() failed")
wait_idle()
for name, expected in SINGLE:
    p = node.getParam(name)
    check(p.getNumKeys(0) == 2, "%s: Set key on all parameters gave %d keys" % (name, p.getNumKeys(0)))
    got = p.getInterpolationAtTime(8.0)
    check(got == expected, "%s: Set key on all parameters gave a %r keyframe, expected %r" % (name, got, expected))
got = (param.getInterpolationAtTime(8.0, 0), param.getInterpolationAtTime(8.0, 1))
check(got == (K.eKeyframeTypeCatmullRom, K.eKeyframeTypeLinear),
      "linearDouble2D: after Set key on all parameters, the keyframes are %r" % (got,))
check(abs(param.getValueAtTime(8.0, 0) - 2.5) < 1e-9, "linearDouble2D: Set key on all parameters gave %r" %
      param.getValueAtTime(8.0, 0))

# its undo removes the keyframes that it added, and gives back the one that was there
undo(panel)
for name, expected in SINGLE:
    p = node.getParam(name)
    check(p.getNumKeys(0) == 1, "%s: after the undo of Set key on all parameters, %d keys" % (name, p.getNumKeys(0)))
check(param.getNumKeys(1) == 1, "linearDouble2D: after the undo, dimension 1 has %d keys" % param.getNumKeys(1))
check(param.getNumKeys(0) == 2 and param.getInterpolationAtTime(8.0, 0) == K.eKeyframeTypeCatmullRom,
      "linearDouble2D: after the undo, dimension 0 has %d keys (%r at 8)" % (param.getNumKeys(0),
                                                                            param.getInterpolationAtTime(8.0, 0)))
check(abs(param.getValueAtTime(8.0, 0) - 2.5) < 1e-9, "linearDouble2D: after the undo, %r at 8" %
      param.getValueAtTime(8.0, 0))
