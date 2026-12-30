# Regression test: Node Graph's Select All (app.selectAllNodes() and Ctrl+A), Select All Visible (Ctrl+Shift+A) and
# Edit > Select Similar Nodes select the nodes while the Node Graph's window is not the active one, for example while a
# script runs from a floating Script Editor. They tested QGraphicsItem::isActive(), which is false in a window that
# isn't active, so they selected nothing there. The test sends the node graph the WindowDeactivate that Qt sends to the
# widgets of a window when another window becomes active, and checks that the graph's scene is then inactive.
import NatronGuiTest
from natrontest import *

QtCore, _, QtWidgets = qt_modules()

require_plugin(GENERATOR)

dots = [dot("Dot%d" % i, 150 * i, 0) for i in range(2)]
gen = app.createNode(GENERATOR)
gen.setPosition(0, 200)
everything = sorted(n.getScriptName() for n in app.getChildren())  # the Viewer of a new project too
wait_idle()

# find_widgets() keeps the wrappers: freeing that of the view would invalidate the wrapper of its scene
views = find_widgets(lambda w: w.objectName() == "nodeGraph")
check(len(views) == 1 and isinstance(views[0], QtWidgets.QGraphicsView), "the project's node graph: %r" % views)
view = views[0]
scene = view.scene()
# a click activates the scene once, as in an active window (NatronGuiTest's synthetic activation), and F frames the
# nodes, so that they are all in the visible part
click("NodeGraph", -300, -100)
NatronGuiTest.sendKey("NodeGraph", "F")
wait_idle()
check(scene.isActive(), "a click did not activate the scene of the node graph")
# another window becomes active. The scene counts its activations (the harness's synthetic one, and the window's if
# the window system activated it): deactivate it until it is inactive
for _ in range(3):
    if not scene.isActive():
        break
    QtWidgets.QApplication.sendEvent(view.viewport(), QtCore.QEvent(QtCore.QEvent.WindowDeactivate))
    wait_idle()
check(not scene.isActive(), "the scene of the node graph is still active")


def check_selected(want, what):
    check(selected_names() == want, "%s, the window inactive: %r, not %r" % (what, selected_names(), want))
    check(not scene.isActive(), "%s activated the scene of the node graph" % what)


app.clearSelection()
app.selectAllNodes()
wait_idle()
check_selected(everything, "app.selectAllNodes()")
for key in ("Ctrl+A", "Ctrl+Shift+A"):
    app.clearSelection()
    NatronGuiTest.sendKey("NodeGraph", key)
    wait_idle()
    check_selected(everything, key)
app.clearSelection()
app.selectNode(dots[0], False)
NatronGuiTest.setDialogAnswers(["Edit/Select Similar Nodes"])
click("NodeGraph", *node_center(dots[0]), button="right")
wait_idle()
check_selected(sorted(d.getScriptName() for d in dots), "Select Similar Nodes from a Dot")
