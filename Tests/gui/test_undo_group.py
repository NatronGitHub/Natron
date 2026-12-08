# Undo groups (#1455): the Python edits made in "with app.undoGroup(text):" are one undo step on the
# node graph's undo stack; outside a group, Python edits stay non-undoable. A node deleted in a group is kept for undo
# and refuses every use; outside a group, destroy() frees the node, and what refers to it raises (#2371).
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

viewer = viewer_node(app)
history0 = app.getUndoHistory()

# outside a group: not undoable
gen0 = app.createNode(GENERATOR)
gen0.getParam("par").setValue(2.0)
check(app.getUndoHistory() == history0, "Python edits outside a group are not undoable: %r" % app.getUndoHistory())

# createNode / connect / setValue / setValueAtTime / delete in one (nested) group
with app.undoGroup("Bake"):
    gen = app.createNode(GENERATOR)
    name = gen.getScriptName()
    with app.undoGroup("Inner"):  # nested: no undo step of its own
        viewer.connectInput(0, gen)
        par = gen.getParam("par")
        par.setValue(1.5)
        par.setValueAtTime(3.0, 10)
    gen0.destroy()
wait_idle()

history = app.getUndoHistory()
check(len(history) == len(history0) + 1 and history[-1] == "Bake", "one undo step 'Bake': %r" % history)
check(app.getUndoIndex() == len(history), "the group is done")
check(app.getNode(gen0.getScriptName()) is None, "gen0 is deleted")


def raises_deleted(what, f):
    """f() raises RuntimeError("Node X was deleted"): gen0 is kept for undo, and refuses every use."""
    try:
        f()
    except RuntimeError as e:
        check("was deleted" in str(e), "%s: %s" % (what, e))
    else:
        check(False, "%s on a deleted node did not raise" % what)


raises_deleted("selectNode", lambda: app.selectNode(gen0, False))
raises_deleted("deselectNode", lambda: app.deselectNode(gen0))
raises_deleted("setSelection", lambda: app.setSelection([gen0]))
raises_deleted("renderBlocking", lambda: app.renderBlocking(gen0, 1, 1))

app.undo()
wait_idle()
check(app.getNode(name) is None, "undo removed the created node")
restored = app.getNode(gen0.getScriptName())
check(restored is not None, "undo restored the deleted node")
check(restored is not None and abs(restored.getParam("par").getValue() - 2.0) < 1e-9, "the deleted node has its value")
check(viewer.getInput(0) is None, "undo disconnected the viewer from the created node")

app.redo()
wait_idle()
gen = app.getNode(name)
check(gen is not None, "redo restored the created node")
check(same_node(viewer.getInput(0), gen), "redo reconnected the viewer")
par = gen.getParam("par")
check(abs(par.getValueAtTime(10) - 3.0) < 1e-9, "redo restored the keyframe at 10: %r" % par.getValueAtTime(10))
check(app.getNode(gen0.getScriptName()) is None, "redo deleted gen0 again")

# an exception inside the group ends it, and its edits are still one undo step
before = (par.getValueAtTime(1), par.getValueAtTime(10))
try:
    with app.undoGroup("Failing"):
        par.setValue(4.0)
        raise ValueError("expected")
except ValueError:
    pass
check(app.getUndoHistory()[-1] == "Failing", "the group ended on the exception: %r" % app.getUndoHistory())
app.undo()
wait_idle()
after = (par.getValueAtTime(1), par.getValueAtTime(10))
check(after == before, "undo restored the values before 'Failing': %r, expected %r" % (after, before))

# endUndoGroup() without a group raises
try:
    app.endUndoGroup()
    raise AssertionError("endUndoGroup() without a group did not raise")
except RuntimeError:
    pass

# app.undo() inside an open group raises
with app.undoGroup("Open"):
    try:
        app.undo()
        raise AssertionError("app.undo() in an open group did not raise")
    except RuntimeError:
        pass

# an expression and a link added in a group are removed by undo, and restored by redo
g1 = app.createNode(GENERATOR)
g2 = app.createNode(GENERATOR)
p1, p2 = g1.getParam("par"), g2.getParam("par")
with app.undoGroup("Links"):
    p1.setExpression("2 * 3", False)
    p2.slaveTo(p1, 0, 0)
wait_idle()
check(p1.getExpression(0)[0] != "", "the expression is set")
app.undo()
wait_idle()
check(p1.getExpression(0)[0] == "", "undo removed the expression: %r" % (p1.getExpression(0)[0],))
p1.setValue(3.0)
check_close(p2.getValue(), 1.0, 1e-9, "undo removed the link (p2 does not follow p1)")
p1.setValue(1.0)  # back to its state before the group: otherwise redo would keep it (see below)
app.redo()
wait_idle()
check(p1.getExpression(0)[0] == "2 * 3", "redo restored the expression")

# a knob changed after the group keeps its value when the group is undone
p3 = app.createNode(GENERATOR).getParam("par")
with app.undoGroup("Later"):
    p3.setValue(7.0)
p3.setValue(9.0)  # outside a group: not undoable, like an edit on another undo stack
app.undo()
wait_idle()
check_close(p3.getValue(), 9.0, 1e-9, "undo kept the value changed after the group")

# the GuiApp functions that take a deleted Group raise too
deleted_group = app.createNode("fr.inria.built-in.Group")
with app.undoGroup("Delete group"):
    deleted_group.destroy()
raises_deleted("getSelectedNodes", lambda: app.getSelectedNodes(deleted_group))
raises_deleted("clearSelection", lambda: app.clearSelection(deleted_group))
app.undo()
wait_idle()
check(app.getNode(deleted_group.getScriptName()) is not None, "undo restored the deleted Group")


# outside an undo group, destroy() frees the node: the GuiApp functions and the PyViewer of a destroyed Viewer raise
# RuntimeError("The node was destroyed") (PyViewer.getCurrentFrame() crashed)
def raises_destroyed(what, f):
    """f() raises RuntimeError("The node was destroyed")."""
    try:
        f()
    except RuntimeError as e:
        check(str(e) == "The node was destroyed", "%s: %s" % (what, e))
    else:
        check(False, "%s on a destroyed node did not raise" % what)


viewer2 = app.createNode("fr.inria.built-in.Viewer")
wait_idle()
pyviewer = app.getViewer(viewer2.getScriptName())
check(pyviewer is not None, "no PyViewer for %s" % viewer2.getScriptName())
destroyed = app.createNode(GENERATOR)
viewer2.destroy()
destroyed.destroy()
wait_idle()
raises_destroyed("PyViewer.getCurrentFrame", lambda: pyviewer.getCurrentFrame())
raises_destroyed("PyViewer.seek", lambda: pyviewer.seek(1))
raises_destroyed("PyViewer.getFrameRange", lambda: pyviewer.getFrameRange())
raises_destroyed("PyViewer.getZoom", lambda: pyviewer.getZoom())
raises_destroyed("PyViewer.getPixel", lambda: pyviewer.getPixel(0., 0.))
raises_destroyed("PyViewer.getImage", lambda: pyviewer.getImage())
raises_destroyed("PyViewer.getPlaybackMode", lambda: pyviewer.getPlaybackMode())
raises_destroyed("PyViewer.getCompositingOperator", lambda: pyviewer.getCompositingOperator())
raises_destroyed("PyViewer.getChannels", lambda: pyviewer.getChannels())
raises_destroyed("selectNode", lambda: app.selectNode(destroyed, False))
raises_destroyed("renderBlocking", lambda: app.renderBlocking(destroyed, 1, 1))
raises_destroyed("renderBlocking(tasks)", lambda: app.renderBlocking([(destroyed, 1, 1, 1)]))
print("undo groups: one undo step per group; deleted and destroyed nodes raise")
