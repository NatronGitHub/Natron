# The undo and the redo of an undo group (app.undoGroup()) call the onParamChanged callback of the nodes whose
# parameters they restore, as a user edit (#2788). A callback that begins its own undo group then records nothing:
# its step would be pushed onto the node graph's undo stack while that stack undoes or redoes, which dropped the steps
# to redo and counted the callback's edits as undone. The undo history stays the script's, and the redo still works.
import __main__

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


__main__.natronTestUndoGroupCallback = onParamChanged
node.getParam("onParamChanged").set("natronTestUndoGroupCallback")

with app.undoGroup("Set A"):
    a.setValue(3.0)
wait_idle()
history = app.getUndoHistory()
check(history[-1] == "Set A", "the script's step: %r" % history)
check(calls == [], "the script's edit is not a user edit: callbacks %r" % calls)
index = app.getUndoIndex()

app.undo()
wait_idle()
check(calls == [0.0], "the undo ran the callback once: %r" % calls)
check_close(a.getValue(), 0.0, 1e-9, "undo of the step: A")
check_close(b.getValue(), 0.0, 1e-9, "the callback set B")
check(app.getUndoHistory() == history, "the callback's group pushed a step during the undo: %r" % app.getUndoHistory())
check(app.getUndoIndex() == index - 1, "undo index %d, expected %d" % (app.getUndoIndex(), index - 1))

app.redo()
wait_idle()
check(calls == [0.0, 3.0], "the redo ran the callback once: %r" % calls)
check_close(a.getValue(), 3.0, 1e-9, "redo of the step: A")
check_close(b.getValue(), 6.0, 1e-9, "the callback set B")
check(app.getUndoHistory() == history, "the callback's group pushed a step during the redo: %r" % app.getUndoHistory())
check(app.getUndoIndex() == index, "redo index %d, expected %d" % (app.getUndoIndex(), index))

node.getParam("onParamChanged").set("")
print("undo groups: a callback run by the undo or the redo of a group pushes no step")
