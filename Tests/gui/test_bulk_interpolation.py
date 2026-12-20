# Functional test of the commands that set the interpolation of many keyframes at once: the Interpolation menu of
# the right-click menu of a parameter, and the interpolation keys of the Curve Editor and of the Dope Sheet. Each one
# refreshes the derivatives of the keyframes once and reports one change of the parameter, not one per keyframe (a
# run of Cubic keyframes was solved again at each one), and gives the keyframes that setting the interpolation of each
# keyframe gives. A selection of the keyframes in the Curve Editor is updated once after such a command, and after a
# bracket of changes from Python, not once per keyframe, and holds the keyframes as they are after it. The times are
# printed, not checked: the counts of changes are what the test checks.
import math
import time

import __main__
import NatronEngine
import NatronGuiTest
from natrontest import *

K = NatronEngine.Natron.KeyframeTypeEnum
N = 1500

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
par = gen.getParam("par")
# the reference, set one by one from Python
ref = gen.createDoubleParam("natronTestRef", "Reference")
gen.refreshUserParamsGUI()


def set_keys(param):
    with param.curvesChanges():
        for t in range(1, N + 1):
            param.setValueAtTime(math.sin(t * 0.37), t)
            param.setInterpolationAtTime(t, K.eKeyframeTypeSmooth)


def keys(param):
    return [(param.getValueAtTime(t), param.getDerivativeAtTime(t), param.getInterpolationAtTime(t))
            for t in range(1, N + 1)]


def set_ref(interp):
    for t in range(1, N + 1):
        ref.setInterpolationAtTime(t, interp)


calls = []


def onParamChanged(thisParam, thisNode, thisGroup, app, userEdited):
    if thisParam.getScriptName() == "par":
        calls.append(userEdited)


set_keys(par)
set_keys(ref)
smooth = keys(par)
check(smooth == keys(ref), "the keyframes of par and ref differ before the edits")
__main__.natronTestOnParamChanged = onParamChanged
gen.getParam("onParamChanged").set("natronTestOnParamChanged")
open_settings_panel(gen)


def check_edit(what, edit, interp, changes=1):
    del calls[:]
    start = time.time()
    edit()
    wait_idle()
    print("%s: %d keyframes in %.3f s" % (what, N, time.time() - start))
    set_ref(interp)
    check([k[2] for k in keys(par)] == [interp] * N, "%s didn't set the interpolation of every keyframe" % what)
    check(keys(par) == keys(ref), "%s: the keyframes differ from those set one by one" % what)
    check(len(calls) == changes, "%s: %d changes of par, expected %d" % (what, len(calls), changes))


def select_in_dope_sheet():
    # a click on the row of par in the tree selects its keyframes
    show_tab("DopeSheetEditor")
    click_tree_item("DopeSheetHierarchy", "%s/%s" % (gen.getLabel(), par.getLabel()))
    wait_idle()


def set_interpolations(interp):
    with par.curvesChanges():
        for t in range(1, N + 1):
            par.setInterpolationAtTime(t, interp)


# the right-click menu of the parameter: Interpolation > Cubic, on all its keyframes
check_edit("Interpolation > Cubic in the right-click menu of par",
           lambda: context_menu(param_field("par"), "Interpolation/Cubic"), K.eKeyframeTypeCubic)

# the Dope Sheet, without a selection in the Curve Editor: L (Linear)
select_in_dope_sheet()
check_edit("L in the Dope Sheet, nothing selected in the Curve Editor",
           lambda: NatronGuiTest.sendKey("dopeSheetEditor", "L"), K.eKeyframeTypeLinear)

# the Curve Editor: select all the keyframes of par (Ctrl+A), then C (Cubic) and L (Linear), and undo L
show_tab("CurveEditor")
click_tree_item("CurveEditorTree", "%s/%s" % (gen.getLabel(), par.getLabel()))
NatronGuiTest.sendKey("curveEditor", "A")  # frame all
NatronGuiTest.sendKey("curveEditor", "Ctrl+A")
wait_idle()
check_edit("C in the Curve Editor", lambda: NatronGuiTest.sendKey("curveEditor", "C"), K.eKeyframeTypeCubic)
check_edit("L in the Curve Editor", lambda: NatronGuiTest.sendKey("curveEditor", "L"), K.eKeyframeTypeLinear)
check_edit("undoing L in the Curve Editor", lambda: NatronGuiTest.sendKey("curveEditor", "Ctrl+Z"),
           K.eKeyframeTypeCubic)

# the Dope Sheet, with the keyframes of par selected in the Curve Editor: L (Linear)
select_in_dope_sheet()
check_edit("L in the Dope Sheet, the keyframes selected in the Curve Editor",
           lambda: NatronGuiTest.sendKey("dopeSheetEditor", "L"), K.eKeyframeTypeLinear)

# Python, in a bracket, with the keyframes of par selected in the Curve Editor: Smooth
show_tab("CurveEditor")
wait_idle()
check_edit("Smooth from Python in curvesChanges(), the keyframes selected in the Curve Editor",
           lambda: set_interpolations(K.eKeyframeTypeSmooth), K.eKeyframeTypeSmooth)

# The selection of the Curve Editor holds the keyframes as Python left them: L then undo, which restores the
# interpolation that the selection holds, gives Smooth back
check_edit("L in the Curve Editor after Python", lambda: NatronGuiTest.sendKey("curveEditor", "L"),
           K.eKeyframeTypeLinear)
check_edit("undoing L in the Curve Editor after Python", lambda: NatronGuiTest.sendKey("curveEditor", "Ctrl+Z"),
           K.eKeyframeTypeSmooth)

gen.getParam("onParamChanged").set("")
del __main__.natronTestOnParamChanged
