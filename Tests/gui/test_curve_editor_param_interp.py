# Functional test of kOfxParamInterpType in the Curve Editor: a keyframe that a double click on the curve of a param
# adds gets the interpolation that the plug-in set on the param (net.natron.test.ParamInterpType, Tests/OfxTestPlugin:
# "linearDouble" is Linear), and Natron's default, Smooth, on a param without the property ("plainDouble").
import NatronGuiTest
from natrontest import *

import NatronEngine

CE = "curveEditor"  # the curve view of the Curve Editor, in curve coordinates (time, value)
TREE = "CurveEditorTree"
PLUGIN = "net.natron.test.ParamInterpType"
K = NatronEngine.Natron.KeyframeTypeEnum

require_plugin(PLUGIN)
node = app.createNode(PLUGIN)
check(node is not None, "createNode(%s) failed" % PLUGIN)
open_settings_panel(node)
show_tab("CurveEditor")

# keyframes of different values, so that the curves don't cross at the double click
for name, expected, keys in (("linearDouble", K.eKeyframeTypeLinear, ((10.0, 1.0), (30.0, 3.0))),
                             ("plainDouble", K.eKeyframeTypeSmooth, ((10.0, 5.0), (30.0, 9.0)))):
    param = node.getParam(name)
    for t, v in keys:
        param.setValueAtTime(v, t)
    wait_idle()
    click_tree_item(TREE, "%s/%s" % (node.getLabel(), param.getLabel()))
    NatronGuiTest.sendKey(CE, "A")  # frame all
    wait_idle()
    v20 = param.getValueAtTime(20)
    double_click(CE, 20, v20)
    wait_idle()
    times = [t for t, _ in key_frames(param)]
    check(times == [10.0, 20.0, 30.0], "%s: after a double click on the curve at 20, the keyframes are at %r" % (name, times))
    got = param.getInterpolationAtTime(20.0)
    check(got == expected, "%s: the keyframe added by a double click is %r, expected %r" % (name, got, expected))
