# Regression test for #2491: Natron exits cleanly when it quits right after a playback was stopped. K arms a 200 ms
# timer of the viewer (the player buttons), and the node graph has its own periodic timers: once the window is closing
# (Gui::notifyGuiClosing()), their slots ran with a null Gui and crashed. The quit window is a few milliseconds long
# on a fast machine: holdQuitAfterGuiClosing() widens it, so that the timers fire in it.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

FIRST, LAST = 1, 10
app.getProjectParam("frameRange").set(FIRST, LAST)
viewer = viewer_node(app)
v = app.getViewer("Viewer1")
v.setFrameRange(FIRST, LAST)
gen = app.createNode(GENERATOR)
check(gen is not None, "createNode(%s) failed" % GENERATOR)
viewer.connectInput(0, gen)
v.seek(FIRST)
wait_idle()

# play (L) a few frames, then stop (K)
NatronGuiTest.sendKey("Viewer1", "L")
try:
    played = wait_until(lambda: v.getCurrentFrame() >= FIRST + 3, 20, step=lambda: NatronGuiTest.waitIdle(0.05, 0.0))
finally:
    NatronGuiTest.sendKey("Viewer1", "K")
check(played, "the playback did not reach frame %d: at frame %d" % (FIRST + 3, v.getCurrentFrame()))
print("stopped at frame %d" % v.getCurrentFrame())

# the test ends now, within the 200 ms of the timer that K armed, and the quit processes the events for 0.5 s once
# the window is closing: Natron must exit with status 0
NatronGuiTest.holdQuitAfterGuiClosing(0.5)
