# Regression test: two separate edits of a parameter in a row are two undo steps. Two picks in a menu, two clicks on a
# checkbox, and a plug-in's edit that sets a key of its parameters at frame 1 then at frame 10 (as the Set Key button of
# a warp grid does) were each merged into one undo step: one Undo undid both picks, the two clicks made a step that
# changed nothing, and the undo of the keys removed those of both frames. The steps of a drag, of the arrow keys and of
# the wheel still merge (Tests/gui/test_param_edit.py, Tests/gui/test_overlay_drag_undo.py), and so do two edit blocks
# of a plug-in that change the same parameters at the same time (Tests/gui/test_overlay_key_undo.py). The keys are set
# by the overlay of net.natron.test.ManyKeys (Tests/OfxTestPlugin/NatronTestPluginManyKeys.cpp) when K is pressed.
import NatronGuiTest
from natrontest import *

MANY = "net.natron.test.ManyKeys"
require_plugin(GENERATOR)
require_plugin(MANY)


def stack(target):
    """The index and the commands of the undo stack of the settings panel of target."""
    s = NatronGuiTest.getUndoStack(target)
    return s["index"], s["commands"]


# a menu and a checkbox, user parameters of a Group
g = app.createNode("fr.inria.built-in.Group")
check(g is not None, "createNode(Group) failed")
menu = g.createChoiceParam("natronTestMenu", "Menu")
menu.setOptions([("A", ""), ("B", ""), ("C", "")])
box = g.createBooleanParam("natronTestBox", "Box")
g.refreshUserParamsGUI()
open_settings_panel(g)
click_page(g, "User")  # the user parameters are on the User page

combo = param_field("natronTestMenu", "ComboBox", count=1)
index0, commands0 = stack(g)
for item in ("B", "C"):
    choose(combo.objectName(), item)
print("after two picks: %d, panel %r" % (menu.getValue(), stack(g)))
check(menu.getValue() == 2, "the picks of B then C set %d, not 2" % menu.getValue())
check(stack(g)[0] == index0 + 2, "two picks in the menu: the panel %r, not two more steps than %r"
      % (stack(g), (index0, commands0)))
undo(g.getScriptName())
check(menu.getValue() == 1, "the undo of the second pick gave %d, not 1 (B)" % menu.getValue())
undo(g.getScriptName())
check(menu.getValue() == 0, "the undo of the first pick gave %d, not 0 (A)" % menu.getValue())

checkbox = param_field("natronTestBox", "AnimatedCheckBox", count=1)
index0, commands0 = stack(g)
for expected in (True, False):
    click(checkbox.objectName(), checkbox.width() / 2.0, checkbox.height() / 2.0)
    check(box.getValue() == expected, "a click on the checkbox set %r, not %r" % (box.getValue(), expected))
print("after two clicks: panel %r" % (stack(g),))
check(stack(g)[0] == index0 + 2, "two clicks on the checkbox: the panel %r, not two more steps than %r"
      % (stack(g), (index0, commands0)))
undo(g.getScriptName())
check(box.getValue(), "the undo of the second click gave %r, not True" % box.getValue())
undo(g.getScriptName())
check(not box.getValue(), "the undo of the first click gave %r, not False" % box.getValue())
close_settings_panel(g)

# a plug-in's edit block that sets keys at frame 1, then the same at frame 10
viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
node = app.createNode(MANY)
check(node is not None, "createNode(%s) failed" % MANY)
node.connectInput(0, gen)
viewer.connectInput(0, node)
node.getParam("count").setValue(3)  # from Python: not on the undo stack
open_settings_panel(node)
fit_viewer()
params = [node.getParam("p%d" % i) for i in range(3)]
# the mouse over the viewer gives it the keyboard focus, and the overlay its GainFocus
cx, cy = rod_center(gen)
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
wait_idle()
v = app.getViewer("Viewer1")


def keys():
    """The frames of the keys of the parameters, for each (parameter, dimension)."""
    return sorted(set(tuple(p.getKeyTime(i, d)[1] for i in range(p.getNumKeys(d))) for p in params for d in range(2)))


index0, commands0 = stack(node)
for frame in (1, 10):
    v.seek(frame)
    wait_idle()
    NatronGuiTest.sendKey("Viewer1", "K")
    wait_idle()
print("after K at frames 1 and 10: %r, panel %r" % (keys(), stack(node)))
check(keys() == [(1.0, 10.0)], "K at frames 1 and 10 set the keys %r" % (keys(),))
check(stack(node)[0] == index0 + 2, "K at frames 1 and 10: the panel %r, not two more steps than %r"
      % (stack(node), (index0, commands0)))
undo("Viewer1")
check(keys() == [(1.0,)], "the undo of K at frame 10 left the keys %r, not those of frame 1" % (keys(),))
undo("Viewer1")
check(keys() == [()], "the undo of K at frame 1 left the keys %r" % (keys(),))
redo("Viewer1")
redo("Viewer1")
check(keys() == [(1.0, 10.0)], "the redos gave the keys %r" % (keys(),))
