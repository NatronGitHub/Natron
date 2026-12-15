# Node Graph, Tab dialog (#2979, https://github.com/NatronGitHub/Natron/issues/2979): the dialog opens at the cursor,
# with its list of nodes just below the text field. The list used to be a window of its own, placed from a position of
# the dialog that was not known yet: it opened in the top left corner of the screen. The dialog is now a popup that
# contains the list: a click in the list creates the node, and a click outside closes the dialog.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def open_and_type(keys):
    """Open the dialog at (300, 300) in the node graph and type keys; return the dialog, its field and its list."""
    click("NodeGraph", 300, 300)
    dialog = open_tab_dialog()
    NatronGuiTest.sendKey("NodeCreationDialogLineEdit", keys)
    wait_idle()
    edits = [w for w in dialog.findChildren(QtWidgets.QLineEdit) if w.isVisible()]
    views = [w for w in dialog.findChildren(QtWidgets.QListView) if w.isVisible()]
    check(len(edits) == 1 and len(views) == 1, "the dialog has %d fields and %d lists" % (len(edits), len(views)))
    return dialog, edits[0], views[0]


def dialog_shown():
    return any(w.objectName() == "nodeCreationDialog" and w.isVisible() for w in top_level_widgets())


def new_plugins(before):
    return [n.getPluginID() for n in app.getChildren() if n.getScriptName() not in before]


before = set(n.getScriptName() for n in app.getChildren())
dialog, edit, view = open_and_type("D, O, T")

# at the cursor: its top left corner is less than the size of the field away
x, y = NatronGuiTest.getWidgetPosition("NodeGraph", 300, 300)[:2]
graph = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph" and w.isVisible())[0]
cursor = graph.viewport().mapToGlobal(QtCore.QPoint(int(x), int(y)))
offset = dialog.mapToGlobal(QtCore.QPoint(0, 0)) - cursor
check(abs(offset.x()) <= edit.width() and abs(offset.y()) <= 2 * edit.height(),
      "the dialog opened at (%d, %d) from the cursor" % (offset.x(), offset.y()))

# the list: in the popup, just below the field
check(view.window().objectName() == "nodeCreationDialog", "the list is in another window, %r" % view.window())
offset = view.mapToGlobal(QtCore.QPoint(0, 0)) - edit.mapToGlobal(QtCore.QPoint(0, edit.height()))
check(abs(offset.x()) <= 2 and abs(offset.y()) <= 2,
      "the list is at (%d, %d) from the bottom left corner of the field" % (offset.x(), offset.y()))

# a click on the first entry of the list creates its node
center = view.visualRect(view.model().index(0, 0)).center()
mouse_click(view.viewport(), center.x(), center.y())
wait_idle()
check(not dialog_shown(), "the click in the list did not close the dialog")
check(new_plugins(before) == [DOT], "the click on Dot in the list created %r" % new_plugins(before))

# a click outside (Qt sends it to the popup, with a position out of it) closes the dialog without creating a node
before = set(n.getScriptName() for n in app.getChildren())
dialog, edit, view = open_and_type("D, O, T")
mouse_click(dialog, -20, -20)
wait_idle()
check(not dialog_shown(), "the click outside did not close the dialog")
check(new_plugins(before) == [], "the click outside created %r" % new_plugins(before))
