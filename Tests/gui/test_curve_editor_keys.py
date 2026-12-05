# Functional test of the Curve Editor keyframes (#2316, https://github.com/NatronGitHub/Natron/issues/2316):
# the tree shows the animated parameters of a node whose settings panel is open, a click on a row shows
# its curve and "A" frames it; a click selects a keyframe and a drag moves it in time or in value (one undo
# step per drag); a box selection and Backspace delete keyframes, as do Ctrl+A and Backspace; a double click
# and a Ctrl+Alt click on the curve add a keyframe. Each edit is undone (Ctrl+Z) and redone.
import NatronGuiTest
from natrontest import *

CE = "curveEditor"  # the curve view of the Curve Editor, in curve coordinates (time, value)
TREE = "CurveEditorTree"

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
par = gen.getParam("par")  # "par" stays positive: it is the pixel aspect ratio of the output
KEYS = [(10.0, 1.0), (20.0, 3.0), (30.0, 1.0)]
for t, v in KEYS:
    par.setValueAtTime(v, t)

open_settings_panel(gen)
show_tab("CurveEditor")
row = "%s/%s" % (gen.getLabel(), par.getLabel())
click_tree_item(TREE, row)
# "fps" is not animated: it has no row
try:
    NatronGuiTest.getTreeItemPosition(TREE, "%s/%s" % (gen.getLabel(), gen.getParam("fps").getLabel()))
    raise AssertionError("the parameter fps is not animated, but it has a row in the Curve Editor")
except ValueError:
    pass

NatronGuiTest.sendKey(CE, "A")  # frame all
wait_idle()
for t, v in KEYS:
    check(is_visible_in(CE, t, v), "after Frame All (A), the keyframe (%g, %g) is not in the view" % (t, v))

# the value of one pixel, for the tolerance of the drags (a mouse event has integer coordinates)
_, y0, _, _ = NatronGuiTest.getWidgetPosition(CE, 20, 0.0)
_, y1, _, _ = NatronGuiTest.getWidgetPosition(CE, 20, 1.0)
tol = 2.0 / abs(y1 - y0)


def check_keys(expected, what):
    got = key_frames(par)
    ok = len(got) == len(expected) and all(
        gt == et and abs(gv - ev) <= tol for (gt, gv), (et, ev) in zip(got, expected))
    check(ok, "%s: the keyframes are %r, expected %r" % (what, got, expected))


def check_undo(expected, what):
    n = undo_index(CE)
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(undo_index(CE) == n - 1, "%s: Ctrl+Z did not undo one command of the Curve Editor" % what)
    check_keys(expected, "after undoing " + what)


def check_redo(expected, what):
    n = undo_index(CE)
    redo(CE)
    check(undo_index(CE) == n + 1, "%s: %s did not redo one command of the Curve Editor" % (what, redo_shortcut()))
    check_keys(expected, "after redoing " + what)


check_keys(KEYS, "initial")
n0 = undo_index(CE)

# a click selects the keyframe at 20 without changing it
click(CE, 20, 3.0)
wait_idle()
check_keys(KEYS, "after a click on a keyframe")
check(undo_index(CE) == n0, "a click on a keyframe made an undo command")

# drag it in time (the keyframes of a parameter stay on integer frames), then in value
NatronGuiTest.drag(CE, 20, 3.0, 25, 3.0, steps=10)
wait_idle()
moved_t = [(10.0, 1.0), (25.0, 3.0), (30.0, 1.0)]
check_keys(moved_t, "after dragging the keyframe at 20 to 25")
check(undo_index(CE) == n0 + 1, "one drag is one undo command: %r" % NatronGuiTest.getUndoStack(CE))
NatronGuiTest.drag(CE, 25, 3.0, 25, 2.0, steps=10)
wait_idle()
moved_v = [(10.0, 1.0), (25.0, 2.0), (30.0, 1.0)]
check_keys(moved_v, "after dragging the keyframe at 25 down to 2")
check(undo_index(CE) == n0 + 2, "two drags are two undo commands: %r" % NatronGuiTest.getUndoStack(CE))
check_undo(moved_t, "the drag in value")
check_undo(KEYS, "the drag in time")
check_redo(moved_t, "the drag in time")
check_undo(KEYS, "the drag in time")

# a box selection around the keyframes at 10 and 20, from the background, then Backspace
NatronGuiTest.drag(CE, 5, 0.2, 22, 3.6, steps=10)
wait_idle()
check_keys(KEYS, "after a box selection")
sel = NatronGuiTest.getCurveEditorSelection()
check(sorted(k["time"] for k in sel) == [10.0, 20.0], "the box selection is %r" % (sel,))

# the box of the selected keyframes: its centre cross moves them, its middle-right handle scales them in time
NatronGuiTest.drag(CE, 15, 2.0, 18, 2.0, steps=6)
wait_idle()
check_keys([(13.0, 1.0), (23.0, 3.0), (30.0, 1.0)], "after dragging the centre of the selection box by 3")
check_undo(KEYS, "the drag of the selection box")
check_redo([(13.0, 1.0), (23.0, 3.0), (30.0, 1.0)], "the drag of the selection box")
check_undo(KEYS, "the drag of the selection box")
NatronGuiTest.drag(CE, 20, 2.0, 25, 2.0, steps=10)
wait_idle()
# the handle scales the selection about its centre (15); the times are not rounded to frames
scaled = key_frames(par)
check(len(scaled) == 3 and abs(scaled[1][0] - 25) < 0.5 and abs(scaled[0][0] + scaled[1][0] - 30) < 0.5
      and scaled[2] == (30.0, 1.0), "after dragging the right of the selection box from 20 to 25: %r" % (scaled,))
# (decided for #2326: a scaled keyframe keeps its fractional time, an added or moved one goes on a frame)
check(scaled[0][0] != round(scaled[0][0]), "the scaled keyframe was rounded to a frame: %r" % (scaled,))
check_undo(KEYS, "the scale of the selection box")
check_redo(scaled, "the scale of the selection box")
check_undo(KEYS, "the scale of the selection box")
sel = NatronGuiTest.getCurveEditorSelection()
check(sorted(k["time"] for k in sel) == [10.0, 20.0], "after the undos (exact), the selection is %r" % (sel,))

NatronGuiTest.sendKey(CE, "Backspace")
wait_idle()
check_keys([(30.0, 1.0)], "after deleting the box selection")
check_undo(KEYS, "deleting the box selection")
check_redo([(30.0, 1.0)], "deleting the box selection")
check_undo(KEYS, "deleting the box selection")

# Ctrl+A selects all the keyframes of the shown curves
NatronGuiTest.sendKey(CE, "Ctrl+A")
NatronGuiTest.sendKey(CE, "Backspace")
wait_idle()
check(not par.getIsAnimated(), "Ctrl+A and Backspace left keyframes: %r" % key_frames(par))
check_undo(KEYS, "deleting all the keyframes")

# a double click on the curve, away from the keyframes, adds a keyframe there, on the curve
v15 = par.getValueAtTime(15)
double_click(CE, 15, v15)
wait_idle()
added = sorted(KEYS + [(15.0, v15)])
check_keys(added, "after a double click on the curve at 15")
check_undo(KEYS, "the keyframe added by a double click")

# so does a Ctrl+Alt click (Cmd+Alt on macOS)
v25 = par.getValueAtTime(25)
click(CE, 25, v25, modifiers="Ctrl+Alt")
wait_idle()
check_keys(sorted(KEYS + [(25.0, v25)]), "after a Ctrl+Alt click on the curve at 25")
check_undo(KEYS, "the keyframe added by a Ctrl+Alt click")
