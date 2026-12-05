# Painting strokes with RotoPaint in the viewer (#2316): a drag with the Brush (the default tool of RotoPaint)
# paints a stroke through the points of the drag, which is rendered (white over the grey input); the stroke is one
# undo step (Ctrl+Z removes it and its paint, redo brings it back); N goes to the next paint tool, the Pencil, whose
# clicks make an open Bezier, one control point each; N again, the Eraser, erases the paint along its drag. Each
# edit is undone (Ctrl+Z) and redone.
import NatronGuiTest
from natrontest import *

ROTOPAINT = "fr.inria.built-in.RotoPaint"
require_plugin(GENERATOR)
# the strokes are made of openfx-misc nodes (RotoDrawableItem::createNodes())
require_plugin("net.sf.openfx.MergePlugin")
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTOPAINT)
roto.connectInput(0, gen)
viewer.connectInput(0, roto)
open_settings_panel(roto)
fit_viewer()
# the pen events are at whole screen pixels: a point is within two screen pixels of where it was asked, in canvas
# units 2.5 / zoom (more on a smaller screen, e.g. xvfb on CI, where the fitted zoom is lower)
TOL = max(2.0, 2.5 / app.getViewer("Viewer1").getZoom())
context = roto.getRotoContext()
cx, cy = rod_center(gen)
GREY = srgb8(0.5)


def items():
    """The items of the base layer, as BezierCurve or StrokeItem objects (getChildren() gives ItemBase objects)."""
    return [context.getItemByName(i.getScriptName()) for i in context.getBaseLayer().getChildren()]


def red_at(px, py):
    app.getViewer("Viewer1").redraw()
    wait_idle()
    return NatronGuiTest.getDisplayedPixel("Viewer1", px, py)[0]


def paint_tool():
    """The tool of the paint tool button of the viewer toolbar (its current action), if that button is down."""
    QtWidgets = qt_modules()[2]
    for w in QtWidgets.QApplication.allWidgets():
        if w.metaObject().className() == "Natron::ViewerToolButton" and w.isVisible():
            texts = [a.text() for a in w.actions()]
            if "Eraser Tool" in texts:
                return w.defaultAction().text() if w.isDown() else None
    return None


check(items() == [], "a new RotoPaint has %d items" % len(items()))
check_close(red_at(cx, cy), GREY, 3, "the grey input before painting")

# a horizontal brush stroke through the centre
NatronGuiTest.drag("Viewer1", cx - 200, cy, cx + 200, cy, steps=20)
wait_idle()
check(len(items()) == 1, "a brush drag made %d items" % len(items()))
stroke = items()[0]
check(stroke.getScriptName().startswith("Brush"), "the brush drag made %s" % stroke.getScriptName())
check(stroke.getNumStrokes() == 1, "the brush item has %d strokes" % stroke.getNumStrokes())
pts = stroke.getPoints(0)
xs = [p[0] for p in pts]
ys = [p[1] for p in pts]
print("stroke: %d points, x %g..%g, y %g..%g" % (len(pts), min(xs), max(xs), min(ys), max(ys)))
check(len(pts) >= 10, "the stroke has %d points for a drag of 20 steps" % len(pts))
check_close(min(xs), cx - 200, TOL, "the stroke's first x")
check_close(max(xs), cx + 200, TOL, "the stroke's last x")
check(max(abs(py - cy) for py in ys) <= TOL, "the stroke leaves the line of the drag: y %r" % ys)
painted = red_at(cx, cy)
print("displayed on the stroke: %d (input %d)" % (painted, GREY))
check(painted > GREY + 20, "the stroke is not painted: %d on the stroke, %d for the input" % (painted, GREY))
check_close(red_at(cx, cy + 200), GREY, 3, "away from the stroke")

undo("Viewer1")
check(items() == [], "undo of the stroke left %d items" % len(items()))
check_close(red_at(cx, cy), GREY, 3, "the paint after undo of the stroke")
redo("Viewer1")
check(len(items()) == 1, "redo of the stroke: %d items" % len(items()))
check(red_at(cx, cy) > GREY + 20, "the stroke is not painted after redo")

# N: the Pencil, which draws an open Bezier, a click per control point
NatronGuiTest.sendKey("Viewer1", "N")
wait_idle()
PENCIL = [(cx - 150, cy + 150), (cx, cy + 250), (cx + 150, cy + 150)]
for p in PENCIL:
    NatronGuiTest.penEvent("Viewer1", "move", p[0], p[1], "none")
    NatronGuiTest.penEvent("Viewer1", "press", p[0], p[1], "left")
    NatronGuiTest.penEvent("Viewer1", "release", p[0], p[1], "left")
    wait_idle()
check(len(items()) == 2, "3 Pencil clicks: %d items" % len(items()))
pencil = [i for i in items() if i.getScriptName() != stroke.getScriptName()][0]
print("pencil item: %s, %d points" % (pencil.getScriptName(), pencil.getNumControlPoints()))
check(pencil.getScriptName().startswith("Pencil"), "the pencil clicks made %s" % pencil.getScriptName())
check(pencil.getNumControlPoints() == 3, "3 Pencil clicks made %d control points" % pencil.getNumControlPoints())
for i, p in enumerate(PENCIL):
    got = pencil.getControlPointPosition(i, 1)
    check_close(got[0], p[0], TOL, "pencil point %d x" % i)
    check_close(got[1], p[1], TOL, "pencil point %d y" % i)
undo("Viewer1")
check(pencil.getNumControlPoints() == 2,
      "undo of the last pencil click: %d control points" % pencil.getNumControlPoints())
redo("Viewer1")
check(pencil.getNumControlPoints() == 3,
      "redo of the last pencil click: %d control points" % pencil.getNumControlPoints())

# N again: the Eraser (after an undo, the first N selects the paint tool used last, the Pencil, and the next one the
# Eraser); a drag along the brush stroke erases its paint
for _ in range(3):
    if paint_tool() == "Eraser Tool":
        break
    NatronGuiTest.sendKey("Viewer1", "N")
    wait_idle()
check(paint_tool() == "Eraser Tool", "N does not select the Eraser: %r" % paint_tool())
# The paint is read at zoom 1, on the row of the strokes; the eraser drag is at the fitted zoom. Zoomed out (0.27 on
# a 1600x1000 window, less on CI's 1280x1024 xvfb screen), the viewer shows a render at a lower mipmap level (a
# quarter of the resolution below zoom 0.25), filtered over a few canvas pixels: there the soft rim of the brush
# (exp(-3 pi t) outside its core, as on the reference host) covers a fraction m of a pixel, and the eraser, the same
# brush, leaves m * (1 - m) of the paint (250 painted and 193 erased on the row at zoom 0.19). At zoom 1 both strokes
# cover their row fully. The pen events are at whole screen pixels, so the strokes may also be a couple of canvas
# pixels off cy.
viewer_ui = app.getViewer("Viewer1")
fitted_zoom = viewer_ui.getZoom()
sy = sum(ys) / len(ys)
viewer_ui.setZoom(1.)
viewer_ui.setCenter(cx - 90, sy)
check(app.waitForRenders(30), "waitForRenders() after zooming to 1")
painted_row = red_at(cx, sy)
fit_viewer()


def stroke_info(erased):
    """What the strokes and the samples were, for the failure messages."""
    return ("brush drag (%g, %g)-(%g, %g), eraser drag (%g, %g)-(%g, %g), fitted zoom %g, brush y %g..%g, eraser y "
            "%g..%g, sampled at (%g, %g): %d painted before erasing, %d erased"
            % (cx - 200, cy, cx + 200, cy, cx - 100, cy, cx + 100, cy, fitted_zoom, min(ys), max(ys), min(eraser_ys),
               max(eraser_ys), cx, sy, painted_row, erased))


NatronGuiTest.drag("Viewer1", cx - 100, cy, cx + 100, cy, steps=10)
wait_idle()
erasers = [i for i in items() if i.getScriptName().startswith("Eraser")]
check(len(erasers) == 1, "an Eraser drag made %r" % [i.getScriptName() for i in items()])
eraser_ys = [p[1] for p in erasers[0].getPoints(0)]
viewer_ui.setZoom(1.)
viewer_ui.setCenter(cx - 90, sy)
check(app.waitForRenders(30), "waitForRenders() after zooming to 1")
erased = red_at(cx, sy)
print(stroke_info(erased))
check_close(erased, GREY, 3, "the eraser did not erase the stroke down to the input (%s)" % stroke_info(erased))
check(red_at(cx - 180, sy) > GREY + 20, "the eraser erased the stroke outside its drag")
undo("Viewer1")
check(not [i for i in items() if i.getScriptName().startswith("Eraser")], "undo of the eraser stroke left it")
check(red_at(cx, sy) > GREY + 20, "the stroke is not painted again after the undo of the eraser")
redo("Viewer1")
check(len([i for i in items() if i.getScriptName().startswith("Eraser")]) == 1, "redo of the eraser stroke: %r"
      % [i.getScriptName() for i in items()])
check_close(red_at(cx, sy), GREY, 3, "the stroke is not erased again after the redo of the eraser (%s)"
            % stroke_info(red_at(cx, sy)))
