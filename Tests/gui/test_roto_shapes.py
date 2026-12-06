# Drawing and editing Roto shapes in the viewer (#2316): with the Bezier tool (the default tool of a Roto node),
# clicks add control points and a click on the first point closes the shape, which then renders; a drag of a control
# point with the selection tool moves it; Ctrl+A then Backspace delete the shapes; the V key goes to the next shape
# tool (Bezier, Ellipse, Rectangle; from another tool, to the last shape tool used), and a drag draws that shape.
# Each action is undone (Ctrl+Z) and redone (Ctrl+Shift+Z, Ctrl+Y on Windows).
import NatronGuiTest
from natrontest import *

ROTO = "fr.inria.built-in.Roto"
require_plugin(GENERATOR)
# the shapes are rendered by openfx-misc's Roto
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTO)
check(roto is not None, "no Roto node")
roto.connectInput(0, gen)
viewer.connectInput(0, roto)
open_settings_panel(roto)
fit_viewer()
context = roto.getRotoContext()
cx, cy = rod_center(gen)
# the pen events are at whole screen pixels: a point is within two screen pixels of where it was asked, 2.5 / zoom
# canvas units (more on a smaller screen, e.g. xvfb on CI)
TOL = max(2.0, 2.5 / app.getViewer("Viewer1").getZoom())


def click_at(px, py, modifiers=""):
    NatronGuiTest.penEvent("Viewer1", "move", px, py, "none", modifiers)
    NatronGuiTest.penEvent("Viewer1", "press", px, py, "left", modifiers)
    NatronGuiTest.penEvent("Viewer1", "release", px, py, "left", modifiers)
    wait_idle()


def points(curve):
    return [tuple(curve.getControlPointPosition(i, 1)[:2]) for i in range(curve.getNumControlPoints())]


def check_points(got, expected, what):
    check(len(got) == len(expected), "%s: %d control points, expected %d" % (what, len(got), len(expected)))
    for i, (p, e) in enumerate(zip(got, expected)):
        check_close(p[0], e[0], TOL, "%s: point %d x" % (what, i))
        check_close(p[1], e[1], TOL, "%s: point %d y" % (what, i))


def alpha_at(px, py):
    """The alpha displayed at (px, py), in the viewer that shows the alpha channel (in grey)."""
    app.getViewer("Viewer1").redraw()
    wait_idle()
    return NatronGuiTest.getDisplayedPixel("Viewer1", px, py)[0]


# the Roto node's own overlay is drawn while its panel is open
app.getViewer("Viewer1").redraw()
wait_idle()
check((roto.getScriptName(), "node", None) in
      [(o["node"], o["kind"], o["param"]) for o in NatronGuiTest.getOverlayInfo("Viewer1")],
      "the Roto overlay is not drawn: %r" % NatronGuiTest.getOverlayInfo("Viewer1"))

# show the alpha channel: the shape is the alpha of the Roto output
NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
outside = alpha_at(cx, cy)
print("alpha displayed without shape: %d" % outside)

# a closed Bezier square of 200 pixels around the centre
SQUARE = [(cx - 100, cy - 100), (cx + 100, cy - 100), (cx + 100, cy + 100), (cx - 100, cy + 100)]
for p in SQUARE:
    click_at(*p)
check(len(roto_items(context)) == 1, "4 clicks with the Bezier tool made %d items" % len(roto_items(context)))
curve = roto_items(context)[0]
# each point is an undo step
undo("Viewer1")
check_points(points(curve), SQUARE[:3], "undo of the 4th point")
redo("Viewer1")
check_points(points(curve), SQUARE, "redo of the 4th point")
check(not curve.isCurveFinished(), "the shape is closed before its first point is clicked again")
click_at(*SQUARE[0])
check(curve.isCurveFinished(), "a click on the first point did not close the shape")
check_points(points(curve), SQUARE, "the closed square")
inside = alpha_at(cx, cy)
print("alpha displayed inside the closed shape: %d" % inside)
check(inside == 255, "the inside of the closed shape is not opaque: %d" % inside)
check(alpha_at(cx + 300, cy) == outside, "outside the shape: %d, without shape: %d" % (alpha_at(cx + 300, cy), outside))

# undo the close: the shape is open again (and not rendered); redo closes it
undo("Viewer1")
check(len(roto_items(context)) == 1 and not roto_items(context)[0].isCurveFinished(),
      "undo of the close: %r" % [i.isCurveFinished() for i in roto_items(context)])
check(alpha_at(cx, cy) == outside, "the open shape is still rendered after the undo of the close")
redo("Viewer1")
shapes = roto_items(context)
check(len(shapes) == 1 and shapes[0].isCurveFinished(), "redo of the close did not close the shape")
curve = roto_items(context)[0]
check(alpha_at(cx, cy) == 255, "the shape is not rendered after redo")

# after closing, the tool is the selection tool: click the second point to select it, then drag it
x1, y1 = SQUARE[1]
click_at(x1, y1)
NatronGuiTest.drag("Viewer1", x1, y1, x1 + 60, y1 - 40, steps=6)
print("after the drag: %r" % (points(curve),))
wait_idle()
moved = [SQUARE[0], (x1 + 60, y1 - 40), SQUARE[2], SQUARE[3]]
check_points(points(curve), moved, "after the drag of point 1")
undo("Viewer1")
check_points(points(curve), SQUARE, "after undo of the drag")
redo("Viewer1")
check_points(points(curve), moved, "after redo of the drag")

# Ctrl+A selects all the shapes, Backspace deletes them
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
NatronGuiTest.sendKey("Viewer1", "Backspace")
wait_idle()
check(len(roto_items(context)) == 0, "Ctrl+A, Backspace left %d items" % len(roto_items(context)))
check(alpha_at(cx, cy) == outside, "the deleted shape is still rendered")
undo("Viewer1")
check(len(roto_items(context)) == 1, "undo of the deletion: %d items" % len(roto_items(context)))
check(alpha_at(cx, cy) == 255, "the shape is not rendered after the undo of its deletion")
redo("Viewer1")
check(len(roto_items(context)) == 0, "redo of the deletion: %d items" % len(roto_items(context)))

# V: the shape tools (Bezier, then Ellipse, then Rectangle); a drag draws the shape
NatronGuiTest.sendKey("Viewer1", "V")
NatronGuiTest.sendKey("Viewer1", "V")
wait_idle()
NatronGuiTest.drag("Viewer1", cx - 100, cy - 50, cx + 100, cy + 50, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "a drag with the Ellipse tool made %d items" % len(roto_items(context)))
ellipse = roto_items(context)[0]
check(ellipse.isCurveFinished(), "the ellipse is not closed")
check(ellipse.getNumControlPoints() == 4, "the ellipse has %d control points" % ellipse.getNumControlPoints())
xs = [p[0] for p in points(ellipse)]
ys = [p[1] for p in points(ellipse)]
print("ellipse points: %r" % (points(ellipse),))
check_close(min(xs), cx - 100, TOL, "the ellipse's left")
check_close(max(xs), cx + 100, TOL, "the ellipse's right")
check_close(min(ys), cy - 50, TOL, "the ellipse's bottom")
check_close(max(ys), cy + 50, TOL, "the ellipse's top")
check(alpha_at(cx, cy) == 255, "the inside of the ellipse is not opaque")
undo("Viewer1")
check(len(roto_items(context)) == 0, "undo of the ellipse: %d items" % len(roto_items(context)))
check(alpha_at(cx, cy) == outside, "the ellipse is still rendered after its undo")
redo("Viewer1")
check(len(roto_items(context)) == 1, "redo of the ellipse: %d items" % len(roto_items(context)))
check_points(points(roto_items(context)[0]), points(ellipse), "the ellipse after redo")
check(alpha_at(cx, cy) == 255, "the ellipse is not rendered after its redo")
# delete it, for the rectangle
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
NatronGuiTest.sendKey("Viewer1", "Backspace")
wait_idle()
check(len(roto_items(context)) == 0, "the ellipse was not deleted: %d items" % len(roto_items(context)))

# V selects the last shape tool (the Ellipse), and V again the next one, the Rectangle
NatronGuiTest.sendKey("Viewer1", "V")
NatronGuiTest.sendKey("Viewer1", "V")
wait_idle()
NatronGuiTest.drag("Viewer1", cx - 80, cy - 60, cx + 80, cy + 60, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "a drag with the Rectangle tool made %d items" % len(roto_items(context)))
rect = roto_items(context)[0]
print("rectangle points: %r" % (points(rect),))
check(rect.getNumControlPoints() == 4,
      "the rectangle has %d control points" % rect.getNumControlPoints())
corners = sorted((round(p[0]), round(p[1])) for p in points(rect))
expected = sorted((round(x), round(y)) for x in (cx - 80, cx + 80) for y in (cy - 60, cy + 60))
for got, exp in zip(corners, expected):
    check_close(got[0], exp[0], TOL, "a rectangle corner x")
    check_close(got[1], exp[1], TOL, "a rectangle corner y")
check(alpha_at(cx, cy) == 255, "the inside of the rectangle is not opaque")
undo("Viewer1")
check(len(roto_items(context)) == 0, "undo of the rectangle: %d items" % len(roto_items(context)))
redo("Viewer1")
check(len(roto_items(context)) == 1, "redo of the rectangle: %d items" % len(roto_items(context)))
