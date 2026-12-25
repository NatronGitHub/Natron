# The feather bar of a Roto point whose feather point is off it along an axis only: the bar of a point goes from the
# point through its feather point, and 20 screen pixels past it, where a drag moves the feather point along the bar.
# A feather point moved along x only (or y only) had its bar drawn right, but picked as if the feather point were on
# its point, along the normal of the curve and 20 pixels long: a press on the bar drawn past the feather point missed
# it, and the feather point could not be dragged by its bar.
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

# a square of 200 pixels around the centre, with the Rectangle tool: it stays selected, with its feather bars shown
select_roto_tool("V", "Rectangle Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "the Rectangle drag made %d items" % len(roto_items(context)))
square = roto_items(context)[0]
points = control_points(square)
corner = min(range(len(points)), key=lambda i: (points[i][0] - (cx + 100)) ** 2 + (points[i][1] - (cy + 100)) ** 2)
x, y = points[corner]

# the feather point of the top right corner, 100 pixels right of it (not along the corner's diagonal normal)
square.moveFeatherByIndex(corner, 1, 100., 0.)
app.getViewer("Viewer1").redraw()
wait_idle()
fx, fy = square.getFeatherPointPosition(corner, 1)[:2]
check_close(fx - x, 100., 1e-9, "the feather point moved by Python, x")
check_close(fy - y, 0., 1e-9, "the feather point moved by Python, y")

# a drag from 14 screen pixels right of the feather point (on its bar, away from the curves), 20 pixels right
x0 = fx + 14.0 / zoom
NatronGuiTest.penEvent("Viewer1", "move", x0, fy, "none")
wait_idle()
NatronGuiTest.drag("Viewer1", x0, fy, x0 + 20., fy, steps=6)
wait_idle()
gx, gy = square.getFeatherPointPosition(corner, 1)[:2]
print("the feather point after the drag of its bar: (%g, %g) from its point" % (gx - x, gy - y))
check_close(gx - x, 120., TOL, "the drag of the feather bar past the feather point did not move it")
check_close(gy - y, 0., TOL, "the drag of the feather bar moved the feather point across the bar")
check(control_points(square) == points, "the drag of the feather bar moved the points: %r" % (control_points(square),))
undo("Viewer1")
gx, gy = square.getFeatherPointPosition(corner, 1)[:2]
check_close(gx - x, 100., 1e-6, "the feather point after the undo of the drag")
