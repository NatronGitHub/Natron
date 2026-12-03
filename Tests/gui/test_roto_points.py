# Editing the points of a Roto shape in the viewer (#2316): a press and drag with the Bezier tool makes a point with
# tangents along the drag; the D key goes to the next point tool (Add Points, Remove Points, Cusp Points, Smooth
# Points): with Add Points, a click on a segment adds a point there; with Remove Points, a click on a point removes
# it; with Cusp Points, a click on a point shortens its tangents (or removes them); with Smooth Points, a click on a
# point without tangents gives it tangents. Each edit is undone (Ctrl+Z) and redone.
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
# the pen events are at whole screen pixels
TOL = max(2.0, 1.5 / app.getViewer("Viewer1").getZoom())


def items():
    """The items of the base layer, as BezierCurve objects (getChildren() gives ItemBase objects)."""
    return [context.getItemByName(i.getScriptName()) for i in context.getBaseLayer().getChildren()]


def click_at(px, py):
    NatronGuiTest.penEvent("Viewer1", "move", px, py, "none")
    NatronGuiTest.penEvent("Viewer1", "press", px, py, "left")
    NatronGuiTest.penEvent("Viewer1", "release", px, py, "left")
    wait_idle()


def points(curve):
    return [tuple(curve.getControlPointPosition(i, 1)[:2]) for i in range(curve.getNumControlPoints())]


# the first point: a press, then a drag, gives it tangents along the drag
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx - 40, cy - 100, steps=6)
wait_idle()
check(len(items()) == 1, "a drag with the Bezier tool made %d items" % len(items()))
curve = items()[0]
x, y, lx, ly, rx, ry = curve.getControlPointPosition(0, 1)
print("first point (%g, %g), left tangent (%g, %g), right tangent (%g, %g)" % (x, y, lx, ly, rx, ry))
check_close(x, cx - 100, TOL, "the first point x")
check(abs(rx - x) > 20 and abs(lx - x) > 20, "the drag did not make tangents: %r" % ((x, lx, rx),))
check(abs(ry - y) < TOL and abs(ly - y) < TOL,
      "the tangents of a horizontal drag are not horizontal: %r" % ((y, ly, ry),))
check((rx - x) * (lx - x) < 0, "the tangents are not on both sides of the point: %r" % ((x, lx, rx),))
# the other points, then the close
SQUARE = [(cx - 100, cy - 100), (cx + 100, cy - 100), (cx + 100, cy + 100), (cx - 100, cy + 100)]
for p in SQUARE[1:]:
    click_at(*p)
click_at(*SQUARE[0])
check(curve.isCurveFinished(), "the shape is not closed")
check(curve.getNumControlPoints() == 4, "the closed shape has %d points" % curve.getNumControlPoints())

# D: Add Points; a click in the middle of the segment between the points 1 and 2 adds a point there
NatronGuiTest.sendKey("Viewer1", "D")
wait_idle()
click_at(cx + 100, cy)
got = points(curve)
print("after Add Points: %r" % (got,))
check(len(got) == 5, "a click on a segment with Add Points: %d points" % len(got))
# on the segment, between its ends (the curve parameter of the click is found by sampling the segment)
added = [p for p in got if abs(p[0] - (cx + 100)) < TOL and cy - 70 < p[1] < cy + 70]
check(len(added) == 1, "no point added on the segment near (%g, %g): %r" % (cx + 100, cy, got))
undo("Viewer1")
check(curve.getNumControlPoints() == 4, "undo of Add Points: %d points" % curve.getNumControlPoints())
redo("Viewer1")
check(curve.getNumControlPoints() == 5, "redo of Add Points: %d points" % curve.getNumControlPoints())
undo("Viewer1")

# D again: Remove Points; a click on the point 2 removes it
NatronGuiTest.sendKey("Viewer1", "D")
wait_idle()
before = points(curve)
click_at(*SQUARE[2])
got = points(curve)
print("after Remove Points: %r" % (got,))
check(len(got) == 3, "a click on a point with Remove Points: %d points" % len(got))
check(all(abs(p[0] - SQUARE[2][0]) > TOL or abs(p[1] - SQUARE[2][1]) > TOL for p in got),
      "the clicked point is still there: %r" % (got,))
undo("Viewer1")
check(points(curve) == before, "undo of Remove Points: %r, expected %r" % (points(curve), before))
redo("Viewer1")
check(curve.getNumControlPoints() == 3, "redo of Remove Points: %d points" % curve.getNumControlPoints())


def tangent_lengths(curve, index):
    """The lengths of the left and right tangents of the control point index."""
    x, y, lx, ly, rx, ry = curve.getControlPointPosition(index, 1)
    return (math.hypot(lx - x, ly - y), math.hypot(rx - x, ry - y))


def point_tool():
    """The tool of the point tool button of the viewer toolbar (its current action), if that button is down."""
    QtWidgets = qt_modules()[2]
    for w in QtWidgets.QApplication.allWidgets():
        if w.metaObject().className() == "Natron::ViewerToolButton" and w.isVisible():
            if "Cusp Points Tool" in [a.text() for a in w.actions()]:
                return w.defaultAction().text() if w.isDown() else None
    return None


def check_lengths(got, expected, what):
    check(all(abs(g - e) < 1e-6 for g, e in zip(got, expected)), "%s: tangent lengths %r, expected %r"
          % (what, got, expected))


# D again: Cusp Points; a click on the first point (the one with tangents) shortens them by a tenth, or removes them
# when they are a few screen pixels long (as here, zoomed out)
NatronGuiTest.sendKey("Viewer1", "D")
wait_idle()
before = tangent_lengths(curve, 0)
click_at(*SQUARE[0])
cusped = tangent_lengths(curve, 0)
print("Cusp Points: tangent lengths %r -> %r" % (before, cusped))
check(all(c <= 0.9 * b + 1e-6 for c, b in zip(cusped, before)), "a click with Cusp Points: tangent lengths %r -> %r"
      % (before, cusped))
undo("Viewer1")
check_lengths(tangent_lengths(curve, 0), before, "undo of Cusp Points")
redo("Viewer1")
check_lengths(tangent_lengths(curve, 0), cusped, "redo of Cusp Points")

# D again: Smooth Points; a click on the second point (a click made it, without tangents) gives it tangents. The
# shape was restored by the undos above, so its feather points are copies: they must still be feather points.
NatronGuiTest.sendKey("Viewer1", "D")
wait_idle()
check_lengths(tangent_lengths(curve, 1), (0, 0), "the point made by a click")
click_at(*SQUARE[1])
got = tangent_lengths(curve, 1)
print("Smooth Points: tangent lengths %r" % (got,))
check(min(got) > 1, "a click with Smooth Points did not give the point tangents: %r" % (got,))
undo("Viewer1")
check_lengths(tangent_lengths(curve, 1), (0, 0), "undo of Smooth Points")
redo("Viewer1")
check_lengths(tangent_lengths(curve, 1), got, "redo of Smooth Points")


# auto-keying off (its button in the viewer toolbar): Cusp Points still shortens the tangents, as Smooth Points and
# the Cusp and Smooth items of the right-click menu do
click_widget("autoKeyingEnabledButton")
wait_idle()
check(not find_widget("autoKeyingEnabledButton").isChecked(), "the auto-keying button is still checked")
for _ in range(6):
    if point_tool() == "Cusp Points Tool":
        break
    NatronGuiTest.sendKey("Viewer1", "D")
    wait_idle()
check(point_tool() == "Cusp Points Tool", "D does not select Cusp Points: %r" % point_tool())
before = tangent_lengths(curve, 1)
click_at(*SQUARE[1])
cusped = tangent_lengths(curve, 1)
print("Cusp Points without auto-keying: tangent lengths %r -> %r" % (before, cusped))
check(all(c <= 0.9 * b + 1e-6 for c, b in zip(cusped, before)),
      "a click with Cusp Points and auto-keying off: tangent lengths %r -> %r" % (before, cusped))
undo("Viewer1")
check_lengths(tangent_lengths(curve, 1), before, "undo of Cusp Points without auto-keying")
redo("Viewer1")
check_lengths(tangent_lengths(curve, 1), cusped, "redo of Cusp Points without auto-keying")
