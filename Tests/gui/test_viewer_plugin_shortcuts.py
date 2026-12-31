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
#   get the overlay events; with its settings panel closed, they don't.
import NatronGuiTest
from natrontest import *

OLD = "net.natron.test.ViewerShortcutsOld"
NEW = "net.natron.test.ViewerShortcutsNew"
NOOVERLAY = "net.natron.test.ViewerShortcutsNoOverlay"
require_plugin(OLD)
require_plugin(NEW)
require_plugin(NOOVERLAY)

viewer = viewer_node(app)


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
