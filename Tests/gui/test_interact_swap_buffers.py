# An interact that calls interactSwapBuffers (OfxInteractSuiteV1) in its Draw action doesn't make the host repaint
# forever. "A parameter's interact draw function will have full responsibility for drawing the interact, including
# clearing the background and swapping buffers" (ofxInteracts.rst); an overlay "should never swap buffers, that is for
# the host to do", but may. Natron's OpenGL widgets present their frame when their paint ends: a swap requested
# during the paint is that one, and asking for another paint then (update()) drew the interact again, which swapped
# again, and so on, in the viewer (the overlay) and in the curve widget of a parametric parameter (its background
# interact), while the GUI was idle. A swap outside a paint still asks for one. net.natron.test.GuiConformance
# (Tests/OfxTestPlugin/NatronTestPluginGuiConformance.cpp) swaps in the Draw action of both, and counts them; its
# "swap" button swaps outside the Draw action.
import time

import NatronGuiTest
from natrontest import *

PLUGIN = "net.natron.test.GuiConformance"
IDLE = 2.0  # seconds of idle GUI during which the draws are counted
MAX_DRAWS = 5  # a few redraws (a resize, a late event), not one per frame
require_plugin(GENERATOR)
require_plugin(PLUGIN)

gen = app.createNode(GENERATOR)
node = app.createNode(PLUGIN)
check(node is not None, "createNode(%s) failed" % PLUGIN)
node.disconnectInput(0)
check(node.connectInput(0, gen), "could not connect %s" % node.getScriptName())
viewer = viewer_node(app)
viewer.disconnectInput(0)
check(viewer.connectInput(0, node), "could not connect the viewer")
open_settings_panel(node)
fit_viewer()
wait_idle(60.0)
check(test_plugin_counter("GuiConformance.overlayDraw") > 0, "the overlay was not drawn")
check(test_plugin_counter("GuiConformance.backgroundDraw") > 0, "the background interact was not drawn")

for name in ("overlayDraw", "backgroundDraw"):
    set_test_plugin_counter("GuiConformance." + name, 0)
deadline = time.monotonic() + IDLE
while time.monotonic() < deadline:
    NatronGuiTest.waitIdle(0.2)
draws = dict((name, test_plugin_counter("GuiConformance." + name)) for name in ("overlayDraw", "backgroundDraw"))
print("draws in %g s of idle GUI: %r" % (IDLE, draws))
check(draws["overlayDraw"] <= MAX_DRAWS,
      "the viewer drew the overlay %d times in %g s of idle GUI: it repaints after each swap" % (draws["overlayDraw"], IDLE))
check(draws["backgroundDraw"] <= MAX_DRAWS,
      "the curve widget drew the background interact %d times in %g s of idle GUI: it repaints after each swap"
      % (draws["backgroundDraw"], IDLE))

# a swap outside the Draw action (from the "swap" button) still draws both interacts again
node.getParam("swap").trigger()
for name, what in (("overlayDraw", "the viewer did not redraw the overlay"),
                   ("backgroundDraw", "the curve widget did not redraw the background interact")):
    check(wait_until(lambda: test_plugin_counter("GuiConformance." + name) > draws[name], 10.0),
          "after a swap outside the Draw action, %s" % what)
