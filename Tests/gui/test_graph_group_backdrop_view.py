# Node Graph (#2316, https://github.com/NatronGitHub/Natron/issues/2316): grouping (Ctrl+G) and ungrouping
# (Ctrl+Alt+G) with their undo, moving a backdrop with the nodes on it (and without them, with Ctrl), framing
# all the nodes (F), and the navigator, which centres the view where it is clicked.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

GROUP = "fr.inria.built-in.Group"
BACKDROP = "fr.inria.built-in.BackDrop"


def graph_view():
    """The QGraphicsView of the project's node graph."""
    views = [w for w in QtWidgets.QApplication.allWidgets() if w.objectName() == "nodeGraph"]
    check(len(views) == 1, "node graphs named nodeGraph: %r" % views)
    view = views[0]
    if not isinstance(view, QtWidgets.QGraphicsView):
        shiboken = __import__("shiboken6" if "PySide6" in QtCore.__name__ else "shiboken2")
        view = shiboken.wrapInstance(shiboken.getCppPointer(view)[0], QtWidgets.QGraphicsView)
    return view


def visible_rect():
    """The part of the node graph in the view, in node graph coordinates."""
    return QtCore.QRectF(*NatronGuiTest.getVisibleRect())


def contains_node(rect, node):
    x, y = node.getPosition()
    w, h = node.getSize()
    return rect.contains(QtCore.QRectF(x, y, w, h))


def dot(name, x, y):
    n = app.createNode(DOT)
    n.setScriptName(name)
    n.setPosition(x, y)
    return n


# Ctrl+G groups the selected nodes, Ctrl+Alt+G expands the selected group; undo/redo of both
a = dot("A", 0, 0)
b = dot("B", 0, 150)
b.connectInput(0, a)
wait_idle()
app.setSelection([a, b])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+G")
wait_idle()
groups = nodes_of(app, GROUP)
check(len(groups) == 1 and app.getNode("A") is None,
      "Ctrl+G did not group A and B: %r" % [n.getScriptName() for n in app.getChildren()])
group = groups[0]
check(group.getNode("A") is not None and group.getNode("B") is not None, "A and B are not in the group")
app.setSelection([group])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+Alt+G")
wait_idle()
check(len(nodes_of(app, GROUP)) == 0, "Ctrl+Alt+G did not expand the group")
a, b = app.getNode("A"), app.getNode("B")
check(a is not None and b is not None, "the nodes of the expanded group are not in the project: %r"
      % [n.getScriptName() for n in app.getChildren()])
check(same_node(b.getInput(0), a), "B is not connected to A after the expansion")
undo()
check(len(nodes_of(app, GROUP)) == 1 and app.getNode("A") is None, "undo did not restore the group")
redo()
check(len(nodes_of(app, GROUP)) == 0 and app.getNode("A") is not None, "redo did not expand the group again")
a, b = app.getNode("A"), app.getNode("B")

# a backdrop: dragging its title bar moves it with the nodes on it; with Ctrl, only the backdrop moves
bd = app.createNode(BACKDROP)
bd.setPosition(-100, -100)
bd.setSize(400, 400)
outside = dot("outside", 600, 0)
wait_idle()
bd_pos, a_pos, b_pos, out_pos = bd.getPosition(), a.getPosition(), b.getPosition(), outside.getPosition()
x0, y0 = bd_pos[0] + 200, bd_pos[1] + 5  # the title bar
app.clearSelection()
NatronGuiTest.drag("NodeGraph", x0, y0, x0 + 80, y0 + 60)
wait_idle()
check_close(bd.getPosition()[0] - bd_pos[0], 80, 1, "the backdrop moved in x")
check_close(a.getPosition()[0] - a_pos[0], 80, 1, "A on the backdrop moved with it in x")
check_close(b.getPosition()[1] - b_pos[1], 60, 1, "B on the backdrop moved with it in y")
check(outside.getPosition() == out_pos, "the node outside the backdrop moved")
undo()
check(bd.getPosition() == bd_pos and a.getPosition() == a_pos and b.getPosition() == b_pos,
      "undo did not move the backdrop and its nodes back")
app.clearSelection()
NatronGuiTest.drag("NodeGraph", x0, y0, x0 + 80, y0 + 60, modifiers="Ctrl")
wait_idle()
check_close(bd.getPosition()[0] - bd_pos[0], 80, 1, "Ctrl: the backdrop moved in x")
check(a.getPosition() == a_pos, "Ctrl: A moved with the backdrop")
undo()

# F frames all the nodes (the selected ones if any), even far away ones
far = dot("far", 5000, 4000)
app.clearSelection()
wait_idle()
NatronGuiTest.sendKey("NodeGraph", "F")
wait_idle()
rect = visible_rect()
for n in app.getChildren():
    check(contains_node(rect, n), "F: %s is not in the view %r" % (n.getScriptName(), rect))
# the mouse still works on the nodes after the view moved (a click selects the node under it)
click("NodeGraph", *node_center(outside))
check(selected_names() == ["outside"], "click on a node after F: %r" % selected_names())
app.selectNode(a, True)
NatronGuiTest.sendKey("NodeGraph", "F")
wait_idle()
rect = visible_rect()
check(contains_node(rect, a) and not contains_node(rect, far), "F with A selected does not frame A only: %r" % rect)

# when some nodes are out of the view, the navigator shows the whole graph in the bottom-right corner, and a
# click there centres the view on that point of the graph
view = graph_view()
NatronGuiTest.penEvent("NodeGraph", "move", *node_center(a), button="none")  # refreshes the navigator
wait_idle()
before = visible_rect().center()
vw, vh = view.viewport().width(), view.viewport().height()
# the bottom-right corner of the navigator is the bottom-right of the graph, where the far node is
corner = view.mapToScene(QtCore.QPoint(vw - 3, vh - 3))  # scene coordinates of the viewport corner
offset = view.mapToScene(QtCore.QPoint(0, 0)) - QtCore.QPointF(visible_rect().x(), visible_rect().y())
p = corner - offset  # in node graph coordinates
click("NodeGraph", p.x(), p.y())
after = visible_rect().center()
check(after.x() > before.x() + 1000 and after.y() > before.y() + 1000,
      "a click in the navigator did not move the view towards the far node: centre %r -> %r" % (before, after))
