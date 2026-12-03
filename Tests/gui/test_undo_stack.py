# NatronGuiTest.getUndoStack() (#1922): the undo stack of a node's settings panel, which holds its parameter
# and overlay edits, and of the panels. A drag of the overlay of net.natron.test.OverlayDrag in the viewer adds
# one command to the stack of the node's panel, Ctrl+Z decrements its index and the redo shortcut increments
# it; an app.undoGroup() block adds one command to the node graph's stack (#1455), the one App.undo() uses.
import NatronGuiTest
from natrontest import *

DRAG = "net.natron.test.OverlayDrag"
require_plugin(GENERATOR)
require_plugin(DRAG)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
node = app.createNode(DRAG)
node.connectInput(0, gen)
viewer.connectInput(0, node)
open_settings_panel(node)
fit_viewer()

stack = NatronGuiTest.getUndoStack(node)
check(stack == NatronGuiTest.getUndoStack(node.getScriptName()), "the node and its name give different stacks")
check(stack["index"] == len(stack["commands"]), "a new stack is not at its end: %r" % (stack,))
check(sorted(stack.keys()) == ["commands", "index"], "getUndoStack() returned %r" % (stack,))
n = stack["index"]

cx, cy = rod_center(gen)
NatronGuiTest.drag("Viewer1", cx, cy, cx + 100, cy, steps=10)
wait_idle()
stack = NatronGuiTest.getUndoStack(node)
print("after the drag: %r" % (stack,))
check(stack["index"] == n + 1 and len(stack["commands"]) == n + 1, "the drag did not add one command: %r" % (stack,))
check(stack["commands"][-1], "the command of the drag has no text")

NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
wait_idle()
stack = NatronGuiTest.getUndoStack(node)
check(stack["index"] == n and len(stack["commands"]) == n + 1, "Ctrl+Z did not decrement the index: %r" % (stack,))
check(node.getParam("x").getValue() == 0.0, "Ctrl+Z did not undo the drag")
redo("Viewer1")
check(NatronGuiTest.getUndoStack(node)["index"] == n + 1, "the redo did not increment the index")

# app.undoGroup(): one command on the node graph's stack
graph = NatronGuiTest.getUndoStack("nodeGraph")
with app.undoGroup("Two values"):
    gen.getParam("par").setValue(2.0)
    gen.getParam("fps").setValue(12.0)
after = NatronGuiTest.getUndoStack("nodeGraph")
check(after["index"] == graph["index"] + 1 and after["commands"][-1] == "Two values",
      "the undo group did not add one command to the node graph's stack: %r then %r" % (graph, after))
check(after["commands"] == app.getUndoHistory() and after["index"] == app.getUndoIndex(),
      "the node graph's stack is not the one of App.undo(): %r, %r, %r" % (after, app.getUndoHistory(), app.getUndoIndex()))

# the panels' stacks, and the errors
for panel in ("curveEditor", "dopeSheetEditor", "NodeGraph"):
    s = NatronGuiTest.getUndoStack(panel)
    check(isinstance(s["index"], int) and isinstance(s["commands"], list), "getUndoStack(%r) returned %r" % (panel, s))
for bad in ("NoSuchNode", 3):
    try:
        NatronGuiTest.getUndoStack(bad)
        raise AssertionError("getUndoStack(%r) did not raise" % (bad,))
    except (ValueError, TypeError):
        pass
