# Node Graph, Tab dialog (#2979, https://github.com/NatronGitHub/Natron/issues/2979): the dialog opens at the cursor,
# with its list of nodes just below the text field. The list used to be a window of its own, placed from a position of
# the dialog that was not known yet: it opened in the top left corner of the screen. The dialog is now a popup, centred
# on the cursor, that contains the list: a click in the list creates the node where Tab was pressed, a click outside
# closes the dialog, the list is hidden when nothing matches, and near an edge of the screen the popup stays on it.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

# Where Tab is pressed: near the top of the node graph, so that the popup and its list fit below the cursor, also on a
# small screen (the macOS CI runner's is 1024x768), where Qt would move it up to keep it on the screen (the end of
# this test checks that, near the bottom right corner of the screen)
give_graph_room()
left, top, width, height = NatronGuiTest.getVisibleRect()
TAB_X, TAB_Y = 10 * round((left + 0.4 * width) / 10), 10 * round((top + 30) / 10)  # whole pixels at the default zoom


def open_and_type(keys):
    """Open the dialog at (TAB_X, TAB_Y) in the node graph and type keys; return the dialog, its field and its
    list."""
    click("NodeGraph", TAB_X, TAB_Y)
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
x, y = NatronGuiTest.getWidgetPosition("NodeGraph", TAB_X, TAB_Y)[:2]
graph = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph" and w.isVisible())[0]
cursor = graph.mapToGlobal(QtCore.QPoint(int(x), int(y)))  # getWidgetPosition() gives the view's coordinates
offset = dialog.mapToGlobal(QtCore.QPoint(0, 0)) - cursor
check(abs(offset.x()) <= edit.width() and abs(offset.y()) <= 2 * edit.height(),
      "the dialog opened at (%d, %d) from the cursor" % (offset.x(), offset.y()))
# centred on it: the field, with the width of the list
offset = dialog.mapToGlobal(QtCore.QPoint(dialog.width() // 2, 0)).x() - cursor.x()
check(abs(offset) <= 2 and dialog.width() >= view.width(),
      "the dialog, %d wide with a list %d wide, is centred %d from the cursor" % (dialog.width(), view.width(), offset))
offset = edit.mapToGlobal(QtCore.QPoint(0, edit.height() // 2)).y() - cursor.y()
check(abs(offset) <= 2, "the field is centred %d below the cursor" % offset)

# the list: in the popup, just below the field
check(view.window().objectName() == "nodeCreationDialog", "the list is in another window, %r" % view.window())
offset = view.mapToGlobal(QtCore.QPoint(0, 0)) - edit.mapToGlobal(QtCore.QPoint(0, edit.height()))
check(abs(offset.x()) <= 2 and abs(offset.y()) <= 2,
      "the list is at (%d, %d) from the bottom left corner of the field" % (offset.x(), offset.y()))

# a click on the first entry of the list creates its node, where Tab was pressed (#2979's note): not where the click
# is, a row or more below (the pointer moves there first, as the real one does)
center = view.visualRect(view.model().index(0, 0)).center()
in_list = view.viewport().mapTo(view, center)
NatronGuiTest.penEvent("NodeCreationDialogList", "move", in_list.x(), in_list.y(), button="none")
mouse_click(view.viewport(), center.x(), center.y())
wait_idle()
check(not dialog_shown(), "the click in the list did not close the dialog")
check(new_plugins(before) == [DOT], "the click on Dot in the list created %r" % new_plugins(before))
dots = [n for n in app.getChildren() if n.getScriptName() not in before]
if dots:
    # to the pixel: it used to be one pixel down and to the right, by the frame of the node graph (the pointer was
    # mapped from the screen to the coordinates of the view, not those of its viewport, where the scene is mapped)
    nx, ny = dots[0].getPosition()
    px, py = NatronGuiTest.getWidgetPosition("NodeGraph", nx, ny)[:2]
    check(abs(px - x) < 0.5 and abs(py - y) < 0.5,
          "Tab at (%g, %g) and a click in the list created the Dot at (%g, %g), (%g, %g) pixels from the pointer"
          % (TAB_X, TAB_Y, nx, ny, px - x, py - y))

# a click outside (Qt sends it to the popup, with a position out of it) closes the dialog without creating a node
before = set(n.getScriptName() for n in app.getChildren())
dialog, edit, view = open_and_type("D, O, T")
mouse_click(dialog, -20, -20)
wait_idle()
check(not dialog_shown(), "the click outside did not close the dialog")
check(new_plugins(before) == [], "the click outside created %r" % new_plugins(before))

# a click of the real pointer, outside: one in another application, which Qt gives an open popup whose window is not
# active (macOS), as here. With the synthetic focus, the events of the real pointer are dropped (NATRON_TEST_NO_FOCUS),
# so that someone using the desktop doesn't close the popups of the tests: the dialog stays open. The click is
# delivered through QGuiApplication as the window system's are (penEvent(realPointer=True)): this checks the filter of
# those events, not the path by which macOS gives the popup the clicks of the other applications
if synthetic_focus():
    dialog, edit, view = open_and_type("D, O, T")
    for event in ("press", "release"):
        NatronGuiTest.penEvent("nodeCreationDialog", event, -20, -20, realPointer=True)
        wait_idle()
        check(dialog_shown(), "a %s of the real pointer outside closed the dialog" % event)
    NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Escape")
    wait_idle()
    check(not dialog_shown(), "Escape did not close the dialog")

# nothing matches: the list is hidden, not left empty below the field, and the popup shrinks to the field
dialog, edit, view = open_and_type("D, O, T")
height, width = dialog.height(), dialog.width()
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Q, Q, Q, Q, Q, Q")
wait_idle()
check(not view.isVisible(), "the list is shown with %d entries for %r" % (view.model().rowCount(), edit.text()))
check(dialog.height() <= edit.height() + 2 and dialog.width() == width,
      "the popup is %dx%d with the list hidden, its field %d high, %d wide at first"
      % (dialog.width(), dialog.height(), edit.height(), width))
# something matches again: the list is back, at its height
edit.setText("dot")
wait_idle()
check(view.isVisible() and abs(dialog.height() - height) <= 2 and dialog.width() == width,
      "the popup is %dx%d with the list shown again, %dx%d at first" % (dialog.width(), dialog.height(), width, height))
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Escape")
wait_idle()
check(not dialog_shown(), "Escape did not close the dialog")

# near the bottom right corner of the screen, the dialog and its list stay on the screen: the popup is not placed by
# the window manager, which would have kept a dialog on it
screen = QtGui.QGuiApplication.screenAt(graph.viewport().mapToGlobal(graph.viewport().rect().center()))
available = screen.availableGeometry()
corner = available.bottomRight() - QtCore.QPoint(5, 5)
# the node graph coordinates of the corner (NodeGraph pen events take the coordinates of the root group)
x0, y0 = NatronGuiTest.getWidgetPosition("NodeGraph", 0, 0)[:2]
local = graph.viewport().mapFromGlobal(corner)
click("NodeGraph", (local.x() - x0) / pixels_per_unit("NodeGraph", 0, 0, 0),
      (local.y() - y0) / pixels_per_unit("NodeGraph", 0, 0, 1))
dialog = open_tab_dialog()
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "D, O, T")
wait_idle()
views = [w for w in dialog.findChildren(QtWidgets.QListView) if w.isVisible()]
check(len(views) == 1, "the dialog has %d lists" % len(views))
rect = QtCore.QRect(dialog.mapToGlobal(QtCore.QPoint(0, 0)), dialog.size())
view_rect = QtCore.QRect(views[0].mapToGlobal(QtCore.QPoint(0, 0)), views[0].size())
check(available.contains(rect) and available.contains(view_rect),
      "the dialog %r and its list %r opened at %r are not in the screen %r" % (rect, view_rect, corner, available))
# the popup fits its list as it hides and shows again, and stays on the screen
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Q, Q, Q, Q, Q, Q")
wait_idle()
rect = QtCore.QRect(dialog.mapToGlobal(QtCore.QPoint(0, 0)), dialog.size())
check(not views[0].isVisible() and available.contains(rect),
      "with the list hidden, the dialog %r is not in the screen %r" % (rect, available))
[w for w in dialog.findChildren(QtWidgets.QLineEdit) if w.isVisible()][0].setText("dot")
wait_idle()
rect = QtCore.QRect(dialog.mapToGlobal(QtCore.QPoint(0, 0)), dialog.size())
view_rect = QtCore.QRect(views[0].mapToGlobal(QtCore.QPoint(0, 0)), views[0].size())
check(views[0].isVisible() and available.contains(rect) and available.contains(view_rect),
      "with the list back, the dialog %r and its list %r are not in the screen %r" % (rect, view_rect, available))
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Escape")
wait_idle()
check(not dialog_shown(), "Escape did not close the dialog")
