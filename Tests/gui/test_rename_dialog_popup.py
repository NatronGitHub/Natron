# Node Graph, rename dialog (#3140, https://github.com/NatronGitHub/Natron/issues/3140): N opens the field over the
# selected node. The dialog was a frameless dialog placed with move(), which some window managers ignore (niri, with
# xwayland-satellite, centred it on the main window). It is now a popup, which the window manager does not place: a
# click outside of it (in another window too) closes it and keeps the typed name, as a click elsewhere did, Escape
# cancels, and its handler runs once. Near an edge of the screen the popup stays on it.
# The field opens at the node to the pixel, no longer one pixel up and to the left of it.
# A node deleted while its rename popup is open (by a script, or with the project when Natron quits with the popup
# open) is not renamed: the close of the popup crashed Natron, as the rename read the label of the deleted node. The
# script ends with a popup open, so that the quit closes it.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

graph = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph" and w.isVisible())[0]
_finished = []


def global_to_graph(p):
    """The node graph coordinates of the global position p."""
    x0, y0 = NatronGuiTest.getWidgetPosition("NodeGraph", 0, 0)[:2]
    x1, y1 = NatronGuiTest.getWidgetPosition("NodeGraph", 100, 100)[:2]
    local = graph.mapFromGlobal(p)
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
# typing goes to the field: a popup gives the keyboard only to its focus widget
check(QtWidgets.QApplication.focusWidget() is field, "the rename field doesn't have the keyboard focus: %r"
      % QtWidgets.QApplication.focusWidget())
# to the pixel: centred on the top left corner of the node, its top half of its height below it. It used to open one
# pixel up and to the left, by the frame of the node graph: the node's position, in the coordinates of the view's
# viewport, was mapped to the screen as if it were in those of the view
top_left = dialog.mapToGlobal(QtCore.QPoint(0, 0))
expected = QtCore.QPoint(at.x() - dialog.width() // 2, at.y() + dialog.sizeHint().height() - dialog.height() // 2)
check(top_left == expected, "the rename field, %dx%d, opened at (%d, %d), not (%d, %d), for a node at (%d, %d)"
      % (dialog.width(), dialog.height(), top_left.x(), top_left.y(), expected.x(), expected.y(), at.x(), at.y()))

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

# the node deleted by a script while its popup is open: the close renames nothing and adds no undo step
deleted = dot("Deleted", 200, 300)
wait_idle()
dialog, field, at = rename(deleted)
type_text(field, "Renamed")
index = undo_index("NodeGraph")
deleted.destroy()
wait_idle()
press_key(field, "Return")
check_closed_once("Return after the node was deleted")
check(undo_index("NodeGraph") == index, "Return after the node was deleted: the undo index went from %d to %d"
      % (index, undo_index("NodeGraph")))
check(app.getNode("Renamed") is None, "Return after the node was deleted renamed a node")

# the last: a popup left open with a typed name, which the quit closes once the project's nodes are deleted
kept = dot("Kept", 200, 500)
wait_idle()
dialog, field, at = rename(kept)
type_text(field, "Unconfirmed")
wait_idle()
check(rename_dialogs(), "the rename dialog closed before the quit")
