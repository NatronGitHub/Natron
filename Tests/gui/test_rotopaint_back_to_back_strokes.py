# Clone strokes of RotoPaint painted back to back, the next pen-down at once after the pen-up: the pen-up waits for
# the neat render of its stroke (RotoContext::evaluateNeatStrokeRender()), so that the next stroke starts after it.
# The render request of the viewer was only posted, and the wait returned at once: the next stroke started while the
# neat render of the previous one was pending or running, and the neat render then missed its stroke. Each stroke
# clones the opaque square of the input onto its grey part.
# Without the wait, the displayed pixels can still be right in the end (the neat render of the last stroke renders
# them all): the check of NatronGuiTest.neatRenderPending() after each pen-up is what fails then. The pixel checks
# catch a neat render of an unfinished stroke (the pen-up finishes the stroke before its neat render).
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
# the input: grey, with an opaque square of 120 pixels left of the centre (a Roto shape, in the alpha), as in
# test_rotopaint_clone.py
SOURCE = (cx - 200, cy)
square = app.createNode(ROTO)
square.connectInput(0, gen)
square.getRotoContext().createRectangle(SOURCE[0] - 60, SOURCE[1] + 60, 120, 1)  # its top-left corner
paint = app.createNode(ROTOPAINT)
paint.connectInput(0, square)
viewer.connectInput(0, paint)
open_settings_panel(paint)
# room for the strokes on a small screen: at 1024x768, the fitted image is zoomed out to 0.11 to 0.13 and rendered at
# an eighth or a quarter of its size. The soft brush is opaque only a few pixels around the middle of its stroke, which
# then displays below 255, by how much depending on where the stroke falls on the pixel grid of that render: under
# Xvfb at 1024x720, 224 on a stroke at the target, for one stroke as for three, with or without waits between them,
# and again after a render without the cache (test_rotopaint_clone.py, the same). With the room, the zoom is about 0.3.
give_viewer_room()
fit_viewer()
context = paint.getRotoContext()
# the alpha channel, in grey
NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
GREY = srgb8(0.5)
TARGET = (cx + 200, cy)


def shown(px, py):
    """The alpha displayed at (px, py), the pointer away from it: the paint tools draw the brush under the pointer."""
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy - 300, "none")
    return displayed_red(px, py)


select_roto_tool("C", "Clone Tool")
# Ctrl+drag from the source to the target: the clone offset
NatronGuiTest.keyEvent("Viewer1", "press", "Ctrl")
NatronGuiTest.drag("Viewer1", SOURCE[0], SOURCE[1], TARGET[0], TARGET[1], steps=10, modifiers="Ctrl")
NatronGuiTest.keyEvent("Viewer1", "release", "Ctrl")
wait_idle()
check(roto_items(context) == [], "the Ctrl+drag of the clone offset painted %r"
      % [i.getScriptName() for i in roto_items(context)])

# three short strokes, one below the other, with no wait between them: each clones a row of the square. When the
# pen-up of a stroke returns, its neat render is done, before the next pen-down
ROWS = (-40, 0, 40)
for dy in ROWS:
    NatronGuiTest.drag("Viewer1", TARGET[0] - 20, TARGET[1] + dy, TARGET[0] + 20, TARGET[1] + dy, steps=8)
    check(not NatronGuiTest.neatRenderPending(paint.getScriptName()),
          "the pen-up of the stroke at dy=%d returned before its neat render was done" % dy)
wait_idle()
items = roto_items(context)
check(len(items) == len(ROWS), "the %d clone strokes made %d items" % (len(ROWS), len(items)))
zoom = app.getViewer("Viewer1").getZoom()
for dy in ROWS:
    cloned = shown(TARGET[0], TARGET[1] + dy)
    print("displayed on the stroke at dy=%d: %d (grey %d), zoom %g" % (dy, cloned, GREY, zoom))
    check(cloned > GREY + 40, "the clone stroke at dy=%d did not paint the opaque source: %d" % (dy, cloned))
check_close(shown(TARGET[0], TARGET[1] + 150), GREY, 3, "away from the clone strokes")
check(shown(*SOURCE) == 255, "the clone strokes changed their source")
