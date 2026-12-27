# The feather bars of a Roto shape with Shift held (#92): a drag of the feather bar of a point moves its feather point
# along the bar; with Shift held, every feather point of the shape moves as far along its own bar, which gives the
# shape a feather of the same size all around, or keeps the differences between feathers of different sizes, outwards
# or inwards. Shift counts when the drag starts. The drag is one undo step (Ctrl+Z), and is redone.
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


def feather_offsets(curve):
    """The offset of each feather point from its control point, at frame 1."""
    offsets = []
    for i in range(curve.getNumControlPoints()):
        x, y = curve.getControlPointPosition(i, 1)[:2]
        fx, fy = curve.getFeatherPointPosition(i, 1)[:2]
        offsets.append((fx - x, fy - y))
    return offsets


def outward(curve):
    """For each feather point, how far it is from its control point away from the centre of the ellipse, and how
    far across that direction."""
    result = []
    for (x, y), (dx, dy) in zip(control_points(curve), feather_offsets(curve)):
        ux, uy = x - cx, y - cy
        n = math.hypot(ux, uy)
        ux, uy = ux / n, uy / n
        result.append((dx * ux + dy * uy, -dx * uy + dy * ux))
    return result


def check_feathers(curve, expected, what):
    """The feather point i is expected[i] canvas units out of its control point, along the radius of the ellipse."""
    got = outward(curve)
    print("%s: feather points %r out of their points (along, across)" % (what, got))
    for i, ((along, across), e) in enumerate(zip(got, expected)):
        check_close(along, e, TOL, "%s: the feather point %d, out of its point" % (what, i))
        check_close(across, 0.0, TOL, "%s: the feather point %d, across" % (what, i))


def bar_start(index):
    """A point on the feather bar of the point index of the ellipse, 12 screen pixels from its feather point (beyond the
    curve's 8 pixels of tolerance, on the 20 pixels of the bar), and the unit vector out of the ellipse along it. The
    bar goes on from the feather point away from the control point (out of the ellipse where the feather point is out
    of it), or out of the ellipse where they are at the same place."""
    x, y = control_points(ellipse)[index]
    ux, uy = x - cx, y - cy
    n = math.hypot(ux, uy)
    ux, uy = ux / n, uy / n
    fx, fy = ellipse.getFeatherPointPosition(index, 1)[:2]
    side = -1.0 if (fx - x) * ux + (fy - y) * uy < -1e-6 else 1.0
    return (fx + side * ux * 12.0 / zoom, fy + side * uy * 12.0 / zoom), (ux, uy)


def drag_feather_bar(index, distance, keys):
    """A drag of the feather bar of the point index of the ellipse (see bar_start()) out of the ellipse by distance
    canvas units (into it if negative), with the modifier keys held (pressed before the drag and released after it, as
    a user does)."""
    (x0, y0), (ux, uy) = bar_start(index)
    for k in keys:
        NatronGuiTest.keyEvent("Viewer1", "press", k)
    NatronGuiTest.penEvent("Viewer1", "move", x0, y0, "none", "+".join(keys))
    wait_idle()
    NatronGuiTest.drag("Viewer1", x0, y0, x0 + ux * distance, y0 + uy * distance, steps=6, modifiers="+".join(keys))
    for k in keys:
        NatronGuiTest.keyEvent("Viewer1", "release", k)
    wait_idle()


def near_feathers(got, expected):
    """got (outward()) has the feather points expected[i] canvas units out of their control points.

    As check_feathers() checks them.
    """
    return all(abs(along - e) <= TOL and abs(across) <= TOL for (along, across), e in zip(got, expected))


def check_drag_undo_redo(before, after, what):
    """The drag just made, from the feather points before to after, is one command of the Roto node (sent to the
    viewer), and its redo gives after."""
    check_undo_redo(lambda: outward(ellipse), before, after, what, "Viewer1", stack=roto, same=near_feathers)


# an ellipse of 200 canvas units around the centre: its four points are on the axes, and their feather bars along
# the axes
select_roto_tool("V", "Ellipse Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "the Ellipse drag made %d items" % len(roto_items(context)))
ellipse = roto_items(context)[0]
check(ellipse.getNumControlPoints() == 4, "the ellipse has %d points" % ellipse.getNumControlPoints())
check(roto_tool() == "Select All Tool", "the tool after the ellipse: %r" % roto_tool())
check_feathers(ellipse, [0.0] * 4, "the new ellipse")
right = max(range(4), key=lambda i: control_points(ellipse)[i][0])

# Shift + drag of the feather bar of the right point, 30 canvas units out: every feather point moves 30 units out
drag_feather_bar(right, 30.0, ["Shift"])
check_feathers(ellipse, [30.0] * 4, "after the Shift drag")
check_drag_undo_redo([0.0] * 4, [30.0] * 4, "the Shift drag")
undo("Viewer1")

# without Shift, the same drag moves the feather point of the right point only
drag_feather_bar(right, 30.0, [])
expected = [30.0 if i == right else 0.0 for i in range(4)]
check_feathers(ellipse, expected, "after the drag without Shift")

# feathers of different sizes: Shift + drag of the feather bar of the upper point, 20 canvas units out, moves every
# feather point 20 units further out, the right one, already out, included
upper = max(range(4), key=lambda i: control_points(ellipse)[i][1])
before = expected
expected = [50.0 if i == right else 20.0 for i in range(4)]
drag_feather_bar(upper, 20.0, ["Shift"])
check_feathers(ellipse, expected, "after the Shift drag of the upper bar")
check_drag_undo_redo(before, expected, "the Shift drag of the upper bar")

# a Shift drag into the ellipse, 40 canvas units: the feather points go 40 units in, those that pass their control point
# (the dragged one included) as well as the right one, which stays out
before = expected
expected = [10.0 if i == right else -20.0 for i in range(4)]
drag_feather_bar(upper, -40.0, ["Shift"])
check_feathers(ellipse, expected, "after the Shift drag into the ellipse")
check_drag_undo_redo(before, expected, "the Shift drag into the ellipse")

# Shift counts when the drag starts: pressed during a drag of the right bar, it doesn't move the other feather points
before = expected
expected = [30.0 if i == right else -20.0 for i in range(4)]
(x0, y0), (ux, uy) = bar_start(right)
NatronGuiTest.penEvent("Viewer1", "move", x0, y0, "none")
wait_idle()
NatronGuiTest.penEvent("Viewer1", "press", x0, y0, "left")
for i in range(1, 4):
    NatronGuiTest.penEvent("Viewer1", "move", x0 + ux * 10.0 * i / 3, y0 + uy * 10.0 * i / 3, "none")
NatronGuiTest.keyEvent("Viewer1", "press", "Shift")
for i in range(1, 4):
    NatronGuiTest.penEvent("Viewer1", "move", x0 + ux * (10.0 + 10.0 * i / 3), y0 + uy * (10.0 + 10.0 * i / 3),
                           "none", "Shift")
NatronGuiTest.penEvent("Viewer1", "release", x0 + ux * 20.0, y0 + uy * 20.0, "left", "Shift")
NatronGuiTest.keyEvent("Viewer1", "release", "Shift")
wait_idle()
check_feathers(ellipse, expected, "after Shift pressed during the drag")
check_drag_undo_redo(before, expected, "the drag with Shift pressed during it")
