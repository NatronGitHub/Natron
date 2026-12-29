# Functional test of the interpolation of the keyframes that the right-click menu of a parameter sets, as the user
# does: "Set Key" gives a new keyframe the parameter's interpolation, the one that the plug-in set
# (kOfxParamInterpType, net.natron.test.ParamInterpType from Tests/OfxTestPlugin: "linearDouble" is Linear), or
# Natron's (Constant on "plainInt", an integer parameter without the property); "Set Key (all dimensions)" keeps the
# interpolation of a dimension's keyframe at that time and gives the others the parameter's.
import NatronEngine
import NatronGuiTest
from natrontest import *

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
check(param.getNumKeys(1) == 1, "linearDouble2D: Set Key (all dimensions) gave dimension 1 %d keys" % param.getNumKeys(1))
