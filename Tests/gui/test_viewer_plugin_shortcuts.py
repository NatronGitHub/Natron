# The viewer shortcuts that an OpenFX plug-in declares for its parameters (kNatronOfxImageEffectPropInViewerContext-
# DefaultShortcuts, ofxNatron.h) fire in the viewer. The test plug-ins net.natron.test.ViewerShortcutsOld and
# net.natron.test.ViewerShortcutsNew (Tests/OfxTestPlugin/NatronTestPluginViewerShortcuts.cpp) declare them in the two
# forms of openfx's Support library, for a push button "nudge", a toggable boolean button "tool" and a push button
# "kp5", and count the changes of these parameters; net.natron.test.ViewerShortcutsNoOverlay is New without an overlay
# interact. Checked:
# - the push button fires: Natron gave the viewer shortcut only to the toggable boolean buttons;
# - kp5's shortcut, the keypad symbol kOfxKey_KP_5, fires on keypad 5, not on the 5 of the digit row: a keypad symbol
#   bound no key ("Any symbol defined in ofxKeySyms.h" is valid, ofxNatron.h);
# - each shortcut fires once per press, on its key only: nudge (New: 4 with the keypad modifier; Old: Shift+4, also a
#   key of Natron's viewer, Connect Viewer B Side to Input 4, which the plug-in's shortcut overrides), and tool
#   (Control+J), a toggable button, changes (counted by the plug-in: Python's ButtonParam has no value);
# - the shortcuts of the plug-in without an overlay interact fire: the viewer looked them up only for the nodes that
#   get the overlay events; with its settings panel closed, they don't;
# - a shortcut held down is one undo step, and two presses are two: nudge adds 1 to "value" in an edit block;
# - an edit block is one undo step also when the key is released in the middle of it: kp5 adds 1 to "value", reports its
#   progress, during which Natron processes the key release, then adds 1 to "value2".
import NatronGuiTest
from natrontest import *

OLD = "net.natron.test.ViewerShortcutsOld"
NEW = "net.natron.test.ViewerShortcutsNew"
NOOVERLAY = "net.natron.test.ViewerShortcutsNoOverlay"
require_plugin(OLD, NEW, NOOVERLAY)

viewer = viewer_node(app)
QtCore, QtGui, QtWidgets = qt_modules()
viewers = find_widgets(lambda w: w.metaObject().className().split("::")[-1] == "ViewerTab")
check(len(viewers) == 1, "%d ViewerTab widgets" % len(viewers))


def changes(plugin, name):
    """The changes of a parameter, counted by the plug-in ("ViewerShortcutsNew.nudge.changed")."""
    return test_plugin_counter("%s.%s.changed" % (plugin.split(".")[-1], name))


def press(key, shortcuts=True):
    """The key in the viewer; without shortcuts, only its key events (the digit row connects the viewer's inputs)."""
    if shortcuts:
        NatronGuiTest.sendKey("Viewer1", key)
    else:
        NatronGuiTest.keyEvent("Viewer1", "press", key)
        NatronGuiTest.keyEvent("Viewer1", "release", key)
    wait_idle()


for plugin, nudge_key, plain_key in ((NEW, "Num+4", "4"), (OLD, "Shift+4", "4"), (NOOVERLAY, "Num+4", "4")):
    node = app.createNode(plugin)
    check(node is not None, "createNode(%s) failed" % plugin)
    viewer.disconnectInput(0)
    check(viewer.connectInput(0, node), "could not connect the viewer to %s" % plugin)
    # the viewer interface of a node, and its shortcuts, are active while its settings panel is open
    open_settings_panel(node)
    fit_viewer()
    NatronGuiTest.penEvent("Viewer1", "move", 10, 10, "none")
    wait_idle()
    for key, name, fires in ((nudge_key, "nudge", True), ("Num+5", "kp5", True), ("Ctrl+J", "tool", True),
                             (plain_key, "nudge", False), ("5", "kp5", False)):
        before = changes(plugin, name)
        press(key, shortcuts=fires)
        after = changes(plugin, name)
        print("%s, %s: %s changed %d -> %d" % (plugin, key, name, before, after))
        if fires:
            check(after == before + 1, "%s: %s fired the shortcut of %s %d times" % (plugin, key, name, after - before))
        else:
            check(after == before, "%s: %s fired the shortcut of %s" % (plugin, key, name))
    if plugin != OLD:
        value = node.getParam("value")
        value0 = value.getValue()
        # a press, then a hold with two repeats (each an auto-repeat release and press pair on X11 and Wayland)
        press(nudge_key)
        for event_type, repeat in ((QtCore.QEvent.KeyPress, False), (QtCore.QEvent.KeyRelease, True),
                                   (QtCore.QEvent.KeyPress, True), (QtCore.QEvent.KeyRelease, True),
                                   (QtCore.QEvent.KeyPress, True), (QtCore.QEvent.KeyRelease, False)):
            QtWidgets.QApplication.sendEvent(
                viewers[0], QtGui.QKeyEvent(event_type, QtCore.Qt.Key_4, QtCore.Qt.KeypadModifier, "4", repeat))
        wait_idle()
        got = [value.getValue() - value0]
        for _ in range(2):
            undo("Viewer1")
            got.append(value.getValue() - value0)
        print("%s, %s pressed, then held for two repeats, then two undos: value %r" % (plugin, nudge_key, got))
        check(got == [4.0, 1.0, 0.0], "%s: %s pressed, then held for two repeats, then two undos: value changed by %r, "
              "not [4, 1, 0]" % (plugin, nudge_key, got))

        # the key release waits in the event queue while the press is handled: the progress update processes it
        value2 = node.getParam("value2")
        start = (value.getValue(), value2.getValue())
        QtWidgets.QApplication.postEvent(viewers[0], QtGui.QKeyEvent(
            QtCore.QEvent.KeyRelease, QtCore.Qt.Key_5, QtCore.Qt.KeypadModifier, "5"))
        QtWidgets.QApplication.sendEvent(viewers[0], QtGui.QKeyEvent(
            QtCore.QEvent.KeyPress, QtCore.Qt.Key_5, QtCore.Qt.KeypadModifier, "5"))
        wait_idle()
        after = (value.getValue(), value2.getValue())
        undo("Viewer1")
        undone = (value.getValue(), value2.getValue())
        print("%s, Num+5 released during its edit block: %r -> %r, one undo: %r" % (plugin, start, after, undone))
        check(after == (start[0] + 1.0, start[1] + 1.0), "%s: Num+5 changed value, value2 from %r to %r"
              % (plugin, start, after))
        check(undone == start, "%s: Num+5 released during its edit block, then one undo: value, value2 are %r, not %r"
              % (plugin, undone, start))
    close_settings_panel(node)
    if plugin == NOOVERLAY:
        # no shortcut once the settings panel is closed (Ctrl+J: J alone is the player's Play Backward)
        before = changes(plugin, "tool")
        press("Ctrl+J")
        after = changes(plugin, "tool")
        print("%s, Ctrl+J, panel closed: tool changed %d -> %d" % (plugin, before, after))
        check(after == before, "%s: Ctrl+J fired the shortcut of tool with the settings panel closed" % plugin)
    node.destroy()
    wait_idle()
