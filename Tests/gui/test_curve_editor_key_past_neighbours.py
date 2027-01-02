# Regression test: a selected keyframe of the Curve Editor moved before the first keyframe (or past the last one) has
# no previous (next) keyframe any more. The selection kept the old one, now on the other side of it: the handles of
# its tangents were computed from that stale neighbour, which a build with assertions aborted on
# (CurveWidgetPrivate::refreshKeyTangents(), "leftTanXWidgetDiffMax >= 0"). The keyframe is moved by a time typed in
# its fields, then the move is undone; its tangent handles are on each side of it.
import NatronGuiTest
from natrontest import *

CE = "curveEditor"  # the curve view of the Curve Editor, in curve coordinates (time, value)
TREE = "CurveEditorTree"

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
par = gen.getParam("par")
KEYS = [(10.0, 1.0), (20.0, 3.0), (30.0, 1.0)]
for t, v in KEYS:
    par.setValueAtTime(v, t)
open_settings_panel(gen)
show_tab("CurveEditor")
give_room(find_widget("CurveEditorCurves"))  # room for the keyframes and their texts on a small screen
click_tree_item(TREE, "%s/%s" % (gen.getLabel(), par.getLabel()))
NatronGuiTest.sendKey(CE, "A")
wait_idle()


def check_tangents(t, what):
    sel = NatronGuiTest.getCurveEditorSelection()
    check(len(sel) == 1 and sel[0]["time"] == t, "%s: the selection is %r" % (what, sel))
    left, right = sel[0]["leftTangent"][0], sel[0]["rightTangent"][0]
    check(left < t < right, "%s: the tangent handles of the keyframe at %g are at %g and %g" % (what, t, left, right))


for new_time, expected in ((5.0, [(5.0, 3.0), (10.0, 1.0), (30.0, 1.0)]),
                           (35.0, [(10.0, 1.0), (30.0, 1.0), (35.0, 3.0)])):
    click(CE, 20, 3.0)  # selects the keyframe at 20
    wait_idle()
    answer, shown = keyframe_fields_answer([(0, "%g" % new_time)], "Return")
    open_keyframe_fields(CE, 20, 3.0, answer)
    wait_idle()
    got = key_frames(par)
    check(got == expected, "after typing %g in the time field, the keyframes are %r, expected %r"
          % (new_time, got, expected))
    check_tangents(new_time, "moved to %g" % new_time)
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == KEYS, "after the undo, the keyframes are %r, expected %r" % (key_frames(par), KEYS))
    check_tangents(20.0, "moved back to 20")
