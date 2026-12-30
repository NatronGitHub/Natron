# Regression test: the undo and the redo of a parameter change in a node's settings panel call the node's
# onParamChanged callback as a user edit. A callback that begins its own undo group (app.undoGroup()) then pushed a
# step onto the node graph's undo stack, which the user didn't make, and dropped that stack's steps to redo. The group
# is now part of the effect of the undo or the redo, which makes it again each time: the node graph's history doesn't
# change. The callback's group for the edit itself is a step of the node graph, where App.undo() undoes it, and the
# edit one step of the panel; its group for a Curve Editor or Dope Sheet edit is a step of the node graph too, not part
# of the editor's step. Edit > Undo right after each edit undoes the edit. (The undo of an undo group itself:
# test_undo_group_callback_on_undo.py.)
import __main__

import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

node = app.createNode(GENERATOR)
a = node.createDoubleParam("natronTestA", "A")
b = node.createDoubleParam("natronTestB", "B")
wait_idle()
calls = []


def onParamChanged(thisParam, thisNode, thisGroup, app, userEdited):
    """Sets B to twice A, in its own undo group, when A is changed as a user edit (an undo or a redo)."""
    del thisGroup  # unused
    if thisParam.getScriptName() != "natronTestA" or not userEdited:
        return
    calls.append(thisParam.getValue())
    with app.undoGroup("Callback"):
        thisNode.getParam("natronTestB").setValue(2 * thisParam.getValue())


__main__.natronTestPanelUndoCallback = onParamChanged
node.getParam("onParamChanged").set("natronTestPanelUndoCallback")

open_settings_panel(node)
click_page(node, "User")
panel = node.getScriptName()
history0 = app.getUndoHistory()
index0 = app.getUndoIndex()
panel0 = NatronGuiTest.getUndoStack(node)
set_field(param_field("natronTestA"), "3")
check_close(a.getValue(), 3.0, 1e-9, "the typed A")
check_close(b.getValue(), 6.0, 1e-9, "the callback set B")
history = app.getUndoHistory()
index = app.getUndoIndex()
panel1 = NatronGuiTest.getUndoStack(node)
print("after the edit: callbacks %r, history %r, index %d, panel %r" % (calls, history, index, panel1))
# the step of the callback's group, for the edit itself, is on the node graph's stack, and the edit is one step of the
# panel
check(index == index0 + 1 and history == history0[:index0] + ["Callback"],
      "the callback's group is not a step of the node graph: %r, index %d (before the edit %r, index %d)"
      % (history, index, history0, index0))
check(panel1["index"] == panel0["index"] + 1 and len(panel1["commands"]) == panel0["index"] + 1,
      "the edit is not one step of the panel: %r (before the edit %r)" % (panel1, panel0))
# Edit > Undo right after the edit, without a change of focus, undoes the edit: the push of the group made the node
# graph's stack the active one, and the panel makes its own active again
check(undo_action_text() == "Undo " + panel1["commands"][-1], "after the edit, Edit > %r" % undo_action_text())

for rnd in range(2):
    del calls[:]
    if rnd == 0:
        undo_action().trigger()  # Edit > Undo, with the focus where it is
        wait_idle()
    else:
        undo(panel)
    check(calls == [0.0], "round %d: the undo ran the callback once: %r" % (rnd, calls))
    check_close(a.getValue(), 0.0, 1e-9, "round %d, the undo: A" % rnd)
    check_close(b.getValue(), 0.0, 1e-9, "round %d, the undo: the callback set B" % rnd)
    check(app.getUndoHistory() == history and app.getUndoIndex() == index,
          "round %d: the callback's group changed the node graph's stack during the undo: %r, index %d"
          % (rnd, app.getUndoHistory(), app.getUndoIndex()))
    redo(panel)
    check(calls == [0.0, 3.0], "round %d: the redo ran the callback once: %r" % (rnd, calls))
    check_close(a.getValue(), 3.0, 1e-9, "round %d, the redo: A" % rnd)
    check_close(b.getValue(), 6.0, 1e-9, "round %d, the redo: the callback set B" % rnd)
    check(app.getUndoHistory() == history and app.getUndoIndex() == index,
          "round %d: the callback's group changed the node graph's stack during the redo: %r, index %d"
          % (rnd, app.getUndoHistory(), app.getUndoIndex()))

# A drag of a key of A in the Curve Editor, then in the Dope Sheet, runs the callback: its group is one step of its own
# on the node graph's stack, as App.undo() documents, not part of the editor's step, and the panel's stack doesn't
# change. Edit > Undo right after the drag, without a change of focus, undoes the drag: the push of the group made the
# node graph's stack the active one, and the editor makes its own active again. The undo and the redo of the drag run
# the callback again, which pushes no step.
a.setValueAtTime(1.0, 1)
a.setValueAtTime(3.0, 10)
app.timelineSetTime(2)
wait_idle()


def onKeysChanged(thisParam, thisNode, thisGroup, app, userEdited):
    """Sets B to twice A, in its own undo group, at each change of A (Natron reports the editors' key changes as
    edits of its own, not as the user's)."""
    del thisGroup  # unused
    if thisParam.getScriptName() != "natronTestA":
        return
    calls.append((thisParam.getValue(), userEdited))
    with app.undoGroup("Callback"):
        thisNode.getParam("natronTestB").setValue(2 * thisParam.getValue())


def editor_drag(what, target, drag):
    """drag() moves a key of A in the editor target, with one mouse move (one command, one callback)."""
    before = key_frames(a)
    history0 = app.getUndoHistory()
    index0 = app.getUndoIndex()
    editor0 = NatronGuiTest.getUndoStack(target)
    panel0 = NatronGuiTest.getUndoStack(node)
    del calls[:]
    drag()
    after = key_frames(a)
    editor1 = NatronGuiTest.getUndoStack(target)
    print("after the drag in %s: keys %r, B %r, callbacks %r, history %r, index %d, %r, Edit > %r"
          % (what, after, b.getValue(), calls, app.getUndoHistory(), app.getUndoIndex(), editor1, undo_action_text()))
    check(after != before and len(calls) == 1, "the drag in %s: keys %r, callbacks %r" % (what, after, calls))
    check_close(b.getValue(), 2 * a.getValue(), 1e-9, "the callback set B after the drag in %s" % what)
    check(app.getUndoIndex() == index0 + 1 and app.getUndoHistory() == history0[:index0] + ["Callback"],
          "the callback's group of the drag in %s is not a step of the node graph: %r, index %d (before %r, index %d)"
          % (what, app.getUndoHistory(), app.getUndoIndex(), history0, index0))
    check(editor1["index"] == editor0["index"] + 1, "the drag is not one step of %s: %r (before %r)"
          % (what, editor1, editor0))
    check(NatronGuiTest.getUndoStack(node) == panel0, "the drag in %s changed the panel's stack: %r, not %r"
          % (what, NatronGuiTest.getUndoStack(node), panel0))
    history = app.getUndoHistory()
    index = app.getUndoIndex()
    check(undo_action_text() == "Undo " + editor1["commands"][-1], "after the drag in %s, Edit > %r"
          % (what, undo_action_text()))
    for rnd in range(2):
        for name, step, expected in (("undo", undo, before), ("redo", redo, after)):
            if rnd == 0 and name == "undo":
                undo_action().trigger()  # Edit > Undo, with the focus where it is
                wait_idle()
            else:
                step(target)
            label = "round %d, the %s of the drag in %s" % (rnd, name, what)
            check(key_frames(a) == expected, "%s: %r, not %r" % (label, key_frames(a), expected))
            check_close(b.getValue(), 2 * a.getValue(), 1e-9, "%s: the callback set B" % label)
            check(app.getUndoHistory() == history and app.getUndoIndex() == index,
                  "%s: the callback's group changed the node graph's stack: %r, index %d"
                  % (label, app.getUndoHistory(), app.getUndoIndex()))


__main__.natronTestEditorCallback = onKeysChanged
node.getParam("onParamChanged").set("natronTestEditorCallback")
row = "%s/%s" % (node.getLabel(), a.getLabel())

CE = "curveEditor"
show_tab("CurveEditor")
click_tree_item("CurveEditorTree", row)
NatronGuiTest.sendKey(CE, "A")  # frame all
wait_idle()


def curve_editor_drag():
    NatronGuiTest.drag(CE, 1, 1.0, 1, 2.0, steps=1)  # the key at frame 1, from 1 to 2
    wait_idle()


editor_drag("the Curve Editor", CE, curve_editor_drag)

DS = "dopeSheetEditor"
show_tab("DopeSheetEditor")
row_y = NatronGuiTest.getTreeItemPosition("DopeSheetHierarchy", row)[1]
NatronGuiTest.sendKey(DS, "Ctrl+A")
NatronGuiTest.sendKey(DS, "F")  # frame the selection
wait_idle()
click(DS, 20, row_y)  # clears the selection (and moves the current frame to 20)
wait_idle()
app.timelineSetTime(2)
wait_idle()


def dope_sheet_drag():
    NatronGuiTest.drag(DS, 1, row_y, 3, row_y, steps=1)  # the key at frame 1, to frame 3
    wait_idle()


editor_drag("the Dope Sheet", DS, dope_sheet_drag)

node.getParam("onParamChanged").set("")
print("undo groups: a callback run by a panel's undo or redo pushes no step; its group for a Curve Editor or Dope "
      "Sheet edit is a step of the node graph")
