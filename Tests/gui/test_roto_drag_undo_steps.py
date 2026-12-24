# Two drags of the same point of a Roto shape, or of the same feather bar, are two undo steps: the commands of a drag
# merged with those of the previous drag of the same points, so that Ctrl+Z undid both drags at once. So are a drag
# and the nudges that follow it, and two clicks with Cusp Points on the same point; the nudges that follow each other
# are still one step.
import math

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
fit_viewer()
context = roto.getRotoContext()
cx, cy = rod_center(gen)
zoom = app.getViewer("Viewer1").getZoom()
# the pen events are at whole screen pixels (see test_roto_shapes.py)
TOL = max(2.0, 2.5 / zoom)


def press_drag(x0, y0, x1, y1):
    """A press at (x0, y0), a drag to (x1, y1) and the release, the pointer moved to (x0, y0) first."""
    NatronGuiTest.penEvent("Viewer1", "move", x0, y0, "none")
    wait_idle()
    NatronGuiTest.drag("Viewer1", x0, y0, x1, y1, steps=6)
    wait_idle()


def right_point():
    """The x of the right point of the ellipse, and how far its feather point is out of it, at frame 1."""
    x, y = ellipse.getControlPointPosition(right, 1)[:2]
    fx = ellipse.getFeatherPointPosition(right, 1)[0]
    return x, fx - x


# an ellipse of 200 canvas units around the centre: its right point is on the x axis, its feather bar along it
select_roto_tool("V", "Ellipse Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "the Ellipse drag made %d items" % len(roto_items(context)))
ellipse = roto_items(context)[0]
right = max(range(ellipse.getNumControlPoints()), key=lambda i: control_points(ellipse)[i][0])
x0, y0 = control_points(ellipse)[right]

# two drags of the feather bar of the right point, 20 canvas units out each, from 12 screen pixels out of its feather
# point (beyond the curve's tolerance, on the bar): the feather point is 40 out; one undo takes it back to 20, not 0
for i in range(2):
    start = x0 + 20.0 * i + 12.0 / zoom
    press_drag(start, y0, start + 20.0, y0)
check_close(right_point()[1], 40.0, TOL, "the feather point after two drags of its bar")
undo("Viewer1")
check_close(right_point()[1], 20.0, TOL, "the feather point after one undo of two drags of its bar")
undo("Viewer1")
check_close(right_point()[1], 0.0, TOL, "the feather point after two undos of two drags of its bar")
redo("Viewer1")
redo("Viewer1")
check_close(right_point()[1], 40.0, TOL, "the feather point after two redos")

# two drags of the right point itself, 30 canvas units to the right each: one undo takes it back to the first drag
for i in range(2):
    press_drag(x0 + 30.0 * i, y0, x0 + 30.0 * (i + 1), y0)
check_close(right_point()[0], x0 + 60.0, TOL, "the right point after two drags")
undo("Viewer1")
check_close(right_point()[0], x0 + 30.0, TOL, "the right point after one undo of two drags")
undo("Viewer1")
check_close(right_point()[0], x0, TOL, "the right point after two undos of two drags")

# a drag of the right point, 30 canvas units to the right, then ten nudges to the right (the Nudge Right action, keypad
# 6): one undo takes back the nudges, all ten, and leaves the drag
press_drag(x0, y0, x0 + 30.0, y0)
check_close(right_point()[0], x0 + 30.0, TOL, "the right point after a drag")
check(10.0 / zoom > 2 * TOL, "ten nudges of a screen pixel (%g) are within the tolerance (%g)" % (10.0 / zoom, TOL))
nudge = roto.getParam("nudgeRightAction")
check(nudge is not None, "no nudgeRightAction parameter")
for _ in range(10):
    nudge.trigger()
wait_idle()
check_close(right_point()[0], x0 + 30.0 + 10.0 / zoom, TOL, "the right point after ten nudges of a screen pixel")
undo("Viewer1")
check_close(right_point()[0], x0 + 30.0, TOL, "the right point after one undo of the nudges")
undo("Viewer1")
check_close(right_point()[0], x0, TOL, "the right point after the undo of the drag")


# a second ellipse around the first one, large enough that the tangents of its right point stay longer than 25 screen
# pixels (shorter, a click with Cusp Points removes them) after two clicks with Cusp Points
H = max(150.0, 90.0 / zoom)
select_roto_tool("V", "Ellipse Tool")
NatronGuiTest.drag("Viewer1", cx - H, cy - H, cx + H, cy + H, steps=6)
wait_idle()
check(len(roto_items(context)) == 2, "%d items after the second Ellipse drag" % len(roto_items(context)))
big = [item for item in roto_items(context) if item.getScriptName() != ellipse.getScriptName()][0]
big_right = max(range(big.getNumControlPoints()), key=lambda i: control_points(big)[i][0])
bx, by = control_points(big)[big_right]


def tangent_length():
    """The length of the right tangent of the right point of the second ellipse, at frame 1."""
    x, y, lx, ly, rx, ry = big.getControlPointPosition(big_right, 1)
    return math.hypot(rx - x, ry - y)


# two clicks with Cusp Points on that point: each shortens its tangents by a tenth; one undo takes back the second
select_roto_tool("D", "Cusp Points Tool")
lengths = [tangent_length()]
for _ in range(2):
    click("Viewer1", bx, by)
    lengths.append(tangent_length())
print("Cusp Points: tangent lengths %r (zoom %g)" % (lengths, zoom))
check(lengths[2] < lengths[1] - 1 and lengths[1] < lengths[0] - 1, "two clicks with Cusp Points: tangent lengths %r"
      % (lengths,))
undo("Viewer1")
check_close(tangent_length(), lengths[1], 1e-6, "the tangent after one undo of two clicks with Cusp Points")
undo("Viewer1")
check_close(tangent_length(), lengths[0], 1e-6, "the tangent after two undos of two clicks with Cusp Points")
