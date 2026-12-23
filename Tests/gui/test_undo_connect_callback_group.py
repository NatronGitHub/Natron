# The undo and the redo of a Node Graph command run Python callbacks: here onInputChanged, by the undo and the redo of a
# connection (#3065). A callback that begins its own undo group then records nothing, as for the undo of an undo group
# (test_undo_group_callback_on_undo.py): its step was pushed onto the stack that was undoing, which dropped the
# connection to redo and counted the callback's edits as undone.
import __main__

import NatronGuiTest
from natrontest import *

require_plugin("net.sf.openfx.NoOpPlugin")
source = dot("Source", 0, 0)
target = app.createNode("net.sf.openfx.NoOpPlugin")  # (a Dot has no onInputChanged parameter)
target.setScriptName("Target")
target.setPosition(0, 200)
counter = target.createDoubleParam("natronTestCounter", "Counter")
wait_idle()


def onInputChanged(inputIndex, thisNode, thisGroup, app):
    """Counts the input changes, in its own undo group."""
    del inputIndex, thisGroup  # unused
    with app.undoGroup("Callback"):
        param = thisNode.getParam("natronTestCounter")
        param.setValue(param.getValue() + 1)


__main__.natronTestInputChanged = onInputChanged
target.getParam("onInputChanged").set("natronTestInputChanged")
wait_idle()

x0, y0 = edge_point(target, 0, 0.9)
cx, cy = node_center(source)
NatronGuiTest.drag("NodeGraph", x0, y0, cx, cy)
wait_idle()
check(input_name(target, 0) == "Source", "the drag did not connect Target: %r" % input_name(target, 0))
connected = counter.getValue()
check(connected >= 1, "the connection did not run the callback")
history = app.getUndoHistory()
index = app.getUndoIndex()
# (the callback's group of the connection itself is its own step: #3172)
check(history[-1].startswith("Connect"), "the last step is not the connection: %r" % history)

for i in range(2):
    before = counter.getValue()
    undo()
    check(target.getInput(0) is None, "undo %d did not disconnect Target: %r" % (i, input_name(target, 0)))
    check(counter.getValue() > before, "undo %d did not run the callback" % i)
    check(app.getUndoHistory() == history, "undo %d changed the history: %r, expected %r" % (i, app.getUndoHistory(), history))
    check(app.getUndoIndex() == index - 1, "undo %d: index %d, expected %d" % (i, app.getUndoIndex(), index - 1))

    before = counter.getValue()
    redo()
    check(input_name(target, 0) == "Source", "redo %d did not connect Target: %r" % (i, input_name(target, 0)))
    check(counter.getValue() > before, "redo %d did not run the callback" % i)
    check(app.getUndoHistory() == history, "redo %d changed the history: %r, expected %r" % (i, app.getUndoHistory(), history))
    check(app.getUndoIndex() == index, "redo %d: index %d, expected %d" % (i, app.getUndoIndex(), index))

target.getParam("onInputChanged").set("")
print("Node Graph undo: a callback run by the undo or the redo of a connection pushes no step")
