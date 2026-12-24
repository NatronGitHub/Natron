# Regression test for https://github.com/NatronGitHub/Natron/issues/2720: the Curve Editor moves the keyframes of a
# Roto shape one at a time, and a keyframe that lands on another one replaces it (Bezier::moveKeyframes()).
# - A drag of the selected keyframes at 10 and 20 by 10 frames (the cross at the center of their box): its undo moved
#   the keyframe at 30 back to 20 before the one at 20 had gone back to 10, so the shape lost a keyframe and the points
#   of the other one.
# - A scale with the box of the selected keyframes: its undo applied the inverse transform, which doesn't give back the
#   times exactly, nor a keyframe that the scale put onto another one. The test puts an unselected keyframe exactly
#   where a first scale put a selected one (the scale ratio comes from the mouse positions, so a scale lands exactly on
#   a keyframe by chance only), then makes the same scale again.
# Each undo now gives the shape back its keyframes and its points at each keyframe exactly, and each redo the edited
# ones.
import NatronGuiTest
from natrontest import *

ROTO = "fr.inria.built-in.Roto"
CE = "curveEditor"  # the curves, in curve coordinates (time, value); a shape's curve has the index of the keyframe
TREE = "CurveEditorTree"

require_plugin("net.sf.openfx.RotoPlugin")

roto = app.createNode(ROTO)
shape = roto.getRotoContext().createRectangle(100., 100., 50., 10)
check(shape is not None, "createRectangle() failed")
n_points = shape.getNumControlPoints()
for t, dx in ((20, 30.), (40, 70.)):
    for i in range(n_points):
        x, y, lx, ly, rx, ry = shape.getControlPointPosition(i, 10)
        shape.setPointAtIndex(i, t, x + dx, y, lx + dx, ly, rx + dx, ry)


def keys():
    return sorted(shape.getKeyframes())


def state():
    """The keyframes of the shape, with its points at each of them."""
    return [(t, [tuple(shape.getControlPointPosition(i, t)) for i in range(n_points)]) for t in keys()]


check(keys() == [10.0, 20.0, 40.0], "the keyframes of the shape are %r" % (keys(),))
original = state()
open_settings_panel(roto)
show_tab("CurveEditor")
click_tree_item(TREE, "%s/%s" % (roto.getLabel(), shape.getLabel()))
NatronGuiTest.sendKey(CE, "A")
wait_idle()


def select_10_and_20():
    click(CE, 30, 0.3)  # the background, under the curve: nothing selected
    NatronGuiTest.drag(CE, 5, -0.4, 25, 1.4, steps=10)  # (10, 0) and (20, 1)
    wait_idle()


def check_undo_redo(what, edited, before=None):
    before = original if before is None else before
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(state() == before,
          "the undo of %s left the keyframes %r and points %r, not %r" % (what, keys(), state(), before))
    redo(CE)
    check(state() == edited, "the redo of %s left the keyframes %r, not %r" % (what, keys(), [t for t, _ in edited]))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(state() == before, "the second undo of %s left the keyframes %r" % (what, keys()))


# the drag by 10 frames: the keyframes at 10 and 20, with their points, go to 20 and 30
select_10_and_20()
n = undo_index(CE)
NatronGuiTest.drag(CE, 15, 0.5, 25, 0.5, steps=10)
wait_idle()
check(undo_index(CE) == n + 1, "the drag is not one undo command: %r" % (NatronGuiTest.getUndoStack(CE),))
moved = state()
check([t for t, _ in moved] == [20.0, 30.0, 40.0], "the drag by 10 left the keyframes %r" % (keys(),))
check(moved[0][1] == original[0][1] and moved[1][1] == original[1][1],
      "the drag did not move the points with the keyframes")
check_undo_redo("the drag", moved)


def scale_10_and_20():
    """The scale by 2 around the center of the box (the middle-right handle from 20 to 25): 10 and 20 go to 5 and 25."""
    select_10_and_20()
    n = undo_index(CE)
    NatronGuiTest.drag(CE, 20, 0.5, 25, 0.5, steps=10)
    wait_idle()
    check(undo_index(CE) == n + 1, "the scale is not one undo command: %r" % (NatronGuiTest.getUndoStack(CE),))


scale_10_and_20()
scaled = state()
check(len(scaled) == 3 and scaled != original and scaled[2] == original[2],
      "the scale left the keyframes %r" % (keys(),))
check_undo_redo("the scale", scaled)

# the same scale onto an unselected keyframe, at the time where it put the keyframe at 20: the scale replaces it, and
# the undo gives it back with its points
landing = scaled[1][0]
for i in range(n_points):
    x, y, lx, ly, rx, ry = shape.getControlPointPosition(i, 10)
    shape.setPointAtIndex(i, landing, x + 50., y, lx + 50., ly, rx + 50., ry)
wait_idle()
with_key = state()
check([t for t, _ in with_key] == [10.0, 20.0, landing, 40.0], "the keyframes of the shape are %r" % (keys(),))
scale_10_and_20()
landed = state()
check([t for t, _ in landed] == [t for t, _ in scaled] and landed[1][1] == original[1][1],
      "the scale did not put the keyframe at 20 onto the one at %r: keyframes %r" % (landing, keys()))
check_undo_redo("the scale onto an unselected keyframe", landed, with_key)
