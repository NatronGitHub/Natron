# Node Graph, rename dialog (#3140, https://github.com/NatronGitHub/Natron/issues/3140): N opens the field over the
# selected node. The dialog was a frameless dialog placed with move(), which some window managers ignore (niri, with
# xwayland-satellite, centred it on the main window). It is now a popup, which the window manager does not place: a
# click outside of it (in another window too) closes it and keeps the typed name, as a click elsewhere did, Escape
# cancels, and its handler runs once. Near an edge of the screen the popup stays on it.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

graph = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph" and w.isVisible())[0]
_finished = []


def graph_to_global(x, y):
    """The global position of the node graph coordinates (x, y) (those of the root group, as node positions)."""
    wx, wy = NatronGuiTest.getWidgetPosition("NodeGraph", x, y)[:2]
    return graph.viewport().mapToGlobal(QtCore.QPoint(int(wx), int(wy)))


def global_to_graph(p):
    """The node graph coordinates of the global position p."""
    x0, y0 = NatronGuiTest.getWidgetPosition("NodeGraph", 0, 0)[:2]
    x1, y1 = NatronGuiTest.getWidgetPosition("NodeGraph", 100, 100)[:2]
    local = graph.viewport().mapFromGlobal(p)
    return (local.x() - x0) * 100. / (x1 - x0), (local.y() - y0) * 100. / (y1 - y0)


def rename(node):
    """N with node selected: the rename dialog, its field, and the global position of the node."""
    app.selectNode(node, True)
    dialog = open_rename_dialog()
    _finished[:] = []
    dialog.finished.connect(lambda result: _finished.append(result))
    field = dialog.findChild(QtWidgets.QLineEdit)
    check(field is not None and field.text() == node.getLabel(), "the rename field: %r" % (field and field.text()))
    return dialog, field, graph_to_global(*node.getPosition())


def check_closed_once(what):
    check(wait_until(lambda: not rename_dialogs(), 5.0), "%s left the rename dialog open" % what)
    check(len(_finished) == 1, "%s closed the rename dialog %d times: %r" % (what, len(_finished), _finished))


d = dot("D", 200, 100)
wait_idle()

# a popup, not a dialog that the window manager places: the field opens over the node, centred on it
dialog, field, at = rename(d)
check(dialog.windowType() == QtCore.Qt.Popup, "the rename dialog is a window of type %r, not a popup"
      % dialog.windowType())
top_left = dialog.mapToGlobal(QtCore.QPoint(0, 0))
offset = top_left.x() + dialog.width() // 2 - at.x()
check(abs(offset) <= 2, "the rename field, %d wide, is centred %d from the node" % (dialog.width(), offset))
offset = top_left.y() - at.y()
check(0 <= offset <= dialog.height(), "the rename field opened %d below the top of the node" % offset)

# a click outside renames the node, with one undo step, and the handler runs once
type_text(field, "Outside")
index = undo_index("NodeGraph")
click_outside(dialog)
check_closed_once("a click outside")
check(d.getLabel() == "Outside", "a click outside the rename dialog did not rename D: %r" % d.getLabel())
check(undo_index("NodeGraph") == index + 1, "a click outside the rename dialog: the undo index went from %d to %d"
      % (index, undo_index("NodeGraph")))
undo()
check(d.getLabel() == "D", "undo of the rename by a click outside: %r" % d.getLabel())
redo()

# Escape cancels: no rename, no undo step, the handler runs once
dialog, field, at = rename(d)
type_text(field, "Cancelled")
index = undo_index("NodeGraph")
press_key(field, "Escape")
check_closed_once("Escape")
check(d.getLabel() == "Outside", "Escape in the rename dialog renamed D: %r" % d.getLabel())
check(undo_index("NodeGraph") == index, "Escape in the rename dialog: the undo index went from %d to %d"
      % (index, undo_index("NodeGraph")))

# Return renames, the handler runs once
dialog, field, at = rename(d)
type_text(field, "Returned")
press_key(field, "Return")
check_closed_once("Return")
check(d.getLabel() == "Returned", "Return in the rename dialog did not rename D: %r" % d.getLabel())

# a node near the bottom right corner of the screen: the popup is not placed by the window manager, which would have
# kept a dialog on it, and moves inside the screen itself
screen = QtGui.QGuiApplication.screenAt(graph.viewport().mapToGlobal(graph.viewport().rect().center()))
available = screen.availableGeometry()
d.setPosition(*global_to_graph(available.bottomRight() - QtCore.QPoint(5, 5)))
wait_idle()
dialog, field, at = rename(d)
rect = QtCore.QRect(dialog.mapToGlobal(QtCore.QPoint(0, 0)), dialog.size())
check(available.contains(rect), "the rename dialog %r of a node at %r is not in the screen %r" % (rect, at, available))
press_key(field, "Escape")
check_closed_once("Escape near the corner")
