# Natron exits cleanly when it quits less than 3 s after a Write render started, while the render still runs. 3 s
# after the start, the progress panel's timer shows the panel (ProgressTaskInfo::onShowProgressPanelTimerTimeout()):
# once the window was closing (Gui::notifyGuiClosing()), it ran with a null Gui and crashed, because the progress
# panel, in no pane until a render first shows it, kept its Gui pointer. The quit lasts a few milliseconds:
# holdQuitAfterGuiClosing() makes it last 3.5 s before the project is closed, so that the timer can fire there, and the
# region of definition of the render's first frame takes 6 s (OverlayDrag's "rodDelay").
# The crash itself depends on timing: without the fix, this script crashed Natron in 4 of 13 runs on Linux (with the
# render action delayed instead, in 0 of 10; with both delays, in 1 of 10). What fails without the fix in every run is
# the check that the harness makes at every quit of a GUI test (GuiTest::checkPanelsAtGuiClosing()): once the window
# is closing, no registered panel may still have the Gui.
import atexit
import os
import shutil
import tempfile
import time

import NatronGuiTest
from natrontest import *

QtCore = qt_modules()[0]

DRAG = "net.natron.test.OverlayDrag"
WRITER = "fr.inria.openfx.WritePNG"
require_plugin(GENERATOR)
require_plugin(DRAG)
require_plugin(WRITER)

FRAMES = (1, 200)

outDir = tempfile.mkdtemp(prefix="natron-exit-write-render-")
# the render is aborted at the quit: remove its files when Python ends, after it
atexit.register(shutil.rmtree, outDir, ignore_errors=True)

app.getProjectParam("frameRange").set(FRAMES[0], FRAMES[-1])
gen = app.createNode(GENERATOR)
check(gen is not None, "createNode(%s) failed" % GENERATOR)
node = app.createNode(DRAG)
check(node is not None, "createNode(%s) failed" % DRAG)
for i in range(node.getMaxInputCount()):
    node.disconnectInput(i)
check(node.connectInput(0, gen), "could not connect %s" % node.getScriptName())
# 1 ms: each frame goes through the plug-in's render (0 would make it an identity)
node.getParam("delay").setValue(1)
write = app.createNode("fr.inria.built-in.Write")
check(write is not None, "createNode(fr.inria.built-in.Write) failed")
check(write.connectInput(0, node), "could not connect the Write node")
write.getParam("filename").set(os.path.join(outDir, "f_###.png"))
wait_idle(60.0)
node.getParam("rodDelay").setValue(6000)
wait_idle(60.0)

# the Render button: a render with its task in the progress panel, whose timer shows the panel 3 s later
start = time.monotonic()
write.getParam("startRender").trigger()
check(wait_until(NatronGuiTest.isRendering, 5.0, step=QtCore.QCoreApplication.processEvents),
      "the Write render did not start")
elapsed = time.monotonic() - start
if elapsed >= 2.0:
    NatronGuiTest.skip("the script took %.1f s to reach its end after the render start, too close to the 3 s of the "
                       "progress panel's timer" % elapsed)
NatronGuiTest.holdQuitAfterGuiClosing(3.5)
check(NatronGuiTest.isRendering(), "the Write render no longer runs at the end of the script")
print("the script ends %.1f s after the render start" % elapsed)
