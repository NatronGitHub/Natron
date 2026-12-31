# The pen-up of a paint stroke shows the neat render of the whole view, also when a preview of the stroke that was
# requested before it still waits for its turn, and is displayed just before. The previews got their age when they
# started, not when they were requested: the neat render was then older than that preview, and was dropped.
# Pull request: https://github.com/NatronGitHub/Natron/pull/3419
# The pen-up drops the previews that wait, unless the renders are already being aborted: here the viewer pans during the
# stroke, which aborts them. A preview updates only the image around the stroke: the part of the image that the pan
# reveals comes with the neat render, and stayed black without it. The renders wait in net.natron.test.GatedRender
# (Tests/OfxTestPlugin/NatronTestPluginGatedRender.cpp), when the view shows the pixel (32, 32) of the image, until a
# timer of this script, during the pen-up, lets them go on.
import time

import NatronGuiTest
from natrontest import *

ROTOPAINT = "fr.inria.built-in.RotoPaint"
GATED = "net.natron.test.GatedRender"
# the strokes are made of openfx-misc nodes (RotoDrawableItem::createNodes())
require_plugin(GENERATOR, GATED, "net.sf.openfx.MergePlugin", "net.sf.openfx.RotoPlugin")
QtCore = qt_modules()[0]
X, Y = 200, 80  # the centre of the view: near the corner of the image, for GatedRender
PAN = 60

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
gen = app.createNode(GENERATOR)
paint = app.createNode(ROTOPAINT)
gated = app.createNode(GATED)  # its image is grey, whatever the paint
check(paint.connectInput(0, gen) and gated.connectInput(0, paint), "the nodes are not connected")
set_test_plugin_counter("GatedRender.go", 1)
set_test_plugin_counter("GatedRender.waitTimeout", 0)
viewer.connectInput(0, gated)
open_settings_panel(paint)
give_viewer_room()  # on a small screen too, the view must show the pixel (32, 32)
v.setZoom(1.)
v.setCenter(X, Y)
wait_idle()
right = 2 * X - v.widgetToCanvas(0, 0).x


def serve_events(condition=lambda: False, seconds=0.3):
    """Process the events until condition() is true, for this time at most."""
    end = time.monotonic() + seconds
    while not condition() and time.monotonic() < end:
        NatronGuiTest.waitIdle(0.01, 0.0)
    return condition()


def check_grey(x, what):
    """Check that the viewer displays the image of GatedRender at x."""
    red = displayed_red(x, Y)
    check(abs(red - srgb8(0.5)) <= 3, "%s: %d is displayed at x = %g, expected %d" % (what, red, x, srgb8(0.5)))


check_grey(right - 5, "before the stroke")
# the first preview waits in GatedRender
set_test_plugin_counter("GatedRender.inRender", 0)
set_test_plugin_counter("GatedRender.go", 0)
NatronGuiTest.penEvent("Viewer1", "move", X - 100, Y, "none")
NatronGuiTest.penEvent("Viewer1", "press", X - 100, Y, "left")
NatronGuiTest.penEvent("Viewer1", "move", X - 80, Y, "none")
check(serve_events(lambda: test_plugin_counter("GatedRender.inRender") == 1, 8), "no preview is rendering")
# the pan aborts the renders; the next previews are requested while the first one ends
v.setCenter(X + PAN, Y)
serve_events()
NatronGuiTest.penEvent("Viewer1", "move", X + 50, Y, "none")
serve_events()
QtCore.QTimer.singleShot(300, lambda: set_test_plugin_counter("GatedRender.go", 1))
NatronGuiTest.penEvent("Viewer1", "release", X + 50, Y, "left")
wait_idle()
check_grey(X, "on the stroke")
check_grey(right + PAN - 5, "the part of the image that the pan reveals")
check(test_plugin_counter("GatedRender.waitTimeout") == 0, "a render of GatedRender waited 10 s")
