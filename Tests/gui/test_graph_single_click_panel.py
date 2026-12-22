# Node Graph: with the "Single click opens the settings panel" preference (#1045,
# https://github.com/NatronGitHub/Natron/issues/1045), a click on a node opens its settings panel, as a double click
# or a Ctrl+click does (gui.graph_insert_extract tests those); a Shift+click still only changes the selection. A click
# with a little jitter (a pen tablet, a trackpad: less than the drag distance) is still a click, which doesn't move the
# node; a drag whose first steps are shorter than the drag distance still moves the node by the whole distance from the
# press. Off by default: a click only selects.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)


def panel_open(node):
    return any(w.objectName() == node.getScriptName() and w.isVisible()
               for w in find_widgets(lambda w: w.metaObject().className() == "Natron::NodeSettingsPanel"))


def click_closed(node, modifiers="", jitter=None):
    """Click on node, its panel closed, and click in an empty area afterwards (which clears the selection).

    jitter: (dx, dy), a move of the mouse between the press and the release."""
    if panel_open(node):
        close_settings_panel(node)
    check(not panel_open(node), "the panel of %s did not close" % node.getScriptName())
    x, y = node_center(node)
    if jitter is None:
        click("NodeGraph", x, y, modifiers=modifiers)
    else:
        NatronGuiTest.penEvent("NodeGraph", "move", x, y, button="none")
        NatronGuiTest.penEvent("NodeGraph", "press", x, y, button="left")
        NatronGuiTest.penEvent("NodeGraph", "move", x + jitter[0], y + jitter[1], button="left")
        NatronGuiTest.penEvent("NodeGraph", "release", x + jitter[0], y + jitter[1], button="left")
    wait_idle()
    opened = panel_open(node)
    click("NodeGraph", 1000, 1000)
    wait_idle()
    return opened


pref = natron.getSettings().getParam("singleClickOpensPanel")
check(pref is not None, "no singleClickOpensPanel preference")
check(pref.getDefaultValue() is False, "singleClickOpensPanel is on by default")
node = app.createNode(GENERATOR)
node.setPosition(0, 0)
wait_idle()

check(not click_closed(node), "a click opened the panel, with the preference off")
try:
    pref.set(True)
    check(click_closed(node), "a click did not open the panel, with the preference on")
    check(not click_closed(node, "Shift"), "a Shift+click opened the panel, with the preference on")
    check(click_closed(node, jitter=(2, 1)), "a click with a 2-pixel jitter did not open the panel")
    check(node.getPosition() == (0.0, 0.0), "a click with a 2-pixel jitter moved the node to %r" % (node.getPosition(),))
finally:
    pref.set(False)

# a drag in steps of 3 pixels, shorter than the drag distance (QApplication::startDragDistance(): 10 on Linux and macOS,
# 4 on Windows): the node starts moving only past it, and then by the whole distance from the press. A lone Dot, so that
# no magnet snaps it.
lone = dot("Lone", 1000, 0)
app.clearSelection()
wait_idle()
x, y = node_center(lone)
NatronGuiTest.drag("NodeGraph", x, y, x + 30, y, steps=10)
wait_idle()
check(lone.getPosition() == (1030.0, 0.0), "a 30-pixel drag in 3-pixel steps moved the Dot to %r, not (1030, 0)"
      % (lone.getPosition(),))
