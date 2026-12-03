# Node Graph (#2316, https://github.com/NatronGitHub/Natron/issues/2316): creating a node with the Tab dialog,
# connecting an input by dragging its arrow onto a node, disconnecting it by dragging the arrow away, and the
# undo and redo of each, as the user does them with the mouse and the keyboard.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def visible_widget(name):
    for w in QtWidgets.QApplication.allWidgets():
        if w.objectName() == name and w.isVisible():
            return w
    return None


def edge_point(node, input_nb, t):
    """A point of the arrow of input input_nb of node, at t from its end at the node (0) to its other end (1)."""
    line = NatronGuiTest.getEdgeLine(node.getScriptName(), input_nb)
    check(line is not None, "the input %d arrow of %s is hidden" % (input_nb, node.getScriptName()))
    (x1, y1), (x2, y2) = line
    return (x1 + (x2 - x1) * t, y1 + (y2 - y1) * t)


def input_name(node, i):
    inp = node.getInput(i)
    return None if inp is None else inp.getScriptName()


# Tab in the node graph opens the node creation dialog; typing a name and Return creates the node at the cursor
# (with no node selected: a click on the background deselects the Viewer, next to which it would go otherwise)
click("NodeGraph", 300, 300)
check(not selected_names(), "the click on the background kept %r selected" % selected_names())
before = set(n.getScriptName() for n in app.getChildren())
NatronGuiTest.sendKey("NodeGraph", "Tab")
wait_idle()
check(visible_widget("nodeCreationDialog") is not None, "Tab did not open the node creation dialog")
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "D, O, T")
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Return")
wait_idle()
check(visible_widget("nodeCreationDialog") is None, "Return did not close the node creation dialog")
created = [n for n in app.getChildren() if n.getScriptName() not in before]
check(len(created) == 1 and created[0].getPluginID() == DOT,
      "the dialog created %r instead of a Dot" % [n.getScriptName() for n in created])
dot = created[0]
name = dot.getScriptName()
cx, cy = node_center(dot)
check(abs(cx - 300) < 100 and abs(cy - 300) < 100, "the Dot is not created at the cursor: centre (%g, %g)" % (cx, cy))
# the undo step is named (Edit > Undo used to say just "Undo")
check(app.getUndoHistory()[-1] == "Add node", "the undo step of the creation: %r" % app.getUndoHistory()[-1:])

undo()
check(app.getNode(name) is None, "undo did not remove the created node")
redo()
dot = app.getNode(name)
check(dot is not None, "redo did not create the node again")

# Escape closes the dialog without creating a node
count = len(app.getChildren())
NatronGuiTest.sendKey("NodeGraph", "Tab")
wait_idle()
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "D, O, T")
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Escape")
wait_idle()
check(visible_widget("nodeCreationDialog") is None, "Escape did not close the node creation dialog")
check(len(app.getChildren()) == count, "Escape created a node")

# connect: drag the tail of the unconnected input arrow of B onto A
a = app.createNode(DOT)
a.setPosition(0, 0)
b = app.createNode(DOT)
b.setPosition(0, 200)
c = app.createNode(DOT)
c.setPosition(300, 0)
wait_idle()
x0, y0 = edge_point(b, 0, 0.9)
ax, ay = node_center(a)
NatronGuiTest.drag("NodeGraph", x0, y0, ax, ay)
wait_idle()
check(input_name(b, 0) == a.getScriptName(), "dragging the arrow of B onto A did not connect it: %r" % input_name(b, 0))
undo()
check(b.getInput(0) is None, "undo did not disconnect B: %r" % input_name(b, 0))
redo()
check(input_name(b, 0) == a.getScriptName(), "redo did not connect B to A: %r" % input_name(b, 0))

# reconnect: drag the connected arrow from A onto C
x0, y0 = edge_point(b, 0, 0.3)
cx, cy = node_center(c)
NatronGuiTest.drag("NodeGraph", x0, y0, cx, cy)
wait_idle()
check(input_name(b, 0) == c.getScriptName(), "dragging the arrow of B onto C did not reconnect it: %r" % input_name(b,
      0))
undo()
check(input_name(b, 0) == a.getScriptName(), "undo did not reconnect B to A: %r" % input_name(b, 0))

# disconnect: drag the arrow to an empty area
x0, y0 = edge_point(b, 0, 0.3)
NatronGuiTest.drag("NodeGraph", x0, y0, -400, 100)
wait_idle()
check(b.getInput(0) is None, "dragging the arrow to an empty area did not disconnect B: %r" % input_name(b, 0))
undo()
check(input_name(b, 0) == a.getScriptName(), "undo did not reconnect B to A: %r" % input_name(b, 0))
redo()
check(b.getInput(0) is None, "redo did not disconnect B: %r" % input_name(b, 0))

# a node cannot be connected to itself: dropping the arrow of B on B leaves it unconnected
x0, y0 = edge_point(b, 0, 0.9)
bx, by = node_center(b)
NatronGuiTest.drag("NodeGraph", x0, y0, bx, by)
wait_idle()
check(b.getInput(0) is None, "B was connected to itself: %r" % input_name(b, 0))

# nor in a cycle: A -> B, then dropping the input arrow of A on B is refused, silently
b.connectInput(0, a)
wait_idle()
x0, y0 = edge_point(a, 0, 0.9)
bx, by = node_center(b)
NatronGuiTest.clearDialogLog()
NatronGuiTest.drag("NodeGraph", x0, y0, bx, by)
wait_idle()
check(a.getInput(0) is None, "a cycle was made: A's input is %r" % input_name(a, 0))
check(input_name(b, 0) == a.getScriptName(), "B's input changed: %r" % input_name(b, 0))
check(NatronGuiTest.getDialogLog() == [], "dialogs: %r" % NatronGuiTest.getDialogLog())
