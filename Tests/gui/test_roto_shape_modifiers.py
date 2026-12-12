# The modifier keys of the Ellipse and Rectangle tools of Roto (#2316): a drag draws the shape from the corner where
# it starts; with Ctrl held, from its centre; with Shift held, a circle or a square (as wide as the drag is high);
# with both, a circle or a square around the start of the drag. The keys are held as a user does: a key press
# before the drag and a key release after it (the Roto overlay counts the modifier keys from its key events). Each
# shape is undone (Ctrl+Z) and redone, and the rendered alpha shows it.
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


def points(curve):
    return [tuple(curve.getControlPointPosition(i, 1)[:2]) for i in range(curve.getNumControlPoints())]


def bbox(curve):
    xs = [p[0] for p in points(curve)]
    ys = [p[1] for p in points(curve)]
    return min(xs), min(ys), max(xs), max(ys)


def alpha_at(px, py):
    app.getViewer("Viewer1").redraw()
    wait_idle()
    return NatronGuiTest.getDisplayedPixel("Viewer1", px, py)[0]


def drag_with(keys, x0, y0, x1, y1):
    """A drag in the viewer while the modifier keys (e.g. ["Ctrl", "Shift"]) are held."""
    mods = "+".join(keys)
    held = []
    for k in keys:
        held.append(k)
        NatronGuiTest.keyEvent("Viewer1", "press", k, "+".join(held[:-1]))
    NatronGuiTest.drag("Viewer1", x0, y0, x1, y1, steps=6, modifiers=mods)
    for k in reversed(keys):
        held.remove(k)
        NatronGuiTest.keyEvent("Viewer1", "release", k, "+".join(held))
    wait_idle()


def delete_all():
    NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
    NatronGuiTest.sendKey("Viewer1", "Backspace")
    wait_idle()
    check(roto_items(context) == [], "Ctrl+A, Backspace left %d items" % len(roto_items(context)))


NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
outside = alpha_at(cx, cy)

# a drag from (cx, cy) to (cx + 120, cy + 60), and where each modifier puts the shape:
# none: from the start to the end; Ctrl: centred on the start; Shift: as wide as high (60), from the start;
# Ctrl+Shift: a square of half side 60 centred on the start
X0, Y0, X1, Y1 = cx, cy, cx + 120, cy + 60
CASES = [
    ([], (X0, Y0, X1, Y1)),
    (["Ctrl"], (X0 - 120, Y0 - 60, X1, Y1)),
    (["Shift"], (X0, Y0, X0 + 60, Y1)),
    (["Ctrl", "Shift"], (X0 - 60, Y0 - 60, X0 + 60, Y1)),
]

# V: the shape tools (after a shape is drawn, the selection tool is the current one)
for tool in ("Ellipse", "Rectangle"):
    for keys, expected in CASES:
        select_roto_tool("V", tool + " Tool")
        what = "%s with %s" % (tool, "+".join(keys) or "no modifier")
        drag_with(keys, X0, Y0, X1, Y1)
        items = roto_items(context)
        check(len(items) == 1, "%s made %d items" % (what, len(items)))
        shape = items[0]
        check(shape.getScriptName().startswith(tool), "%s made %s" % (what, shape.getScriptName()))
        got = bbox(shape)
        print("%s: bounding box %r, expected %r" % (what, got, expected))
        for g, e, side in zip(got, expected, ("left", "bottom", "right", "top")):
            check_close(g, e, TOL, "%s: the %s" % (what, side))
        # the centre of the shape is inside it
        mx, my = (expected[0] + expected[2]) / 2., (expected[1] + expected[3]) / 2.
        check(alpha_at(mx, my) == 255, "%s: the inside of the shape is not opaque" % what)
        undo("Viewer1")
        check(roto_items(context) == [], "%s: undo left %d items" % (what, len(roto_items(context))))
        check(alpha_at(mx, my) == outside, "%s: the shape is still rendered after its undo" % what)
        redo("Viewer1")
        check(len(roto_items(context)) == 1, "%s: redo made %d items" % (what, len(roto_items(context))))
        redone = bbox(roto_items(context)[0])
        for g, e, side in zip(redone, expected, ("left", "bottom", "right", "top")):
            check_close(g, e, TOL, "%s: the %s after redo" % (what, side))
        check(alpha_at(mx, my) == 255, "%s: the shape is not rendered after its redo" % what)
        delete_all()
