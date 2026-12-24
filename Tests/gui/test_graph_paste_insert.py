# Node Graph (#819, https://github.com/NatronGitHub/Natron/issues/819): Edit > Paste (Ctrl+V) of a single node, with
# one node selected, inserts the pasted node after the selected one and connects it, as a node created then; the
# undo of the paste removes it and gives back the old connection, and the redo inserts it again. With a Viewer
# selected, the pasted node becomes its input, above it. A node that can't be connected after the selected one (a Read
# after a Read) stays where it was pasted. Without a selection the pasted node is not connected, and
# GuiApp.pasteNodes() (Python) does not connect either.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def new_nodes(before):
    return [n for n in app.getChildren() if n.getScriptName() not in before]


def paste(with_key):
    """Pastes the clipboard (Ctrl+V in the node graph, or GuiApp.pasteNodes()); returns the single pasted node."""
    before = set(n.getScriptName() for n in app.getChildren())
    if with_key:
        NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
    else:
        app.pasteNodes()
    wait_idle()
    new = new_nodes(before)
    check(len(new) == 1, "the paste created %d nodes" % len(new))
    return new[0]


a = dot("A", 0, 0)
b = dot("B", 0, 400)
c = dot("C", 400, 200)
b.connectInput(0, a)
wait_idle()

# copy C, select A, Ctrl+V: A -> pasted -> B
app.clearSelection()
app.selectNode(c, True)
app.copySelectedNodes()
app.clearSelection()
app.selectNode(a, True)
pasted = paste(True)
check(input_name(pasted, 0) == "A", "the input of the pasted node is %r, not A" % input_name(pasted, 0))
check(input_name(b, 0) == pasted.getScriptName(), "the input of B is %r, not the pasted node %s"
      % (input_name(b, 0), pasted.getScriptName()))
_, py = pasted.getPosition()
_, ay = a.getPosition()
check(py > ay, "the pasted node is at y=%g, not below A (y=%g)" % (py, ay))

# its undo removes it and connects B to A again; the redo inserts it again
undo()
check(input_name(b, 0) == "A", "after the undo of the paste, the input of B is %r, not A" % input_name(b, 0))
redo()
check(input_name(pasted, 0) == "A" and input_name(b, 0) == pasted.getScriptName(),
      "after the redo of the paste: pasted<-%r, B<-%r" % (input_name(pasted, 0), input_name(b, 0)))
undo()
check(input_name(b, 0) == "A", "after the second undo of the paste, the input of B is %r, not A" % input_name(b, 0))

# a Viewer selected: the pasted node is its input, above it
viewer = viewer_node(app)
viewer.disconnectInput(0)
wait_idle()
app.clearSelection()
app.selectNode(viewer, True)
above = paste(True)
check(input_name(viewer, 0) == above.getScriptName(), "with the Viewer selected, the input of the Viewer is %r, not"
      " the pasted node %s" % (input_name(viewer, 0), above.getScriptName()))
_, vy = viewer.getPosition()
_, uy = above.getPosition()
check(uy < vy, "the node pasted for the Viewer is at y=%g, not above it (y=%g)" % (uy, vy))
viewer.disconnectInput(0)
above.destroy()
wait_idle()

# without a selection: not connected
app.clearSelection()
alone = paste(True)
check(alone.getInput(0) is None and input_name(b, 0) == "A",
      "a paste without a selection: pasted<-%r, B<-%r" % (input_name(alone, 0), input_name(b, 0)))

# GuiApp.pasteNodes() keeps its behaviour: no connection, even with a selection
app.clearSelection()
app.selectNode(a, True)
scripted = paste(False)
check(scripted.getInput(0) is None and input_name(b, 0) == "A",
      "GuiApp.pasteNodes(): pasted<-%r, B<-%r" % (input_name(scripted, 0), input_name(b, 0)))

# a Read pasted with a Read selected: not connected, where it was pasted (as without a selection)
READ = "fr.inria.built-in.Read"
read = app.createNode(READ)
check(read is not None, "createNode(%s) failed" % READ)
wait_idle()
app.clearSelection()
app.selectNode(read, True)
app.copySelectedNodes()
app.clearSelection()
free = paste(True)
free_pos = free.getPosition()
free.destroy()
wait_idle()
app.clearSelection()
app.selectNode(read, True)
after_read = paste(True)
check(not read.getOutputs() and after_read.getPosition() == free_pos,
      "a Read pasted with a Read selected: outputs of the Read %r, at %r, not %r"
      % ([n.getScriptName() for n in read.getOutputs()], after_read.getPosition(), free_pos))
print("a single node pasted with a node selected is inserted after it")
