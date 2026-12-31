# The Clone brush of RotoPaint (#2316): C selects the Clone tool; a drag with Ctrl held sets the clone offset (from
# the source to where the brush paints, as a user does); a stroke then paints the source there: here the opaque square
# of the input, cloned onto its grey part. The stroke is one undo step (Ctrl+Z removes it and its paint, redo brings
# it back).
import time

import NatronGuiTest
from natrontest import *

ROTO = "fr.inria.built-in.Roto"
ROTOPAINT = "fr.inria.built-in.RotoPaint"
require_plugin(GENERATOR)
# the strokes are made of openfx-misc nodes (RotoDrawableItem::createNodes())
require_plugin("net.sf.openfx.MergePlugin")
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
cx, cy = rod_center(gen)
# the input: grey, with an opaque square of 120 pixels left of the centre (a Roto shape, in the alpha)
SOURCE = (cx - 200, cy)
square = app.createNode(ROTO)
square.connectInput(0, gen)
square.getRotoContext().createRectangle(SOURCE[0] - 60, SOURCE[1] + 60, 120, 1)  # its top-left corner
paint = app.createNode(ROTOPAINT)
paint.connectInput(0, square)
viewer.connectInput(0, paint)
open_settings_panel(paint)
# room for the stroke on a small screen, as in test_rotopaint_back_to_back_strokes.py
give_viewer_room()
fit_viewer()
context = paint.getRotoContext()
# the alpha channel, in grey: the Roto square is in the alpha of its output (opaque over the alpha 0.5 of the grey)
NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
GREY = srgb8(0.5)
TARGET = (cx + 200, cy)
DELTA = (TARGET[0] - SOURCE[0], TARGET[1] - SOURCE[1])
# the pen events are at whole screen pixels (see test_rotopaint_strokes.py)
TOL = max(2.0, 2.5 / app.getViewer("Viewer1").getZoom())


def shown(px, py):
    """The alpha displayed at (px, py), the pointer away from it: the paint tools draw the brush under the pointer."""
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy - 300, "none")
    return displayed_red(px, py)


check(shown(*SOURCE) == 255, "the opaque square of the input: %d" % shown(*SOURCE))
check_close(shown(*TARGET), GREY, 3, "the grey input where the clone paints")

select_roto_tool("C", "Clone Tool")
# Ctrl+drag from the source to the target: the clone offset
NatronGuiTest.keyEvent("Viewer1", "press", "Ctrl")
NatronGuiTest.drag("Viewer1", SOURCE[0], SOURCE[1], TARGET[0], TARGET[1], steps=10, modifiers="Ctrl")
NatronGuiTest.keyEvent("Viewer1", "release", "Ctrl")
wait_idle()
check(roto_items(context) == [], "the Ctrl+drag of the clone offset painted %r"
      % [i.getScriptName() for i in roto_items(context)])
check_close(shown(*TARGET), GREY, 3, "the Ctrl+drag of the clone offset changed the image")

# a short stroke at the target clones the opaque square there; its points come 15 ms apart, as a user's do (every
# 8 to 16 ms): the stroke keeps their times (RotoStrokeItem::appendPoint(), which raises a gap below 10 ms to 10 ms)
x0, x1 = TARGET[0] - 20, TARGET[0] + 20
NatronGuiTest.penEvent("Viewer1", "move", x0, TARGET[1], "none")
NatronGuiTest.penEvent("Viewer1", "press", x0, TARGET[1])
for i in range(1, 9):
    time.sleep(0.015)
    NatronGuiTest.penEvent("Viewer1", "move", x0 + (x1 - x0) * i / 8., TARGET[1], "none")
NatronGuiTest.penEvent("Viewer1", "release", x1, TARGET[1])
wait_idle()
items = roto_items(context)
check(len(items) == 1, "the clone stroke made %d items" % len(items))
stroke = items[0]
check(stroke.getScriptName().startswith("Clone"), "the clone stroke made %s" % stroke.getScriptName())
translate = stroke.getParam("cloneTranslate")
check(translate is not None, "the clone stroke has no cloneTranslate parameter")
got = (translate.getValue(0), translate.getValue(1))
print("clone translate %r, the drag %r" % (got, DELTA))
check_close(got[0], DELTA[0], TOL, "the clone translation x")
check_close(got[1], DELTA[1], TOL, "the clone translation y")
cloned = shown(*TARGET)
print("displayed at the target: %d (grey %d), zoom %g" % (cloned, GREY, app.getViewer("Viewer1").getZoom()))
check(cloned > GREY + 40, "the clone stroke did not paint the opaque source: %d" % cloned)
check_close(shown(TARGET[0], TARGET[1] + 150), GREY, 3, "away from the clone stroke")
check(shown(*SOURCE) == 255, "the clone stroke changed its source")

undo("Viewer1")
check(roto_items(context) == [], "undo of the clone stroke left %d items" % len(roto_items(context)))
check_close(shown(*TARGET), GREY, 3, "the clone paint after its undo")
redo("Viewer1")
check(len(roto_items(context)) == 1, "redo of the clone stroke: %d items" % len(roto_items(context)))
check(shown(*TARGET) > GREY + 40, "the clone stroke is not painted after its redo")
