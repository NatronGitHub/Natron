# The keyboard focus of the viewer overlays: "An interact instance should be issued a gain focus action before any
# key or pen actions are issued, and a lose focus action when it goes" (ofxInteracts.rst). Focus means the keyboard
# focus of the viewer's widget tree (the viewer tab, its OpenGL widget and its other children): a hover sends pen
# motions without it, and the click that gives the viewer the focus sends GainFocus before its pen down. The overlay
# of net.natron.test.OverlayFocus (Tests/OfxTestPlugin/NatronTestPluginOverlayFocus.cpp) counts its focus actions
# and the actions out of order. Checked here:
# - an overlay that appears while the viewer has the focus (its node enabled) gets GainFocus then;
# - a key in the viewer tab (not its OpenGL widget) comes after GainFocus;
# - a focus change in the middle of a drag sends LoseFocus after the pen up of the drag, not before;
# - with two viewers, the one interact of each overlay gets the LoseFocus of one viewer before the GainFocus of the
#   other, also when the focus goes to the other one during a drag;
# - an overlay that appears while the viewer's window is not the active one gets GainFocus only when the window is
#   activated again, with the others;
# - the overlays that have the focus from a viewer get LoseFocus when the viewer is deleted.
import NatronGuiTest
from natrontest import *

FOCUS = "net.natron.test.OverlayFocus"
require_plugin(GENERATOR)
require_plugin(FOCUS)

ERRORS = ("actionWithoutFocus", "gainWithFocus", "loseWithoutFocus", "loseDuringDrag")
COUNTERS = ("gain", "lose", "focused") + tuple("error." + e for e in ERRORS)


def focus_node(source):
    n = app.createNode(FOCUS)
    check(n is not None, "createNode(%s) failed" % FOCUS)
    for i in range(n.getMaxInputCount()):
        n.disconnectInput(i)
    check(n.connectInput(0, source), "could not connect %s" % n.getScriptName())
    return n


# Generator -> first -> second -> Viewer1: both overlays are on the viewer's render path
viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
first = focus_node(gen)
second = focus_node(first)
viewer.disconnectInput(0)
check(viewer.connectInput(0, second), "could not connect the viewer")
open_settings_panel(first)
open_settings_panel(second)
second.getParam("disableNode").setValue(True)  # enabled below, while the viewer has the focus
wait_idle(60.0)
fit_viewer()  # (a key in the viewer, which gets the focus)
cx, cy = rod_center(gen)


def counter(name):
    return test_plugin_counter("OverlayFocus." + name)


def check_focus(what, gains, loses, focused):
    print("%s: %d GainFocus, %d LoseFocus, %d overlays with the focus" % (what, counter("gain"), counter("lose"), counter("focused")))
    for error in ERRORS:
        check(counter("error." + error) == 0, "%s: OverlayFocus.error.%s is %d" % (what, error, counter("error." + error)))
    check(counter("gain") == gains, "%s: %d GainFocus, not %d" % (what, counter("gain"), gains))
    check(counter("lose") == loses, "%s: %d LoseFocus, not %d" % (what, counter("lose"), loses))
    check(counter("focused") == focused, "%s: %d overlays have the focus, not %d" % (what, counter("focused"), focused))


def pen(target, kind, x, y):
    NatronGuiTest.penEvent(target, kind, x, y)
    wait_idle()


def shift(target):
    """Shift pressed and released in target, which takes the keyboard focus."""
    NatronGuiTest.keyEvent(target, "press", "Shift")
    NatronGuiTest.keyEvent(target, "release", "Shift")
    wait_idle()


def focus_node_graph():
    """A click in an empty part of the node graph, which takes the focus from the viewer."""
    x, y = node_center(gen)
    click("NodeGraph", x - 1000, y - 1000)


def viewer_tab(name):
    """The viewer tab (not its OpenGL widget, which NatronGuiTest finds by the viewer name)."""
    tabs = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerTab" and w.objectName() == name)
    check(len(tabs) == 1, "%d viewer tabs named %s" % (len(tabs), name))
    return tabs[0]


# start without the focus
focus_node_graph()
for name in COUNTERS:
    set_test_plugin_counter("OverlayFocus." + name, 0)

# a hover needs no focus
pen("Viewer1", "move", cx, cy)
check_focus("hover without the focus", 0, 0, 0)
pen("Viewer1", "move", cx + 10, cy)
check_focus("hover without the focus", 0, 0, 0)

# the click that gives the focus: GainFocus, then the pen down
click("Viewer1", cx, cy)
check_focus("click in the viewer", 1, 0, 1)

# an overlay that appears while the viewer has the focus gets it then (without a click or a key, which would move the
# focus)
second.getParam("disableNode").setValue(False)
wait_idle()
check_focus("node enabled while the viewer has the focus", 2, 0, 2)
pen("Viewer1", "move", cx + 20, cy)
check_focus("pen motion after the node was enabled", 2, 0, 2)
click("Viewer1", cx, cy)
check_focus("click after the node was enabled", 2, 0, 2)

# the focus goes in the middle of a drag: LoseFocus after its pen up
pen("Viewer1", "press", cx, cy)
pen("Viewer1", "move", cx + 30, cy)
focus_node_graph()
check_focus("focus gone during a drag, before its pen up", 2, 0, 2)
pen("Viewer1", "release", cx + 30, cy)
check_focus("pen up of that drag", 2, 2, 0)

# the focus back, and gone outside a drag
click("Viewer1", cx, cy)
check_focus("click in the viewer again", 4, 2, 2)
focus_node_graph()
check_focus("click in the node graph", 4, 4, 0)

# a key in the viewer tab, which has the focus when the mouse comes over the viewer, not its OpenGL widget
tab = viewer_tab("Viewer1")
tab.setObjectName("OverlayFocusViewerTab")
try:
    shift("OverlayFocusViewerTab")
finally:
    tab.setObjectName("Viewer1")
check_focus("key in the viewer tab", 6, 4, 2)
focus_node_graph()
check_focus("click in the node graph after the key", 6, 6, 0)

# two viewers: each overlay has one interact, which both viewers use
viewer2 = app.createNode("fr.inria.built-in.Viewer")
check(viewer2 is not None, "no second viewer")
viewer2.disconnectInput(0)
check(viewer2.connectInput(0, second), "could not connect the second viewer")
wait_idle()
check(app.getViewer(viewer2.getScriptName()) is not None, "no tab for the second viewer")
show_tab("Viewer1")
click("Viewer1", cx, cy)
check_focus("click in the first viewer", 8, 6, 2)
# the focus goes to the other viewer during a drag in the first one: the first one sends LoseFocus after its pen up,
# then the other one GainFocus
pen("Viewer1", "press", cx, cy)
pen("Viewer1", "move", cx + 30, cy)
shift(viewer2.getScriptName())
check_focus("focus gone to the second viewer during a drag", 8, 6, 2)
pen("Viewer1", "release", cx + 30, cy)
check_focus("pen up of the drag in the first viewer", 10, 8, 2)
# and back to the first viewer: LoseFocus from the second one first
click("Viewer1", cx, cy)
check_focus("click in the first viewer after the second", 12, 10, 2)

# the viewer's window deactivated (the user switched to another application): LoseFocus, and an overlay that
# appears then (its node enabled) gets GainFocus only when the window is activated again, with the others
third = focus_node(second)
third.getParam("disableNode").setValue(True)
viewer.disconnectInput(0)
check(viewer.connectInput(0, third), "could not connect the viewer to the third overlay")
open_settings_panel(third)
wait_idle()
click("Viewer1", cx, cy)
check_focus("click in the first viewer, with a third overlay disabled", 14, 12, 2)
NatronGuiTest.setWindowActive("Viewer1", False)
wait_idle()
check_focus("window deactivated", 14, 14, 0)
third.getParam("disableNode").setValue(False)
wait_idle()
check_focus("overlay enabled while the window is not active", 14, 14, 0)
NatronGuiTest.setWindowActive("Viewer1", True)
wait_idle()
check_focus("window activated again", 17, 14, 3)

# the viewer deleted while it has the focus
viewer.destroy()
wait_idle()
check_focus("viewer deleted", 17, 17, 0)
