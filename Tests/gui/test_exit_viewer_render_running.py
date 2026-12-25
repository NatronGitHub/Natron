# Natron exits cleanly when the script ends while a viewer render is still running. The quit at the end of
# a script (and natron.quit()) first stops the render engines without waiting: the viewer's scheduler thread
# stops at once, while the render it started on the global thread pool goes on. The wait that came later
# found the thread stopped and did not wait for that render, and the project and the application were
# deleted under it: it crashed in the viewer's render code, reading the application (SIGSEGV).
import time

import NatronGuiTest
from natrontest import *

QtCore = qt_modules()[0]

DRAG = "net.natron.test.OverlayDrag"  # its getRegionOfDefinition off the main thread takes "rodDelay" milliseconds
require_plugin(GENERATOR)
require_plugin(DRAG)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
check(gen is not None, "createNode(%s) failed" % GENERATOR)
node = app.createNode(DRAG)
check(node is not None, "createNode(%s) failed" % DRAG)
for i in range(node.getMaxInputCount()):
    node.disconnectInput(i)
check(node.connectInput(0, gen), "could not connect %s" % node.getScriptName())
viewer.disconnectInput(0)
check(viewer.connectInput(0, node), "could not connect the viewer")
node.getParam("delay").setValue(1)  # (0: an identity, which renders nothing)
wait_idle(60.0)
# a viewer render whose region of definition takes 6 s, then asks the host for the project's size, started by the
# change; then a newer render, which doesn't wait, so that the viewer stops waiting for the first one: the script ends
# while that one, on the thread pool, is still in the plug-in
ROD_DELAY = 6.0
rod_delay = node.getParam("rodDelay")
rod_delay.setValue(int(ROD_DELAY * 1000))
start = time.monotonic()
check(wait_until(NatronGuiTest.isRendering, 5.0, step=QtCore.QCoreApplication.processEvents),
      "no render after the change")
time.sleep(0.5)  # (in the plug-in now)
rod_delay.setValue(0)
NatronGuiTest.waitIdle(1.0)  # wait 1 s for the newer render (False: the first one still runs)
elapsed = time.monotonic() - start
if elapsed >= ROD_DELAY - 1.0:
    # a slow machine, not a failure of Natron: the first render may be over before the script ends
    NatronGuiTest.skip("the script took %.1f s to reach its end, too close to the first render's %g s"
                       % (elapsed, ROD_DELAY))
check(NatronGuiTest.isRendering(), "no render runs at the end of the script")
print("the script ends %.1f s into the first render, which runs" % elapsed)
