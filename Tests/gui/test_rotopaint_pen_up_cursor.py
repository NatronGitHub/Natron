# The cursor after the pen-up of a RotoPaint stroke, when the viewers are drawn while the pen-up waits for the neat
# render of the stroke (RotoContext::evaluateNeatStrokeRender(), which serves the events meanwhile). The pen-up shows
# the busy cursor while it waits, then the cursor of the tool (a cross). A draw of the overlay during the wait ended
# its own "interact action", and the outer one with it: the pen-up could no longer set the cursor, which stayed busy.
# A draw in a second viewer also left the overlay with that viewer, which got the cursor instead.
# The neat render waits in net.natron.test.GatedRender, downstream of the RotoPaint node, until a timer of this script,
# which also redraws both viewers, lets it go on.
import time

import NatronGuiTest
from natrontest import *

ROTOPAINT = "fr.inria.built-in.RotoPaint"
GATED = "net.natron.test.GatedRender"
require_plugin(GENERATOR)
require_plugin(GATED)
# the strokes are made of openfx-misc nodes (RotoDrawableItem::createNodes())
require_plugin("net.sf.openfx.MergePlugin")
require_plugin("net.sf.openfx.RotoPlugin")
QtCore, QtGui, QtWidgets = qt_modules()

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
cx, cy = rod_center(gen)
paint = app.createNode(ROTOPAINT)
paint.connectInput(0, gen)
gated = app.createNode(GATED)
gated.connectInput(0, paint)
set_test_plugin_counter("GatedRender.go", 1)
set_test_plugin_counter("GatedRender.waitTimeout", 0)
viewer.connectInput(0, gated)
viewer2 = app.createNode("fr.inria.built-in.Viewer")
viewer2.connectInput(0, gated)
open_settings_panel(paint)
fit_viewer()
wait_idle()


def gl_widget(name):
    found = [w for w in all_widgets() if w.objectName() == name and w.metaObject().className().endswith("ViewerGL")]
    check(len(found) == 1, "%d ViewerGL named %s" % (len(found), name))
    return found[0]


gl1 = gl_widget("Viewer1")
gl2 = gl_widget(viewer2.getScriptName())
fired = []


def go():
    """During the wait of the pen-up, once the neat render is in GatedRender: draw both viewers (the second one last),
    then let the neat render go on. Polls every 50 ms, for 8 s at most (GatedRender gives up after 10 s)."""
    if test_plugin_counter("GatedRender.inRender") != 1 and time.monotonic() < deadline:
        QtCore.QTimer.singleShot(50, go)
        return
    gl1.repaint()
    gl2.repaint()
    fired.append(test_plugin_counter("GatedRender.inRender"))
    set_test_plugin_counter("GatedRender.go", 1)


# a brush stroke (the default tool of RotoPaint), whose neat render waits until go() runs
NatronGuiTest.penEvent("Viewer1", "move", cx - 100, cy, "none")
NatronGuiTest.penEvent("Viewer1", "press", cx - 100, cy, "left")
for i in range(1, 11):
    NatronGuiTest.penEvent("Viewer1", "move", cx - 100 + 20 * i, cy, "none")
wait_idle()
set_test_plugin_counter("GatedRender.inRender", 0)
set_test_plugin_counter("GatedRender.go", 0)
deadline = time.monotonic() + 8.
QtCore.QTimer.singleShot(50, go)
NatronGuiTest.penEvent("Viewer1", "release", cx + 100, cy, "left")
check(fired == [1], "the timer did not run while the pen-up waited for the neat render in GatedRender: %r" % fired)
check(not NatronGuiTest.neatRenderPending(paint.getScriptName()), "the pen-up returned before its neat render was done")
shape1 = gl1.cursor().shape()
shape2 = gl2.cursor().shape()
print("cursors after the pen-up: %r in Viewer1, %r in %s" % (shape1, shape2, viewer2.getScriptName()))
check(shape1 == QtCore.Qt.CrossCursor, "the cursor of the viewer of the stroke after the pen-up: %r" % shape1)
check(shape2 != QtCore.Qt.BusyCursor, "the other viewer kept the busy cursor")
wait_idle()
check(test_plugin_counter("GatedRender.waitTimeout") == 0, "a render of GatedRender waited 10 s")
