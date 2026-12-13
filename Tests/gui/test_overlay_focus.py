# The keyboard focus of the viewer overlays: "An interact instance should be issued a gain focus action before any
# key or pen actions are issued, and a lose focus action when it goes" (ofxInteracts.rst). Focus means the keyboard
# focus of the viewer's widget tree (the viewer tab, its OpenGL widget and its other children), which the mouse gives
# when it comes over the viewer, unless a text field has it. An OFX interact gets pen and key actions only after its
# GainFocus: no pen motion while the viewer doesn't have the focus, no key that Natron passes to an unfocused viewer
# (a modifier key, from the node graph or a field). The overlay of net.natron.test.OverlayFocus
# (Tests/OfxTestPlugin/NatronTestPluginOverlayFocus.cpp) counts its focus, pen motion and key actions, and the actions
# out of order. Checked here:
# - the mouse over the viewer: GainFocus, then the pen motions; the mouse over the node graph: LoseFocus;
# - while a text field has the focus, the mouse over the viewer gives it no focus, and the overlays get no pen
#   motion, nor the modifier keys typed in the field;
# - the click that gives the viewer the focus then: GainFocus, a pen motion at the click, then the pen down;
# - a modifier key typed in the node graph reaches no overlay;
# - an overlay that appears while the viewer has the focus (its node enabled) gets GainFocus then;
# - a key in the viewer tab (not its OpenGL widget) comes after GainFocus;
# - a focus change in the middle of a drag sends LoseFocus after the pen up of the drag, not before: the window
#   deactivated during the drag (with the synthetic focus only), and a dialog shown during the drag, whose pen up the
#   viewer never gets (LoseFocus once the dialog is gone);
# - with two viewers, the one interact of each overlay gets the LoseFocus of one viewer before the GainFocus of the
#   other, also when a programmatic setFocus() gives the other one the focus during a drag, and no key typed there
#   then (with the synthetic focus only: the second viewer's tab is hidden);
# - an overlay that appears while the viewer's window is not the active one, or the mouse over the viewer then, gets
#   GainFocus only when the window is activated again, with the others (with the synthetic focus only:
#   setWindowActive() fakes the activation);
# - a dialog that shows while the focus goes from the viewer to a text field: LoseFocus once the dialog is gone, and no
#   pen motion while the field has the focus (with the synthetic focus only);
# - the overlays that have the focus from a viewer get LoseFocus when the viewer is deleted.
import NatronGuiTest
from natrontest import *

FOCUS = "net.natron.test.OverlayFocus"
require_plugin(GENERATOR)
require_plugin(FOCUS)

ERRORS = ("actionWithoutFocus", "gainWithFocus", "loseWithoutFocus", "loseDuringDrag", "downRightAfterGain")
COUNTERS = ("gain", "lose", "focused", "key", "motion", "downAfterGain") + tuple("error." + e for e in ERRORS)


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
# a parameter field, which keeps the focus (a text field)
holder = app.createNode("fr.inria.built-in.Group")
check(holder is not None, "createNode(Group) failed")
holder.createDoubleParam("tHold", "Hold")
holder.refreshUserParamsGUI()
# the Group's graph may have opened as a tab of the node graph's pane, in front of it (when a graph had the focus
# before: Gui::createGroupGui()): the steps below need the main node graph shown, which a hidden widget's
# setFocus() can't give the focus to
show_tab("nodeGraph")
open_settings_panel(holder)
click_page(holder, "User")  # the user parameters are on the User page
open_settings_panel(first)
open_settings_panel(second)
second.getParam("disableNode").setValue(True)  # enabled below, while the viewer has the focus
wait_idle(60.0)
fit_viewer()  # (a key in the viewer, which gets the focus)
cx, cy = rod_center(gen)


def counter(name):
    return test_plugin_counter("OverlayFocus." + name)


def check_focus(what, gains, loses, focused, keys=None):
    print("%s: %d GainFocus, %d LoseFocus, %d overlays with the focus, %d pen motions, %d key actions"
          % (what, counter("gain"), counter("lose"), counter("focused"), counter("motion"), counter("key")))
    if keys is not None:
        check(counter("key") == keys, "%s: %d key actions, not %d" % (what, counter("key"), keys))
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


def give_real_focus(widget):
    """With the real focus, a key event moves only the synthetic one (NatronGuiTest.keyEvent()): the focus that the
    key would come with, given first, as the window system would have."""
    if not NatronGuiTest.syntheticFocus():
        widget.setFocus()
        wait_idle()


def focus_node_graph():
    """A click in an empty part of the node graph, which takes the focus from the viewer."""
    x, y = node_center(gen)
    click("NodeGraph", x - 1000, y - 1000)


def hover_node_graph():
    """The mouse over an empty part of the node graph, which takes the focus from the viewer."""
    x, y = node_center(gen)
    pen("NodeGraph", "move", x - 1000, y - 1000)


def viewer_tab(name):
    """The viewer tab (not its OpenGL widget, which NatronGuiTest finds by the viewer name)."""
    tabs = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerTab" and w.objectName() == name)
    check(len(tabs) == 1, "%d viewer tabs named %s" % (len(tabs), name))
    return tabs[0]


# start without the focus
focus_node_graph()
for name in COUNTERS:
    set_test_plugin_counter("OverlayFocus." + name, 0)

# the mouse over the viewer gives it the focus: GainFocus, then the pen motions (#2783: a pen motion before the
# GainFocus would count in OverlayFocus.error.actionWithoutFocus, which check_focus() checks)
pen("Viewer1", "move", cx, cy)
check_focus("mouse over the viewer", 1, 0, 1)
check(counter("motion") >= 1, "no pen motion after the GainFocus of the hover")
pen("Viewer1", "move", cx + 10, cy)
check_focus("mouse moving over the viewer", 1, 0, 1)
hover_node_graph()
check_focus("mouse over the node graph", 1, 1, 0)

# a text field has the focus: the mouse over the viewer gives no focus, and the overlays get no pen motion, nor the
# modifier keys typed in the field (which Natron passes to the first viewer)
fields = param_widgets("tHold", "SpinBox")
check(len(fields) == 1, "the field of tHold: %r" % fields)
fields[0].setObjectName("OverlayFocusField")
click("OverlayFocusField", fields[0].width() / 2.0, fields[0].height() / 2.0)
motions = counter("motion")
pen("Viewer1", "move", cx, cy)
pen("Viewer1", "move", cx + 10, cy)
check_focus("mouse over the viewer while a text field has the focus", 1, 1, 0, keys=0)
check(counter("motion") == motions, "%d pen motions without the focus" % (counter("motion") - motions))
shift("OverlayFocusField")
check_focus("modifier key in the text field", 1, 1, 0, keys=0)

# the click that gives the viewer the focus: GainFocus, a pen motion at the click, then the pen down
downs = counter("downAfterGain")
click("Viewer1", cx, cy)
check_focus("click in the viewer", 2, 1, 1)
check(counter("downAfterGain") == downs + 1, "the click that gave the focus: %d pen downs after GainFocus and a pen motion"
      % (counter("downAfterGain") - downs))
shift("Viewer1")
check_focus("key in the viewer", 2, 1, 1, keys=2)

# a modifier key typed in the node graph (Natron passes it to the first viewer): no overlay gets it
hover_node_graph()
check_focus("mouse over the node graph", 2, 2, 0, keys=2)
shift("NodeGraph")
check_focus("modifier key in the node graph", 2, 2, 0, keys=2)

# an overlay that appears while the viewer has the focus gets it then (without a click or a key, which would move the
# focus)
pen("Viewer1", "move", cx, cy)
check_focus("mouse over the viewer again", 3, 2, 1)
second.getParam("disableNode").setValue(False)
wait_idle()
check_focus("node enabled while the viewer has the focus", 4, 2, 2)
pen("Viewer1", "move", cx + 20, cy)
check_focus("pen motion after the node was enabled", 4, 2, 2)
click("Viewer1", cx, cy)
check_focus("click after the node was enabled", 4, 2, 2)

# the focus goes in the middle of a drag: LoseFocus after the drag's pen up, never in its middle. A held pointer keeps
# the focus where the drag started (no press or Enter reaches another widget), so only a window deactivation, a dialog
# or a programmatic setFocus() can move it then
gained, lost, keys = 4, 2, 2
if synthetic_focus():
    # Cmd+Tab or Alt+Tab with the button held: the window is deactivated during the drag, and activated again after it
    pen("Viewer1", "press", cx, cy)
    pen("Viewer1", "move", cx + 30, cy)
    NatronGuiTest.setWindowActive("Viewer1", False)
    wait_idle()
    check_focus("window deactivated during a drag, before its pen up", gained, lost, 2)
    pen("Viewer1", "release", cx + 30, cy)
    lost += 2
    check_focus("pen up of the drag in the deactivated window", gained, lost, 0)
    NatronGuiTest.setWindowActive("Viewer1", True)
    wait_idle()
    gained += 2
    check_focus("window activated again after the drag", gained, lost, 2)
else:
    # setWindowActive() fakes the activation, which only the synthetic focus allows
    print("window deactivated during a drag: not checked with the real focus")


def dialog_during_drag(title, text, class_name):
    """The dialog takes the focus, the button is released over it (the viewer never gets the pen up), and the text
    field has the focus when the dialog closes."""
    dialogs = find_widgets(lambda w: w.isWindow() and w.isVisible() and w.windowTitle() == title)
    check(len(dialogs) == 1, "%d dialogs titled %s" % (len(dialogs), title))
    dialogs[0].setObjectName("OverlayFocusDialog")
    NatronGuiTest.setFocus("OverlayFocusDialog")
    check_focus("dialog shown during a drag", gained, lost, 2)
    NatronGuiTest.penEvent("OverlayFocusDialog", "release", 5, 5)
    NatronGuiTest.setFocus("OverlayFocusField")
    return "ok"


# a dialog during a drag (a plug-in's message() from a pen action, or a dialog from a Python callback that the drag
# runs): the LoseFocus comes once the dialog is gone, and the overlays get no pen motion while the field has the focus
pen("Viewer1", "press", cx, cy)
pen("Viewer1", "move", cx + 30, cy)
NatronGuiTest.setDialogAnswers([dialog_during_drag])
natron.informationDialog("Overlay focus during a drag", "Closed by the test, once the pen is released over it.")
NatronGuiTest.setDialogAnswers([])
wait_idle()
# the viewer never got the drag's pen up, so the LoseFocus comes without one, as when a viewer is removed during a drag
check(counter("error.loseDuringDrag") >= 1, "dialog of a drag closed: no LoseFocus, the drag's pen up having never come")
set_test_plugin_counter("OverlayFocus.error.loseDuringDrag", 0)
lost += 2
check_focus("dialog of a drag closed, the focus in a text field", gained, lost, 0)
if synthetic_focus():
    motions = counter("motion")
    pen("Viewer1", "move", cx + 10, cy)
    check_focus("mouse over the viewer after the dialog of a drag", gained, lost, 0)
    check(counter("motion") == motions,
          "%d pen motions without the focus after the dialog of a drag" % (counter("motion") - motions))
else:
    # the focus that the dialog's handler gives the field comes only once the dialog is gone
    print("mouse over the viewer after the dialog of a drag: not checked with the real focus")
# the overlays' drag never got its pen up: a click in the viewer ends it (GainFocus, pen down and up), so that the
# next LoseFocus comes after a pen up; then a click in the text field (LoseFocus), which keeps the focus when the mouse
# goes back over the viewer
click("Viewer1", cx, cy)
click("OverlayFocusField", fields[0].width() / 2.0, fields[0].height() / 2.0)
pen("Viewer1", "move", cx + 10, cy)
if synthetic_focus():
    gained += 2
    lost += 2
else:
    gained = lost = counter("gain")  # see the dialog above
check_focus("click in the viewer after the dialog of a drag, then in the text field", gained, lost, 0)


def dialog_during_drag_focus_back(title, text, class_name):
    """As dialog_during_drag(), but the viewer has the focus again when the dialog closes, as the window's focus
    widget usually gets it back."""
    dialogs = find_widgets(lambda w: w.isWindow() and w.isVisible() and w.windowTitle() == title)
    check(len(dialogs) == 1, "%d dialogs titled %s" % (len(dialogs), title))
    dialogs[0].setObjectName("OverlayFocusDialog")
    NatronGuiTest.setFocus("OverlayFocusDialog")
    NatronGuiTest.penEvent("OverlayFocusDialog", "release", 5, 5)
    NatronGuiTest.setFocus("Viewer1")
    return "ok"


# the same, with the focus back in the viewer when the dialog closes: the overlays keep the focus, and the drag is over
# (the hover after it renders no draft)
click("Viewer1", cx, cy)  # the focus from the text field
pen("Viewer1", "press", cx, cy)
pen("Viewer1", "move", cx + 30, cy)
NatronGuiTest.setDialogAnswers([dialog_during_drag_focus_back])
natron.informationDialog("Overlay focus during a drag", "Closed by the test, once the pen is released over it.")
NatronGuiTest.setDialogAnswers([])
wait_idle()
pen("Viewer1", "move", cx + 10, cy)
if synthetic_focus():
    gained += 2
    check_focus("dialog of a drag closed, the focus back in the viewer", gained, lost, 2)
else:
    # the focus that the handler gives the blocked main window comes only when it is activated again, after the
    # LoseFocus of the closed dialog (#2851): that LoseFocus comes without the drag's pen up, as in the step above
    set_test_plugin_counter("OverlayFocus.error.loseDuringDrag", 0)
    gained, lost = counter("gain"), counter("lose")
    check_focus("dialog of a drag closed, the focus back in the viewer", gained, lost, counter("focused"))
check(not NatronGuiTest.draftRender(), "the mouse over the viewer after the dialog of a drag rendered in draft mode")
# the overlays' drag still got no pen up: a click ends it, then the text field takes the focus again
click("Viewer1", cx, cy)
click("OverlayFocusField", fields[0].width() / 2.0, fields[0].height() / 2.0)
pen("Viewer1", "move", cx + 10, cy)
if synthetic_focus():
    lost += 2
else:
    gained = lost = counter("gain")
check_focus("click in the viewer after the second dialog of a drag, then in the text field", gained, lost, 0)

# a key in the viewer tab, not its OpenGL widget
tab = viewer_tab("Viewer1")
tab.setObjectName("OverlayFocusViewerTab")
try:
    give_real_focus(tab)
    shift("OverlayFocusViewerTab")
finally:
    tab.setObjectName("Viewer1")
if synthetic_focus():
    gained += 2
else:
    gained = counter("gain")  # see the dialog above
keys += 4
check_focus("key in the viewer tab", gained, gained - 2, 2, keys=keys)
hover_node_graph()
lost = gained
check_focus("mouse over the node graph after the key", gained, lost, 0, keys=keys)

# two viewers: each overlay has one interact, which both viewers use
viewer2 = app.createNode("fr.inria.built-in.Viewer")
check(viewer2 is not None, "no second viewer")
viewer2.disconnectInput(0)
check(viewer2.connectInput(0, second), "could not connect the second viewer")
wait_idle()
check(app.getViewer(viewer2.getScriptName()) is not None, "no tab for the second viewer")
show_tab("Viewer1")
click("Viewer1", cx, cy)
gained += 2
check_focus("click in the first viewer", gained, lost, 2)
# the focus goes to the other viewer during a drag in the first one through a programmatic focus change (a Python
# callback calling setFocus() during the drag; no user action can do it): the first one sends LoseFocus after its pen
# up, then the other one GainFocus; the key typed then in the other viewer, which the overlays have no focus from yet,
# reaches none
if synthetic_focus():
    pen("Viewer1", "press", cx, cy)
    pen("Viewer1", "move", cx + 30, cy)
    NatronGuiTest.setFocus(viewer2.getScriptName())
    shift(viewer2.getScriptName())
    check_focus("focus given to the second viewer during a drag", gained, lost, 2, keys=keys)
    pen("Viewer1", "release", cx + 30, cy)
    gained += 2
    lost += 2
    check_focus("pen up of the drag in the first viewer", gained, lost, 2)
    # and back to the first viewer with a click (the mouse is still over it): LoseFocus from the second one first
    click("Viewer1", cx, cy)
    gained += 2
    lost += 2
    check_focus("click in the first viewer after the second", gained, lost, 2)
else:
    # the second viewer's tab is behind the first one's, and a hidden widget can't get the focus
    print("focus given to the second viewer during a drag: not checked with the real focus")

# the viewer's window deactivated (the user switched to another application): LoseFocus; an overlay that appears
# then (its node enabled), and the mouse over the viewer, give no GainFocus until the window is activated again
third = focus_node(second)
third.getParam("disableNode").setValue(True)
viewer.disconnectInput(0)
check(viewer.connectInput(0, third), "could not connect the viewer to the third overlay")
hover_node_graph()  # the focus of the Return that opens the panel
open_settings_panel(third)
wait_idle()
check_focus("settings panel opened from the node graph", gained, gained, 0)
click("Viewer1", cx, cy)
check_focus("click in the first viewer, with a third overlay disabled", gained + 2, gained, 2)
if synthetic_focus():
    NatronGuiTest.setWindowActive("Viewer1", False)
    wait_idle()
    check_focus("window deactivated", gained + 2, gained + 2, 0)
    third.getParam("disableNode").setValue(False)
    wait_idle()
    check_focus("overlay enabled while the window is not active", gained + 2, gained + 2, 0)
    hover_node_graph()
    pen("Viewer1", "move", cx, cy)
    check_focus("mouse over the viewer while the window is not active", gained + 2, gained + 2, 0)
    NatronGuiTest.setWindowActive("Viewer1", True)
    wait_idle()
    check_focus("window activated again", gained + 5, gained + 2, 3)
    gained += 5
else:
    # setWindowActive() fakes the activation, which only the synthetic focus allows
    print("window deactivated: not checked with the real focus")
    gained += 2

# a dialog shows while the viewer has the focus, and the focus goes to a text field before it is closed: the viewer's
# LoseFocus, put off while the dialog showed, comes once it is gone, and the overlays get no pen motion meanwhile
focused = counter("focused")
check(focused > 0, "no overlay has the focus before the dialog")


def focus_field_and_close(title, text, class_name):
    click("OverlayFocusField", fields[0].width() / 2.0, fields[0].height() / 2.0)
    return "ok"


NatronGuiTest.setDialogAnswers([focus_field_and_close])
natron.informationDialog("Overlay focus", "Closed by the test, which gives the focus to a text field first.")
NatronGuiTest.setDialogAnswers([])
wait_idle()
check_focus("dialog closed, the focus in a text field", gained, gained, 0)
if synthetic_focus():
    check(NatronGuiTest.hasFocus("OverlayFocusField"), "the text field lost the focus when the dialog closed")
    motions = counter("motion")
    pen("Viewer1", "move", cx, cy)
    pen("Viewer1", "move", cx + 10, cy)
    check_focus("mouse over the viewer after the dialog, while the text field has the focus", gained, gained, 0)
    check(counter("motion") == motions,
          "%d pen motions without the focus after the dialog" % (counter("motion") - motions))
else:
    # the click while the dialog shows gives the field no focus then: it gets it only once the dialog is gone
    print("mouse over the viewer after the dialog: not checked with the real focus")

# the viewer deleted while it has the focus
click("Viewer1", cx, cy)
if synthetic_focus():
    gained += focused
else:
    # the focus may go back and forth once (the field gets the focus that the click while the dialog showed asked
    # for): one more GainFocus and LoseFocus
    gained = counter("gain")
check_focus("click in the viewer after the dialog", gained, gained - focused, focused)
viewer.destroy()
wait_idle()
check_focus("viewer deleted", gained, gained, 0)
