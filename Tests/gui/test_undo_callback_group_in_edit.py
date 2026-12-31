# Regression test for #3172 (https://github.com/NatronGitHub/Natron/issues/3172): an undo group that a Python callback
# makes during the user's own edit in a node graph is part of that edit's undo step, not a separate step before it.
# A node's onInputChanged callback sets a parameter from the connection state, inside "with app.undoGroup()":
# - a drag connects the node in the project's graph, then in a Group's graph (whose steps are on its own undo stack);
# - a Ctrl+drag drops the node onto an arrow ("Insert node", whose commands run before they are pushed);
# - the same drop cancelled in the pixel aspect ratio question: the callback's group is undone, and no step is added
#   (that node's callback acts only on a connection, so only the undo of its group sets the parameter back to 0).
# With the node graph's undo limit reached, an edit that changes nothing (a refused rename) adds no step either.
# Each edit is one step; one undo gives back the state before the edit (disconnected, the parameter at 0), and one redo
# the state after it. The group is a child of the step, appended before the edit's command, whose redo() runs the
# callback: an undo undoes the edit first, then the group; a redo redoes the group first, then the edit. The callback
# runs again in the undo and the redo of the edit, where its group records nothing
# (test_undo_connect_callback_group.py), and records what it sees, which shows that order.
# Needs openfx-misc (NoOp; Rectangle, Reformat and Merge for the cancelled drop).
import __main__

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

NOOP = "net.sf.openfx.NoOpPlugin"
RECTANGLE = "net.sf.openfx.Rectangle"
MERGE = "net.sf.openfx.MergePlugin"
REFORMAT = "net.sf.openfx.Reformat"
for p in (NOOP, RECTANGLE, MERGE, REFORMAT):
    require_plugin(p)

# what the callback saw at each call: (whether input 0 is connected, the parameter's value before it sets it)
seen = []


def onInputChanged(inputIndex, thisNode, thisGroup, app):
    """Sets natronTestConnected to 1 if input 0 is connected, else 0, in its own undo group."""
    del inputIndex, thisGroup  # unused
    param = thisNode.getParam("natronTestConnected")
    seen.append((thisNode.getInput(0) is not None, param.getValue()))
    with app.undoGroup("Callback"):
        param.setValue(1 if thisNode.getInput(0) is not None else 0)


__main__.natronTestInputChanged = onInputChanged


def onInputConnected(inputIndex, thisNode, thisGroup, app):
    """Sets natronTestConnected to 1 if input 0 is connected, in its own undo group; does nothing otherwise, so that
    only the undo of its group sets it back to 0."""
    del inputIndex, thisGroup  # unused
    param = thisNode.getParam("natronTestConnected")
    seen.append((thisNode.getInput(0) is not None, param.getValue()))
    if thisNode.getInput(0) is not None:
        with app.undoGroup("Callback"):
            param.setValue(1)


__main__.natronTestInputConnected = onInputConnected


def callback_node(name, x, y, group=None, callback="natronTestInputChanged"):
    """A NoOp (a Dot has no onInputChanged parameter) with the callback and its parameter natronTestConnected."""
    node = app.createNode(NOOP, -1, group) if group is not None else app.createNode(NOOP)
    check(node is not None, "createNode(%s) failed" % NOOP)
    check(node.setScriptName(name), "setScriptName(%s) failed" % name)
    node.setPosition(x, y)
    node.createIntParam("natronTestConnected", "Connected")
    node.getParam("onInputChanged").set(callback)
    return node


def check_one_step(node, connected, what, edit, undo_target="NodeGraph", main_history=None):
    """edit, just made, connected input 0 of node to connected (a name) and is one step on the stack of undo_target:
    one undo gives back the state before it, one redo the state after it, twice. main_history: with a Group's graph,
    the history of the project's graph, which must not change."""
    state = node.getParam("natronTestConnected")
    check(input_name(node, 0) == connected,
          "%s did not connect %s: %r" % (what, node.getScriptName(), input_name(node, 0)))
    check(state.getValue() == 1, "%s did not run the callback: %d" % (what, state.getValue()))
    check(seen[-1] == (True, 0), "%s: the callback saw %r, not (True, 0)" % (what, seen[-1]))
    after = app.getUndoHistory()
    index = app.getUndoIndex()
    if main_history is not None:
        check(after == main_history[0] and index == main_history[1],
              "%s: the callback's group went to the project's graph: %r, index %d (was %r, %d)"
              % (what, after, index, main_history[0], main_history[1]))
    else:
        check(after[index - 1].startswith(edit), "%s: the last step is %r, not %s" % (what, after[index - 1], edit))
    for i in range(2):
        undo(undo_target)
        check(node.getInput(0) is None and state.getValue() == 0,
              "%s, undo %d: %s's input %r, the parameter %d (expected None, 0): the edit and the callback's group are "
              "not one step" % (what, i, node.getScriptName(), input_name(node, 0), state.getValue()))
        # the edit is undone first: the callback, which runs then, sees the parameter of the connected state
        check(seen[-1] == (False, 1), "%s, undo %d: the callback saw %r, not (False, 1)" % (what, i, seen[-1]))
        redo(undo_target)
        check(input_name(node, 0) == connected and state.getValue() == 1,
              "%s, redo %d: %s's input %r, the parameter %d (expected %s, 1)"
              % (what, i, node.getScriptName(), input_name(node, 0), state.getValue(), connected))
        # the group is redone first: the callback, which runs when the edit is redone, sees the parameter at 1
        check(seen[-1] == (True, 1), "%s, redo %d: the callback saw %r, not (True, 1)" % (what, i, seen[-1]))
        check(app.getUndoHistory() == after and app.getUndoIndex() == index,
              "%s, undo and redo %d changed the history: %r, index %d (expected %r, %d)"
              % (what, i, app.getUndoHistory(), app.getUndoIndex(), after, index))


def drag_input_to(node_path, input_nb, target, x1, y1):
    """Drags the input arrow input_nb of the node whose path is node_path to (x1, y1) in the node graph target."""
    (ax, ay), (bx, by) = NatronGuiTest.getEdgeLine(node_path, input_nb)
    NatronGuiTest.drag(target, ax + (bx - ax) * 0.9, ay + (by - ay) * 0.9, x1, y1)
    wait_idle()


# a connection in the project's graph: one step on the project's stack
give_graph_room(width_share=0.8)  # room for the nodes and the drags on a small screen
source = dot("Source", 0, 0)
target = callback_node("Target", 0, 200)
wait_idle()
history, index = app.getUndoHistory(), app.getUndoIndex()
drag_input_to("Target", 0, "NodeGraph", *node_center(source))
check(len(app.getUndoHistory()) == len(history) + 1 and app.getUndoIndex() == index + 1,
      "the connection and the callback's group are not one step: %r (was %r), index %d (was %d)"
      % (app.getUndoHistory(), history, app.getUndoIndex(), index))
check_one_step(target, "Source", "the connection", "Connect")

# a connection in a Group's graph: one step on the Group's stack, nothing on the project's
group = app.createNode("fr.inria.built-in.Group")
check(group is not None, "createNode(Group) failed")
check(group.setScriptName("CallbackGroup"), "setScriptName(CallbackGroup) failed")
group.setPosition(400, 0)
inner_source = app.createNode(DOT, -1, group)
check(inner_source is not None and inner_source.setScriptName("InnerSource"), "the Dot in the Group was not created")
inner_source.setPosition(300, 0)
inner_target = callback_node("InnerTarget", 300, 200, group)
wait_idle()
graph = graph_target(group)
main = (app.getUndoHistory(), app.getUndoIndex())
drag_input_to("CallbackGroup.InnerTarget", 0, graph, *node_center(inner_source))
check_one_step(inner_target, "InnerSource", "the connection in a Group", "Connect", undo_target=graph,
               main_history=main)

# a node dropped onto an arrow: the insertion's commands run before their push
up = dot("Up", 800, 0)
down = dot("Down", 800, 400)
check(down.connectInput(0, up), "Up is not connected to Down")
inserted = callback_node("Inserted", 1000, 200)
wait_idle()
history, index = app.getUndoHistory(), app.getUndoIndex()
(x1, y1), (x2, y2) = node_center(up), node_center(down)  # the arrow goes from centre to centre
x0, y0 = node_center(inserted)
NatronGuiTest.drag("NodeGraph", x0, y0, (x1 + x2) / 2.0, (y1 + y2) / 2.0, steps=20, modifiers="Ctrl")
wait_idle()
check(input_name(down, 0) == "Inserted", "the drop did not insert the node: Down's input %r" % input_name(down, 0))
# the drag is a move step, then the insertion's step, which has the callback's group
new_steps = app.getUndoHistory()[index:app.getUndoIndex()]
check(new_steps and new_steps[-1].startswith("Insert node") and not any(t.startswith("Callback") for t in new_steps),
      "the insertion and the callback's group are not one step: %r (was %r)" % (app.getUndoHistory(), history))
check_one_step(inserted, "Up", "the insertion", "Insert node")

# the same drop cancelled: a node dropped onto the arrow from a source of pixel aspect ratio 2 to a Merge whose other
# input has 1 asks whether to insert a Reformat; Cancel undoes the insertion, and the callback's group, already in the
# step, is undone with it: the history doesn't change and the parameter is back to 0
square = app.createNode(RECTANGLE)
square.setPosition(0, 700)
anamorphic = app.createNode(REFORMAT)
anamorphic.setPosition(300, 700)
set_option(anamorphic, "reformatType", "box")
set_option(anamorphic, "resize", "distort")
fmt = square.getOutputFormat()
anamorphic.getParam("boxSize").set((fmt.x2 - fmt.x1) // 2, fmt.y2 - fmt.y1)
anamorphic.getParam("boxFixed").set(True)
check(anamorphic.connectInput(0, square), "could not connect the Reformat")
merge = app.createNode(MERGE)
merge.setPosition(150, 1100)
check(merge.connectInput(input_index(merge, "B"), square), "could not connect B of the Merge")
# connected while its PAR is still 1: connectInput() refuses a different PAR
check(merge.connectInput(input_index(merge, "A"), anamorphic), "could not connect A of the Merge")
anamorphic.getParam("boxPar").set(2.)
# a callback that only acts on a connection: the 0 after Cancel can only come from the undo of its group
cancelled = callback_node("Cancelled", -300, 900, callback="natronTestInputConnected")
app.clearSelection()
wait_idle()
# only the arrows of the nodes in the view are candidates for a drop: show them all
NatronGuiTest.sendKey("NodeGraph", "F")
wait_idle()
check(anamorphic.getPixelAspectRatio() == 2., "the Reformat has PAR %g" % anamorphic.getPixelAspectRatio())
history, index = app.getUndoHistory(), app.getUndoIndex()
del seen[:]
# the arrow of A, which doesn't end at the centre of the Merge
(x1, y1), (x2, y2) = NatronGuiTest.getEdgeLine(merge.getScriptName(), input_index(merge, "A"))
x0, y0 = node_center(cancelled)
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["cancel"])
NatronGuiTest.drag("NodeGraph", x0, y0, (x1 + x2) / 2.0, (y1 + y2) / 2.0, steps=20, modifiers="Ctrl")
wait_idle()
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["type"] == "dialog", "the cancelled drop: the dialogs shown %r (the Merge's A %r, "
      "the history %r)" % (log, input_name(merge, input_index(merge, "A")), app.getUndoHistory()[index:]))
check(input_name(merge, input_index(merge, "A")) == anamorphic.getScriptName() and cancelled.getInput(0) is None,
      "Cancel inserted the node: the Merge's A %r, its input %r"
      % (input_name(merge, input_index(merge, "A")), input_name(cancelled, 0)))
check(seen and seen[0] == (True, 0), "the drop did not run the callback while the node was inserted: %r" % (seen,))
# the cancelled insertion's undo ran the callback with the parameter still at 1, which it left
check(seen[-1] == (False, 1), "the undo of the cancelled insertion: the callback saw %r, not (False, 1)" % (seen,))
check(cancelled.getParam("natronTestConnected").getValue() == 0,
      "Cancel left the callback's parameter at %d" % cancelled.getParam("natronTestConnected").getValue())
# the drag before the drop is a move step, as for the insertion above; the cancelled insertion adds none
new_steps = app.getUndoHistory()[index:app.getUndoIndex()]
check(app.getUndoIndex() - index <= 1 and not any(t.startswith(("Insert node", "Callback")) for t in new_steps),
      "the cancelled drop left a step: %r (was %r, index %d)" % (app.getUndoHistory(), history, index))

# at the undo limit, endMacro() deletes the oldest step before the edit's step is the last one: a refused rename (an
# obsolete command) still adds no step, and only the oldest one is lost
limit_param = natron.getSettings().getParam("maxUndoRedo")
old_limit = limit_param.getValue()
limit = 3
limit_param.set(limit)  # clears the node graphs' stacks, then sets their limit
try:
    wait_idle()
    check(undo_index("NodeGraph") == 0, "setting maxUndoRedo did not clear the node graph's stack: %r"
          % (NatronGuiTest.getUndoStack("NodeGraph"),))
    app.setSelection([cancelled])
    for i in range(limit + 1):
        NatronGuiTest.sendKey("NodeGraph", "D")
        wait_idle()
    before = NatronGuiTest.getUndoStack("NodeGraph")
    check(len(before["commands"]) == limit and before["index"] == limit,
          "the node graph's stack is not full at its limit %d: %r" % (limit, before))
    app.selectNode(cancelled, True)
    # kept until it is closed: a top-level widget whose last Python reference goes is deleted by PySide
    dialog = open_rename_dialog()
    field = dialog.findChild(QtWidgets.QLineEdit)
    check(field is not None, "the rename dialog has no field")
    field.selectAll()
    type_text(field, source.getScriptName())
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["ok"])
    press_key(field, "Return")
    wait_idle()
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["type"] == "dialog", "the refused rename: the dialogs shown %r" % (log,))
    check(cancelled.getScriptName() == "Cancelled", "the refused rename renamed the node: %r"
          % cancelled.getScriptName())
    after = NatronGuiTest.getUndoStack("NodeGraph")
    check(after["commands"] == before["commands"][1:] and after["index"] == limit - 1,
          "at the undo limit, the refused rename added a step: %r (was %r)" % (after, before))
finally:
    limit_param.set(old_limit)
    wait_idle()

for node in (target, inner_target, inserted, cancelled):
    node.getParam("onInputChanged").set("")
print("Node Graph undo: a callback's undo group made during an edit is part of the edit's step")
