# Closing a Roto shape drawn with the Bezier tool (#653): a press on the first point closes the shape, and a drag
# before the release sets the tangents of that point, both sides, as a drag does when a point is drawn, and the viewer
# shows them; the shape is finished, and the selection tool selected, on the release. The tangent drag and the close
# are undone (Ctrl+Z) one after the other, and redone.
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
# the pen events are at whole screen pixels (see test_roto_shapes.py)
TOL = max(2.0, 2.5 / app.getViewer("Viewer1").getZoom())


def first_point(curve):
    """The first control point of curve and its tangents at frame 1: x, y, left x, left y, right x, right y."""
    return curve.getControlPointPosition(0, 1)


def check_tangents(curve, d, what):
    """The left and right tangents of the first point are at -d and +d from it."""
    x, y, lx, ly, rx, ry = first_point(curve)
    print("%s: first point (%g, %g), left tangent (%g, %g), right tangent (%g, %g)" % (what, x, y, lx, ly, rx, ry))
    check_close(rx - x, d[0], TOL, "%s: the right tangent x" % what)
    check_close(ry - y, d[1], TOL, "%s: the right tangent y" % what)
    check_close(lx - x, -d[0], TOL, "%s: the left tangent x" % what)
    check_close(ly - y, -d[1], TOL, "%s: the left tangent y" % what)


NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
outside = displayed_red(cx, cy)

# four clicks with the Bezier tool (the default tool of a Roto node): a square, still open, without tangents
SQUARE = [(cx - 100, cy - 100), (cx + 100, cy - 100), (cx + 100, cy + 100), (cx - 100, cy + 100)]
for p in SQUARE:
    click("Viewer1", *p)
check(len(roto_items(context)) == 1, "4 clicks with the Bezier tool made %d items" % len(roto_items(context)))
curve = roto_items(context)[0]
check(not curve.isCurveFinished(), "the shape is closed before its first point is clicked again")
check_tangents(curve, (0, 0), "before the close")
points_before = control_points(curve)

# a press on the first point, a drag of (60, 30) and the release
D = (60.0, 30.0)
x0, y0 = SQUARE[0]
# where the overlay draws the handle of the left tangent during the drag, outside the shape: what the viewer shows
# there before the drag, with no overlay
HANDLE = (x0 - D[0], y0 - D[1])
background = NatronGuiTest.getDisplayedPixel("Viewer1", *HANDLE)
NatronGuiTest.penEvent("Viewer1", "move", x0, y0, "none")
NatronGuiTest.penEvent("Viewer1", "press", x0, y0, "left")
wait_idle()
check(curve.isCurveFinished(), "the press on the first point did not close the shape")
for i in range(1, 7):
    t = i / 6.0
    NatronGuiTest.penEvent("Viewer1", "move", x0 + D[0] * t, y0 + D[1] * t, "none")
wait_idle()
check(roto_tool() == "Bezier Tool", "the tool before the release: %r, not the Bezier tool" % roto_tool())
check_tangents(curve, D, "during the drag")
# the first point is selected, so that the overlay draws the tangents being dragged
app.getViewer("Viewer1").redraw()
wait_idle()
handle = NatronGuiTest.getDisplayedPixel("Viewer1", *HANDLE)
check(handle != background, "no tangent handle drawn during the drag: %r at %r, as before it" % (handle, HANDLE))
NatronGuiTest.penEvent("Viewer1", "release", x0 + D[0], y0 + D[1], "left")
wait_idle()
check(roto_tool() == "Select All Tool", "the tool after the release: %r, not the selection tool" % roto_tool())
check(curve.isCurveFinished(), "the shape is not closed after the release")
check(len(roto_items(context)) == 1, "the close made %d items" % len(roto_items(context)))
check_tangents(curve, D, "after the release")
# the points stay where the clicks put them (at whole screen pixels, not exactly at SQUARE)
for i, ((x, y), (bx, by)) in enumerate(zip(control_points(curve), points_before)):
    check_close(x, bx, TOL, "the point %d after the drag, x" % i)
    check_close(y, by, TOL, "the point %d after the drag, y" % i)
check(displayed_red(cx, cy) == 255, "the inside of the closed shape is not opaque: %d" % displayed_red(cx, cy))

# undo: first the tangents, then the close; redo both
undo("Viewer1")
check(curve.isCurveFinished(), "the undo of the tangent drag reopened the shape")
check_tangents(curve, (0, 0), "after the undo of the tangent drag")
undo("Viewer1")
check(not curve.isCurveFinished(), "the second undo did not reopen the shape")
check(displayed_red(cx, cy) == outside, "the open shape is still rendered after the undo of the close")
redo("Viewer1")
check(curve.isCurveFinished(), "the redo of the close did not close the shape")
redo("Viewer1")
check_tangents(curve, D, "after the redo of the tangent drag")
check(displayed_red(cx, cy) == 255, "the shape is not rendered after the redos")

# a click on the first point of another shape, without a drag, still closes it without tangents
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
NatronGuiTest.sendKey("Viewer1", "Backspace")
wait_idle()
check(roto_items(context) == [], "Ctrl+A, Backspace left %d items" % len(roto_items(context)))
select_roto_tool("V", "Bezier Tool")
for p in SQUARE + [SQUARE[0]]:
    click("Viewer1", *p)
check(len(roto_items(context)) == 1, "the second shape made %d items" % len(roto_items(context)))
curve = roto_items(context)[0]
check(curve.isCurveFinished(), "a click on the first point did not close the second shape")
check_tangents(curve, (0, 0), "the second shape")
check(roto_tool() == "Select All Tool", "the tool after the click: %r, not the selection tool" % roto_tool())
