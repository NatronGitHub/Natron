# The feather of a Roto shape (#2316): the Feather parameter of the selected shape, typed in the settings panel,
# gives the shape a soft edge outside it; with the Select Feather Points tool (Q), a drag of a point moves its
# feather point only, which makes a soft edge near that point; Remove Feather (Shift+E, in the right-click menu)
# puts the feather points back on the control points. Each edit is undone (Ctrl+Z) and redone, and the rendered
# alpha follows.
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
context = roto.getRotoContext()
panel = roto.getScriptName()
cx, cy = rod_center(gen)
# the pen events are at whole screen pixels (see test_roto_shapes.py)
TOL = max(2.0, 2.5 / app.getViewer("Viewer1").getZoom())


def feather_offsets(curve):
    """The offset of each feather point from its control point, at frame 1."""
    offsets = []
    for i in range(curve.getNumControlPoints()):
        x, y = curve.getControlPointPosition(i, 1)[:2]
        fx, fy = curve.getFeatherPointPosition(i, 1)[:2]
        offsets.append((fx - x, fy - y))
    return offsets


def check_no_feather_points(curve, what):
    for i, (dx, dy) in enumerate(feather_offsets(curve)):
        check(abs(dx) < 1e-6 and abs(dy) < 1e-6, "%s: the feather point %d is off its point by (%g, %g)"
              % (what, i, dx, dy))


def check_soft(value, what):
    check(outside < value < 255, "%s: alpha %d, not between the outside (%d) and opaque" % (what, value, outside))


NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
outside = displayed_red(cx, cy)

# a square of 200 pixels around the centre, with the Rectangle tool
select_roto_tool("V", "Rectangle Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "the Rectangle drag made %d items" % len(roto_items(context)))
shape = roto_items(context)[0]
check(displayed_red(cx, cy) == 255, "the inside of the square is not opaque")
# 15 pixels right of the square's right edge
EDGE = (cx + 115, cy)
check(displayed_red(*EDGE) == outside, "right of the square without feather: %d" % displayed_red(*EDGE))
check_no_feather_points(shape, "the new square")

# the Feather parameter of the selected shape, in the settings panel: 40 pixels of soft edge outside the square
default_feather = shape.getFeatherDistance(1)
print("the feather of a new shape: %g" % default_feather)
click_page(roto, "Shape")
box = param_widgets("feather", "SpinBox")
check(len(box) == 1, "the Feather field of the Roto panel: %d widgets" % len(box))
set_field(box[0], "40")
check_close(shape.getFeatherDistance(1), 40.0, 1e-9, "the typed feather")
soft = displayed_red(*EDGE)
print("alpha 15 pixels right of the square with a feather of 40: %d" % soft)
check_soft(soft, "the feather of 40")
check(displayed_red(cx + 160, cy) == outside, "the feather of 40 reaches 60 pixels out of the square")
undo(panel)
check_close(shape.getFeatherDistance(1), default_feather, 1e-9, "the feather after its undo")
check(displayed_red(*EDGE) == outside, "the feather is still rendered after its undo")
redo(panel)
check_close(shape.getFeatherDistance(1), 40.0, 1e-9, "the feather after its redo")
check_soft(displayed_red(*EDGE), "the feather after its redo")
undo(panel)

# Q: the Select Feather Points tool; a drag from a corner moves its feather point 40 pixels right, not the corner
select_roto_tool("Q", "Select Feather Points Tool")
corners = control_points(shape)
index = min(range(len(corners)), key=lambda i: (corners[i][0] - (cx + 100)) ** 2 + (corners[i][1] - (cy - 100)) ** 2)
x1, y1 = corners[index]
click("Viewer1", x1, y1)
NatronGuiTest.drag("Viewer1", x1, y1, x1 + 40, y1, steps=6)
wait_idle()
offsets = feather_offsets(shape)
print("feather offsets after the drag: %r" % (offsets,))
check_close(offsets[index][0], 40.0, TOL, "the dragged feather point x")
check_close(offsets[index][1], 0.0, TOL, "the dragged feather point y")
for i, (dx, dy) in enumerate(offsets):
    if i != index:
        check(abs(dx) < 1e-6 and abs(dy) < 1e-6, "the feather point %d moved too: (%g, %g)" % (i, dx, dy))
for i, c in enumerate(corners):
    got = shape.getControlPointPosition(i, 1)[:2]
    check(abs(got[0] - c[0]) < 1e-6 and abs(got[1] - c[1]) < 1e-6, "the drag of a feather point moved point %d" % i)
# outside the square, 10 pixels right of its edge, next to the corner: inside the feather polygon
NEAR = (x1 + 10, y1 + 10)
check_soft(displayed_red(*NEAR), "next to the moved feather point")
check(displayed_red(*EDGE) == outside or displayed_red(*EDGE) < displayed_red(*NEAR),
      "the feather is not softer away from the moved feather point")
undo("Viewer1")
check_no_feather_points(shape, "undo of the feather point drag")
check(displayed_red(*NEAR) == outside, "the feather is still rendered after the undo of the drag")
redo("Viewer1")
check_close(feather_offsets(shape)[index][0], 40.0, TOL, "the feather point x after redo")
check_soft(displayed_red(*NEAR), "the feather after the redo of the drag")

# Shift+E: Remove Feather, for the selected shape
NatronGuiTest.sendKey("Viewer1", "Shift+E")
wait_idle()
check_no_feather_points(shape, "Remove Feather")
check(displayed_red(*NEAR) == outside, "the feather is still rendered after Remove Feather")
undo("Viewer1")
check_close(feather_offsets(shape)[index][0], 40.0, TOL, "the feather point x after the undo of Remove Feather")
check_soft(displayed_red(*NEAR), "the feather after the undo of Remove Feather")
redo("Viewer1")
check_no_feather_points(shape, "the redo of Remove Feather")
check(displayed_red(*NEAR) == outside, "the feather is still rendered after the redo of Remove Feather")

# the same with all the points of the shape selected (Ctrl+A), not the shape: its undo used to leave the feather removed
undo("Viewer1")
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
wait_idle()
NatronGuiTest.sendKey("Viewer1", "Shift+E")
wait_idle()
check_no_feather_points(shape, "Remove Feather with all the points selected")
undo("Viewer1")
check_close(feather_offsets(shape)[index][0], 40.0, TOL, "the feather point x after the undo, all the points selected")
check_soft(displayed_red(*NEAR), "the feather after the undo, all the points selected")
