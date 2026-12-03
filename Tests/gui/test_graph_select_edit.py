# Node Graph (#2316, https://github.com/NatronGitHub/Natron/issues/2316): selecting nodes (click, Shift+click,
# rubber band, Ctrl+A, upstream/downstream with the arrow keys), moving them with the mouse, renaming (N),
# disabling (D), deleting (Backspace) and rearranging (L) them, with the undo and redo of each edit.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

QtCore, QtGui, QtWidgets = qt_modules()


def dot(name, x, y):
    n = app.createNode(DOT)
    check(n is not None, "createNode(Dot) failed")
    n.setScriptName(name)
    n.setLabel(name)
    n.setPosition(x, y)
    return n


def input_name(node, i):
    inp = node.getInput(i)
    return None if inp is None else inp.getScriptName()


# a -> b -> c, and d alone
a = dot("A", 0, 0)
b = dot("B", 0, 150)
c = dot("C", 0, 300)
d = dot("D", 300, 0)
b.connectInput(0, a)
c.connectInput(0, b)
app.clearSelection()
wait_idle()

# click, Shift+click (adds, and removes a selected node), click in an empty area (clears)
click("NodeGraph", *node_center(a))
check(selected_names() == ["A"], "click on A: %r" % selected_names())
click("NodeGraph", *node_center(b))
check(selected_names() == ["B"], "click on B: %r" % selected_names())
click("NodeGraph", *node_center(d), modifiers="Shift")
check(selected_names() == ["B", "D"], "Shift+click on D: %r" % selected_names())
click("NodeGraph", *node_center(b), modifiers="Shift")
check(selected_names() == ["D"], "Shift+click on the selected B: %r" % selected_names())
click("NodeGraph", 600, 600)
check(selected_names() == [], "click in an empty area: %r" % selected_names())

# a rubber band selects the nodes it touches
NatronGuiTest.drag("NodeGraph", -100, -50, 150, 200)
wait_idle()
check(selected_names() == ["A", "B"], "rubber band around A and B: %r" % selected_names())

# Ctrl+A selects all the nodes
NatronGuiTest.sendKey("NodeGraph", "Ctrl+A")
wait_idle()
check(set(["A", "B", "C", "D"]) <= set(selected_names()), "Ctrl+A: %r" % selected_names())

# Up / Down select the input / the output of the selected node
click("NodeGraph", 600, 600)  # a click on a selected node keeps the selection (to drag it)
click("NodeGraph", *node_center(b))
NatronGuiTest.sendKey("NodeGraph", "Up")
wait_idle()
check(selected_names() == ["A"], "Up from B: %r" % selected_names())
NatronGuiTest.sendKey("NodeGraph", "Down")
NatronGuiTest.sendKey("NodeGraph", "Down")
wait_idle()
check(selected_names() == ["C"], "Down, Down from A: %r" % selected_names())

# drag a node: it moves by the mouse motion, the others don't; undo / redo
pos_b, pos_a = b.getPosition(), a.getPosition()
x0, y0 = node_center(b)
NatronGuiTest.drag("NodeGraph", x0, y0, x0 + 120, y0 + 40)
wait_idle()
moved = b.getPosition()
check_close(moved[0] - pos_b[0], 120, 1, "B moved in x")
check_close(moved[1] - pos_b[1], 40, 1, "B moved in y")
check(a.getPosition() == pos_a, "A moved: %r" % (a.getPosition(),))
# the undo step is named from the start (it used to be named only once undone: "Undo" in the Edit menu)
check(app.getUndoHistory()[-1] == "Move node(s)", "the undo step of the move: %r" % app.getUndoHistory()[-1:])
undo()
check(b.getPosition() == pos_b, "undo did not move B back: %r" % (b.getPosition(),))
redo()
check(b.getPosition() == moved, "redo did not move B again: %r, expected %r" % (b.getPosition(), moved))
undo()

# dragging one of the selected nodes moves all of them
app.setSelection([a, d])
pos_d = d.getPosition()
x0, y0 = node_center(a)
NatronGuiTest.drag("NodeGraph", x0, y0, x0 - 50, y0 - 70)
wait_idle()
check_close(a.getPosition()[0] - pos_a[0], -50, 1, "A moved with the selection")
check_close(d.getPosition()[1] - pos_d[1], -70, 1, "D moved with the selection")
undo()
check(a.getPosition() == pos_a and d.getPosition() == pos_d, "undo did not move the selection back")

# N renames the selected node: type the new name in the dialog and Return
app.selectNode(d, True)
NatronGuiTest.sendKey("NodeGraph", "N")
wait_idle()
dialogs = [w for w in QtWidgets.QApplication.topLevelWidgets()
           if w.metaObject().className() == "Natron::EditNodeNameDialog" and w.isVisible()]
check(len(dialogs) == 1, "N did not open the rename dialog: %r" % dialogs)
field = dialogs[0].findChild(QtWidgets.QLineEdit)
check(field is not None and field.text() == "D", "the rename field: %r" % (field and field.text()))
field.selectAll()
type_text(field, "Renamed")  # replaces the selected text
check(field.text() == "Renamed", "typed name: %r" % field.text())
press_key(field, "Return")  # the field ignores Return: the dialog gets it
wait_idle()
check(d.getLabel() == "Renamed", "N did not rename D: label %r" % d.getLabel())
undo()
check(d.getLabel() == "D", "undo did not restore the name: %r" % d.getLabel())
redo()
check(d.getLabel() == "Renamed", "redo did not rename D again: %r" % d.getLabel())

# D disables the selected nodes; undo enables them again (Dots have no "disable" parameter)
g1 = app.createNode(GENERATOR)
g1.setPosition(600, 0)
g2 = app.createNode(GENERATOR)
g2.setPosition(800, 0)
wait_idle()
app.setSelection([g1, g2])
NatronGuiTest.sendKey("NodeGraph", "D")
wait_idle()
check(g1.getParam("disableNode").get() and g2.getParam("disableNode").get(), "D did not disable the generators")
undo()
check(not g1.getParam("disableNode").get() and not g2.getParam("disableNode").get(), "undo did not enable them")
redo()
check(g1.getParam("disableNode").get(), "redo did not disable them")
undo()

# Backspace deletes the selected node; undo restores it with its connections
app.selectNode(b, True)
NatronGuiTest.sendKey("NodeGraph", "Backspace")
wait_idle()
check(app.getNode("B") is None, "Backspace did not delete B")
undo()
b = app.getNode("B")
check(b is not None, "undo did not restore B")
check(input_name(b, 0) == "A" and input_name(c, 0) == "B", "undo did not restore the connections: B<-%r, C<-%r"
      % (input_name(b, 0), input_name(c, 0)))
redo()
check(app.getNode("B") is None, "redo did not delete B again")
undo()
b = app.getNode("B")

# L rearranges the selected nodes: positions change, undo restores them
a.setPosition(0, 0)
b.setPosition(400, 37)
c.setPosition(-300, 81)
wait_idle()
before = [n.getPosition() for n in (a, b, c)]
app.setSelection([a, b, c])
NatronGuiTest.sendKey("NodeGraph", "L")
wait_idle()
after = [n.getPosition() for n in (a, b, c)]
check(after != before, "L did not move the nodes: %r" % after)
# A -> B -> C are arranged from top to bottom
check(after[0][1] < after[1][1] < after[2][1], "L did not arrange A, B, C from top to bottom: %r" % after)
undo()
check([n.getPosition() for n in (a, b, c)] == before,
      "undo did not restore the positions: %r" % [n.getPosition() for n in (a, b, c)])
