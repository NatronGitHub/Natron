# Roto (#2278, https://github.com/NatronGitHub/Natron/issues/2278): next to a selected corner point, the corner handle
# of the selected points' box lies under the point's feather bar. A drag from that handle scales the selected points;
# it dragged the feather bar, which moved the feather point instead. A feather bar still comes before a middle handle
# of the box: on an ellipse whose points are all selected, the top point is in the middle of the box's top edge, and
# a drag from its feather bar, under the top middle handle, moves its feather point and doesn't scale the points.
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


# a square of 200 pixels around the centre, with the Rectangle tool
select_roto_tool("V", "Rectangle Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "the Rectangle drag made %d items" % len(roto_items(context)))
shape = roto_items(context)[0]

# all its points selected (Ctrl+A, with the Select All tool): the box of the selected points is drawn 10 screen
# pixels around them, so that its top right handle is on the diagonal of the top right corner, under its feather bar
select_roto_tool("Q", "Select All Tool")
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
wait_idle()
before = control_points(shape)
right = max(x for x, _ in before)
top = max(y for _, y in before)
corner = (right + 10.0 / zoom, top + 10.0 / zoom)
print("points %r, box corner handle at %r" % (before, corner))

NatronGuiTest.penEvent("Viewer1", "move", corner[0], corner[1], "none")
wait_idle()
NatronGuiTest.drag("Viewer1", corner[0], corner[1], corner[0] + 40.0 / zoom, corner[1] + 40.0 / zoom, steps=6)
wait_idle()
after = control_points(shape)
offsets = feather_offsets(shape)
print("after the drag: points %r, feather offsets %r" % (after, offsets))
check(all(abs(dx) < 1e-6 and abs(dy) < 1e-6 for dx, dy in offsets),
      "the drag from the box corner moved a feather point: %r" % (offsets,))
check(max(x for x, _ in after) > right + TOL and max(y for _, y in after) > top + TOL,
      "the drag from the box corner did not scale the points: %r, before %r" % (after, before))
undo("Viewer1")
check(all(abs(a[0] - b[0]) < 1e-6 and abs(a[1] - b[1]) < 1e-6 for a, b in zip(control_points(shape), before)),
      "the undo of the scale gave %r, not %r" % (control_points(shape), before))

# an ellipse of 200 pixels around the centre, all its points selected
context.getBaseLayer().removeItem(shape)
wait_idle()
check(len(roto_items(context)) == 0, "the square was not removed")
select_roto_tool("V", "Ellipse Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "the Ellipse drag left %d items" % len(roto_items(context)))
ellipse = roto_items(context)[0]
select_roto_tool("Q", "Select All Tool")
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
wait_idle()
before = control_points(ellipse)
top_index = max(range(len(before)), key=lambda i: before[i][1])
top_x, top = before[top_index]
# the top middle handle of the box, 10 screen pixels above the top point, on its feather bar
mid = (top_x, top + 10.0 / zoom)
print("ellipse points %r, top middle handle at %r" % (before, mid))
NatronGuiTest.penEvent("Viewer1", "move", mid[0], mid[1], "none")
wait_idle()
NatronGuiTest.drag("Viewer1", mid[0], mid[1], mid[0], mid[1] + 40.0 / zoom, steps=6)
wait_idle()
after = control_points(ellipse)
offsets = feather_offsets(ellipse)
print("after the drag: points %r, feather offsets %r" % (after, offsets))
check(all(abs(a[0] - b[0]) < 1e-6 and abs(a[1] - b[1]) < 1e-6 for a, b in zip(after, before)),
      "the drag from the feather bar under the top middle handle moved the points: %r, before %r" % (after, before))
check(offsets[top_index][1] > TOL, "the drag from the top point's feather bar did not move its feather point: %r"
      % (offsets,))
print("the box corner handle next to a feather bar scales the selected points; a feather bar under a middle handle"
      " moves its feather point")
