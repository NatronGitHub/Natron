# The undo of a tangent drag and of a feather-bar drag at a frame where the Roto shape has no keyframe (#2713): with
# auto-keying (on by default), the drag adds a keyframe to every point of the shape there; its undo (Ctrl+Z) gives the
# shape back its points, tangents and feather points, and removes that keyframe; its redo puts the drag and the keyframe
# back. The point, transform, Add Points and Smooth Points edits are in test_roto_shape_keyframes.py.
import NatronGuiTest
from natrontest import *

ROTO = "fr.inria.built-in.Roto"
require_plugin(GENERATOR)
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTO)
roto.connectInput(0, gen)
viewer.connectInput(0, roto)
open_settings_panel(roto)
give_viewer_room()  # room for the image and the overlays on a small screen
fit_viewer()
v = app.getViewer("Viewer1")
context = roto.getRotoContext()
cx, cy = rod_center(gen)
zoom = v.getZoom()
# the pen events are at whole screen pixels (see test_roto_shapes.py)
TOL = max(2.0, 2.5 / zoom)


def seek(frame):
    v.seek(frame)
    wait_idle()
    check(app.timelineGetTime() == frame, "seek(%d): the current frame is %d" % (frame, app.timelineGetTime()))


def keys(curve):
    return sorted(curve.getKeyframes())


def shape_state(curve, frame):
    """The points of curve at frame: each control point and its tangents, then each feather point and its tangents."""
    n = curve.getNumControlPoints()
    return ([tuple(curve.getControlPointPosition(i, frame)) for i in range(n)] +
            [tuple(curve.getFeatherPointPosition(i, frame)) for i in range(n)])


def check_state(got, expected, tol, what):
    check(len(got) == len(expected), "%s: %d points, expected %d" % (what, len(got), len(expected)))
    for i, (g, e) in enumerate(zip(got, expected)):
        for j, (a, b) in enumerate(zip(g, e)):
            check_close(a, b, tol, "%s: point %d, coordinate %d" % (what, i, j))


def press_drag(x0, y0, x1, y1):
    """A press at (x0, y0), a drag to (x1, y1) and the release, the pointer moved to (x0, y0) first."""
    NatronGuiTest.penEvent("Viewer1", "move", x0, y0, "none")
    wait_idle()
    NatronGuiTest.drag("Viewer1", x0, y0, x1, y1, steps=6)
    wait_idle()


# an ellipse of 200 canvas units around the centre at frame 1, its only keyframe: its right point is on the x axis,
# with vertical tangents, and its feather bar is along the x axis
seek(1)
select_roto_tool("V", "Ellipse Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "the Ellipse drag made %d items" % len(roto_items(context)))
ellipse = roto_items(context)[0]
check(keys(ellipse) == [1.0], "the keyframes of the new ellipse: %r" % keys(ellipse))
right = max(range(ellipse.getNumControlPoints()), key=lambda i: control_points(ellipse)[i][0])
at1 = shape_state(ellipse, 1)

# at frame 11, a click selects the right point (no keyframe), then a drag of its right tangent handle 40 canvas units
# further along the tangent lengthens it, and adds a keyframe to the shape
seek(11)
x, y, lx, ly, rx, ry = ellipse.getControlPointPosition(right, 11)
check(abs(rx - x) < 1e-6 and abs(ry - y) > 4 * TOL,
      "the right tangent of the right point is not vertical, or too short: %r" % ((x, y, rx, ry),))
click("Viewer1", x, y)
check(keys(ellipse) == [1.0], "the click on the right point at frame 11: the keyframes are %r" % keys(ellipse))
before = shape_state(ellipse, 11)
D = 40.0 if ry > y else -40.0
press_drag(rx, ry, rx, ry + D)
after = shape_state(ellipse, 11)
print("the tangent drag at frame 11: right tangent (%g, %g) -> (%g, %g), keyframes %r"
      % (rx, ry, after[right][4], after[right][5], keys(ellipse)))
check(keys(ellipse) == [1.0, 11.0], "the keyframes after the tangent drag at frame 11: %r" % keys(ellipse))
check_close(after[right][4], rx, TOL, "the right tangent x after the drag")
check_close(after[right][5], ry + D, TOL, "the right tangent y after the drag")
check_state(shape_state(ellipse, 1), at1, 1e-6, "frame 1 after the tangent drag at frame 11")
undo("Viewer1")
check(keys(ellipse) == [1.0], "undo of the tangent drag at frame 11: the keyframes are %r" % keys(ellipse))
check_state(shape_state(ellipse, 11), before, 1e-6, "frame 11 after the undo of the tangent drag")
check_state(shape_state(ellipse, 1), at1, 1e-6, "frame 1 after the undo of the tangent drag")
redo("Viewer1")
check(keys(ellipse) == [1.0, 11.0], "redo of the tangent drag at frame 11: the keyframes are %r" % keys(ellipse))
check_state(shape_state(ellipse, 11), after, 1e-6, "frame 11 after the redo of the tangent drag")
check_state(shape_state(ellipse, 1), at1, 1e-6, "frame 1 after the redo of the tangent drag")

# at frame 21, a drag of the feather bar of the right point (from 12 screen pixels out of its feather point, beyond
# the curve's tolerance, on the bar) 20 canvas units out moves its feather point, and adds a keyframe to the shape
seek(21)
before = shape_state(ellipse, 21)
at11 = shape_state(ellipse, 11)
x, y = before[right][:2]
fx, fy = ellipse.getFeatherPointPosition(right, 21)[:2]
check(abs(fx - x) < 1e-6 and abs(fy - y) < 1e-6, "the feather point of the right point is not on it: %r"
      % ((x, y, fx, fy),))
start = fx + 12.0 / zoom
press_drag(start, fy, start + 20.0, fy)
after = shape_state(ellipse, 21)
n = ellipse.getNumControlPoints()
print("the feather-bar drag at frame 21: feather point (%g, %g) -> (%g, %g), keyframes %r"
      % (fx, fy, after[n + right][0], after[n + right][1], keys(ellipse)))
check(keys(ellipse) == [1.0, 11.0, 21.0], "the keyframes after the feather-bar drag at frame 21: %r" % keys(ellipse))
check_close(after[n + right][0] - x, 20.0, TOL, "the feather point after the drag of its bar, x")
check_close(after[n + right][1] - y, 0.0, TOL, "the feather point after the drag of its bar, y")
check_state(after[:n], before[:n], 1e-6, "the control points after the feather-bar drag")
check_state(shape_state(ellipse, 11), at11, 1e-6, "frame 11 after the feather-bar drag at frame 21")
undo("Viewer1")
check(keys(ellipse) == [1.0, 11.0], "undo of the feather-bar drag at frame 21: the keyframes are %r" % keys(ellipse))
check_state(shape_state(ellipse, 21), before, 1e-6, "frame 21 after the undo of the feather-bar drag")
check_state(shape_state(ellipse, 11), at11, 1e-6, "frame 11 after the undo of the feather-bar drag")
redo("Viewer1")
check(keys(ellipse) == [1.0, 11.0, 21.0], "redo of the feather-bar drag at frame 21: the keyframes are %r"
      % keys(ellipse))
check_state(shape_state(ellipse, 21), after, 1e-6, "frame 21 after the redo of the feather-bar drag")
check_state(shape_state(ellipse, 11), at11, 1e-6, "frame 11 after the redo of the feather-bar drag")
