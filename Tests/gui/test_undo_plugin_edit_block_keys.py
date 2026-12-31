# Regression test: the undo and the redo of a change of keys call the plug-in's kOfxActionInstanceChanged with the
# reason "user edited", as the change itself did, from the settings panel (Remove Key, Set Key), the Curve Editor (a
# drag of a key) and the Dope Sheet (a drag of a key). A plug-in that then sets other parameters in an edit block pushed
# one more undo command onto the undo stack of its settings panel: during the panel's own undo, it deleted the steps to
# redo; during the undo of the Curve Editor or of the Dope Sheet, it added a step to the panel that the user didn't
# make. The edits that the plug-in makes during an undo or a redo are now applied without an undo command
# (test_undo_plugin_edit_block.py has the other edits). Its answer to the drag itself (the first redo) was a step of
# the panel, which could be undone without the drag: it is now part of the step of the Curve Editor or of the Dope
# Sheet, and the panel's commands don't change. Its answer to Remove Key and Set Key in the panel was a step of its own,
# before the key's: they are now one step. net.natron.test.Params (Tests/OfxTestPlugin) sets
# "blockTarget" to twice "blockSource", at the time of the change, in an edit block, at each user edit of blockSource.
import NatronGuiTest
from natrontest import *

PARAMS = "net.natron.test.Params"
require_plugin(PARAMS)

CE = "curveEditor"  # the curve view of the Curve Editor, in curve coordinates (time, value)
CE_TREE = "CurveEditorTree"
DS = "dopeSheetEditor"  # the keyframe view of the Dope Sheet: x is a time, y the row y
DS_TREE = "DopeSheetHierarchy"

node = app.createNode(PARAMS)
check(node is not None, "createNode(%s) failed" % PARAMS)
panel = node.getScriptName()
source = node.getParam("blockSource")
target = node.getParam("blockTarget")
check(source is not None and target is not None, "the test plug-in has no blockSource and blockTarget")
row = "%s/%s" % (node.getLabel(), source.getLabel())


def set_keys():
    """Keys of blockSource at frames 1 and 10, and blockTarget as the plug-in sets it at the current frame (from
    Python: not on an undo stack, and not a user edit)."""
    source.setValueAtTime(1.0, 1)
    source.setValueAtTime(3.0, 10)
    wait_idle()
    target.setValue(2 * source.getValue())
    wait_idle()


def state():
    """The keys of blockSource, its value at the current frame, and blockTarget."""
    return [key_frames(source), source.getValue(), target.getValue()]


def source_state():
    """The keys of blockSource and its value at the current frame. (The Dope Sheet's changes report the time of the key
    to the plug-in, which sets blockTarget from the value there.)"""
    return [key_frames(source), source.getValue()]


def stack():
    """The index and the commands of the undo stack of the settings panel."""
    s = NatronGuiTest.getUndoStack(node)
    return s["index"], s["commands"]


def other_edit(value):
    """An edit of another parameter of the panel (doubleStatic, which the plug-in doesn't answer) in its field: the
    panel's last command is then one that the plug-in's answer to the next edit can't merge into, so that an answer
    pushed onto the panel is a new command there."""
    set_field(param_field("doubleStatic"), str(value))
    check(node.getParam("doubleStatic").getValue() == value, "the field of doubleStatic: %r"
          % (node.getParam("doubleStatic").getValue(),))


def undo_redo(what, where, steps, before, after, get=state):
    """Twice: undo the steps of an edit with Ctrl+Z in where, then redo them, checking that the commands of the panel
    don't change (and that its index moves only when where is the panel), and that the state is before once all the
    steps are undone, after once they are redone (get() is the state)."""
    index1, commands1 = stack()
    own = where == panel
    for rnd in range(2):
        for name, step, expected in (("undo", undo, before), ("redo", redo, after)):
            for i in range(steps):
                step(where)
                index, commands = stack()
                print("%s, round %d, %s %d: index %d, %r, state %r"
                      % (what, rnd, name, i + 1, index, commands, get()))
                check(commands == commands1, "%s, %s %d: the commands of the panel changed: %r, not %r"
                      % (what, name, i + 1, commands, commands1))
                if not own:
                    expected_index = index1
                elif name == "undo":
                    expected_index = index1 - i - 1
                else:
                    expected_index = index1 - steps + i + 1
                check(index == expected_index,
                      "%s, %s %d: index %d, not %d" % (what, name, i + 1, index, expected_index))
            check(get() == expected, "%s: the %s gave %r, not %r" % (what, name, get(), expected))


open_settings_panel(node)
app.timelineSetTime(1)
set_keys()

# Remove Key in the panel, at frame 1: blockSource is 3 there after it. The panel's last command already edits
# blockTarget: an edit of another parameter before Remove Key keeps the plug-in's answer to Remove Key from merging into
# it, so that an answer pushed as a step of its own shows as a second command
other_edit(0.5)
before = state()
index0, commands0 = stack()
NatronGuiTest.clearDialogLog()
context_menu(param_field("blockSource"), "Remove Key")
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["answer"] == "Remove Key", "the menu did not remove the key: %r" % (log,))
after = state()
index1, commands1 = stack()
print("after Remove Key: %r, panel %r" % (after, stack()))
check(after == [[(10.0, 3.0)], 3.0, 6.0], "Remove Key: %r" % (after,))
steps = len(commands1) - len(commands0)
check(index1 == len(commands1) and steps == 1, "Remove Key and its answer are not one undo step: %r" % (stack(),))
undo_redo("Remove Key", panel, steps, before, after)

# Set Key in the panel, at frame 1, which has no key now. blockTarget is set from Python (not on an undo stack) before
# it, so that the plug-in's answer changes it, and after it, so that the plug-in's answer to the undo of Set Key, which
# keeps the value of blockSource, changes it again (a set that changes nothing makes no undo command)
target.setValue(0.0)
wait_idle()
before = state()
index0, commands0 = stack()
context_menu(param_field("blockSource"), "Set Key")
after = state()
index1, commands1 = stack()
print("after Set Key: %r, panel %r" % (after, stack()))
check(after == [[(1.0, 3.0), (10.0, 3.0)], 3.0, 6.0], "Set Key: %r" % (after,))
steps = len(commands1) - len(commands0)
check(index1 == len(commands1) and steps == 1, "Set Key and its answer are not one undo step: %r" % (stack(),))
target.setValue(0.0)
wait_idle()
undo_redo("Set Key", panel, steps, before, after)

# in the Curve Editor and the Dope Sheet, at frame 5, between the keys
set_keys()  # the key at frame 1 back
app.timelineSetTime(5)
wait_idle()
target.setValue(2 * source.getValue())
wait_idle()

# a drag of the key at frame 1 in the Curve Editor, from 1 to 2: one step of the Curve Editor
show_tab("CurveEditor")
click_tree_item(CE_TREE, row)
NatronGuiTest.sendKey(CE, "A")  # frame all
wait_idle()
before = state()
other_edit(0.25)
panel_before = stack()
NatronGuiTest.drag(CE, 1, 1.0, 1, 2.0, steps=10)
wait_idle()
after = state()
print("after the drag in the Curve Editor: %r, panel %r" % (after, stack()))
check(after != before and len(after[0]) == 2 and after[0][0][0] == 1.0, "the Curve Editor drag: %r" % (after,))
check(after[2] != before[2], "the plug-in did not answer the Curve Editor drag: %r" % (after,))
check(stack() == panel_before, "the Curve Editor drag changed the commands of the panel: %r, not %r"
      % (stack(), panel_before))
undo_redo("the Curve Editor drag", CE, 1, before, after)

# a drag of the key at frame 1 in the Dope Sheet, to frame 3: one step of the Dope Sheet
show_tab("DopeSheetEditor")
row_y = NatronGuiTest.getTreeItemPosition(DS_TREE, row)[1]
NatronGuiTest.sendKey(DS, "Ctrl+A")
NatronGuiTest.sendKey(DS, "F")  # frame the selection
wait_idle()
click(DS, 20, row_y)  # clears the selection (and moves the current frame to 20)
wait_idle()
app.timelineSetTime(5)
wait_idle()
target.setValue(2 * source.getValue())
wait_idle()
before = source_state()
target_before = target.getValue()
other_edit(0.75)
panel_before = stack()
NatronGuiTest.drag(DS, 1, row_y, 3, row_y, steps=10)
wait_idle()
after = source_state()
print("after the drag in the Dope Sheet: %r, %r, panel %r" % (after, target.getValue(), stack()))
check(after != before and len(after[0]) == 2 and after[0][0][0] == 3.0, "the Dope Sheet drag: %r" % (after,))
check(target.getValue() != target_before, "the plug-in did not answer the Dope Sheet drag: %r" % (target.getValue(),))
check(stack() == panel_before, "the Dope Sheet drag changed the commands of the panel: %r, not %r"
      % (stack(), panel_before))
undo_redo("the Dope Sheet drag", DS, 1, before, after, source_state)
