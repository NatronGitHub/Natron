# Node graph (#3014, https://github.com/NatronGitHub/Natron/issues/3014): a short right-click opens the context menu
# and leaves it open, even when the pointer moves by a few pixels before the release, and a press-drag-release onto an
# item still triggers it, in the menu or in a plug-in submenu. The menu opens on the press, with its first item
# ("Create node") under the pointer: Qt 5's QMenu triggered that item on the release after any move with the button
# held (QTBUG-57849). Qt 6's QMenu (qtbase 4292ad0292e7) and, with Qt 5, Natron's Menu apply the same rule: the moves
# don't count until the pointer has moved past QApplication::startDragDistance() (Manhattan length) from where it was
# when the menu opened, or more than 6 moves have come. As with the real mouse, the first move into the menu comes
# with an Enter event (NatronGuiTest.penEvent() sends it), after which Qt ignores the first move it sees.
# With Qt 5, the events are sent to the widgets, and Natron's Menu reads the test's pointer (GuiTest::cursorPos()):
# each case starts with a move at the press point, and repeats its last move. With Qt 6, QMenu reads Qt's own record
# of the pointer, which only the window system's events update: the events go through QGuiApplication
# (penEvent(windowSystem=True)), which, as for the real mouse, drops a move to the position of the previous one, so
# that the move at the press point and the repeated moves don't count. The submenus differ: with Qt 6 the rule
# applies to a submenu too, from where the pointer was when it opened, while Natron's Menu leaves Qt 5's behaviour
# there (Gui/Menu.h), so a release just inside a submenu triggers its item with Qt 5 only.
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

QT6 = QtCore.qVersion().split(".")[0] != "5"

X, Y = 200, 150  # an empty area of the node graph
MENU = "testShortRightClickMenu"  # the objectName given to the menu, for NatronGuiTest.penEvent()
SUBMENU = "testShortRightClickSubmenu"


def pointer_global():
    """The global position of the right press at (X, Y) in the node graph."""
    wx, wy, _, _ = NatronGuiTest.getWidgetPosition("NodeGraph", X, Y)
    graph = [w for w in all_widgets() if w.objectName() == "nodeGraph"][0]
    return graph.mapToGlobal(QtCore.QPoint(int(round(wx)), int(round(wy))))


def pen(menu, name, event_type, global_pos):
    """A synthetic mouse event (with the right button held for a move) at global_pos in menu."""
    local = menu.mapFromGlobal(global_pos)
    NatronGuiTest.penEvent(name, event_type, local.x(), local.y(), button="right", windowSystem=QT6)


def first_item(menu):
    actions = [a for a in menu.actions() if a.isVisible() and not a.isSeparator()]
    check(actions, "the menu has no items")
    return actions[0], menu.actionGeometry(actions[0])


def put_first_item_at(menu, global_pos):
    """Move menu so that the top-left corner of its first item is at global_pos.

    Qt opens a menu with its corner at the pointer, so that the first item is under it, but moves it to keep it on the
    screen (e.g. the long right-click menu with the plug-ins, near the bottom of the screen).
    """
    _, first = first_item(menu)
    menu.move(menu.pos() + global_pos - menu.mapToGlobal(first.topLeft()))
    return first


def wait_for(predicate, timeout=3.0):
    """Process the events (inside the menu's event loop) until predicate() is true."""
    deadline = time.monotonic() + timeout
    while not predicate() and time.monotonic() < deadline:
        QtCore.QCoreApplication.processEvents(QtCore.QEventLoop.AllEvents, 50)
    return predicate()


def right_click(handler):
    """A right press in the node graph; handler(menu, result) moves the pointer and releases the button.

    Returns result, with "open": whether the menu stayed open after the release, and "dialog" if the node creation
    dialog opened.
    """
    result = {}

    def in_menu(title, text, class_name):
        menu = QtWidgets.QApplication.activePopupWidget()
        check(menu is not None and isinstance(menu, QtWidgets.QMenu), "no menu: %r" % menu)
        menu.setObjectName(MENU)
        handler(menu, result)
        result["open"] = menu.isVisible()
        for _ in range(3):  # a submenu that is open, then the menu
            popup = QtWidgets.QApplication.activePopupWidget()
            if not isinstance(popup, QtWidgets.QMenu):
                break
            popup.close()
        if menu.isVisible():
            menu.close()
        return None

    def node_dialog(title, text, class_name):
        # the node creation dialog, if it is a popup or a modal dialog; or a submenu, which handler answers
        if result.get("submenu"):
            return None
        result["dialog"] = class_name
        dialog = QtWidgets.QApplication.activePopupWidget() or QtWidgets.QApplication.activeModalWidget()
        if dialog is not None:
            dialog.close()
        return None

    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([in_menu, node_dialog])
    NatronGuiTest.penEvent("NodeGraph", "move", X, Y, button="none", windowSystem=QT6)
    NatronGuiTest.penEvent("NodeGraph", "press", X, Y, button="right", windowSystem=QT6)  # the menu runs in the press
    NatronGuiTest.penEvent("NodeGraph", "release", X, Y, button="right", windowSystem=QT6)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    check("open" in result, "the right-click opened no menu: %r" % NatronGuiTest.getDialogLog())
    dialogs = [w for w in all_widgets() if w.objectName() == "nodeCreationDialog" and w.isVisible()]
    if dialogs:  # a window that is neither a popup nor modal
        result["dialog"] = dialogs[0].metaObject().className()
        NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Escape")
        wait_idle()
    return result


def moves(offsets):
    """A handler: a move at the press point (with the Enter), moves of the pointer to these offsets from it, then the
    release at the last one."""
    def handler(menu, result):
        origin = pointer_global()
        first = put_first_item_at(menu, origin)
        for dx, dy in [(0, 0)] + offsets:
            p = origin + QtCore.QPoint(dx, dy)
            check(first.contains(menu.mapFromGlobal(p)), "the first item %r is not under the pointer %r"
                  % (first, menu.mapFromGlobal(p)))
            pen(menu, MENU, "move", p)
        last = offsets[-1] if offsets else (0, 0)
        pen(menu, MENU, "release", origin + QtCore.QPoint(*last))
    return handler


app.clearSelection()
wait_idle()

distance = QtWidgets.QApplication.startDragDistance()  # 10 px on Linux and macOS, 4 on Windows
half = distance // 2

# a short right-click, with no move or moves within the drag distance: the menu stays open
JITTER = [(1, 0), (0, 0)] * 4
# 7 moves within the drag distance, the first one with the Enter (Qt 5: the move at the press point is the first)
SHORT_JITTER = JITTER[:7] if QT6 else JITTER[:6]
for offsets in ([], [(1, 0)], [(half, distance - half)] * 2, [(distance, 0)] * 2, SHORT_JITTER):
    result = right_click(moves(offsets))
    check(result["open"] and "dialog" not in result,
          "a right-click with the moves %r (drag distance %d) closed the menu and opened %r"
          % (offsets, distance, result.get("dialog")))

# a press-drag-release onto the first item, one pixel past the drag distance, or after more than 6 moves after the
# Enter (8 in all): it triggers "Create node"
for offsets in ([(distance + 1, 0)] * 2, [(half + 1, distance - half)] * 2, JITTER[:len(SHORT_JITTER) + 1]):
    result = right_click(moves(offsets))
    check(not result["open"] and result.get("dialog"),
          "a press-drag-release with the moves %r (drag distance %d) did not trigger \"Create node\": %r"
          % (offsets, distance, result))


# a press-drag onto a plug-in submenu (Other, whose parent widget is the main window), and a release on its first
# item, dx px to the right of where the pointer was when the submenu opened (it is moved there, as next to its item in
# the menu)
def into_submenu(dx):
    def handler(menu, result):
        other = [a for a in menu.actions() if a.menu() is not None and a.text().replace("&", "") == "Other"]
        check(other, "no Other submenu in %r" % [a.text() for a in menu.actions()])
        submenu = other[0].menu()
        geometry = menu.actionGeometry(other[0])
        on_other = menu.mapToGlobal(QtCore.QPoint(geometry.right() - 1, geometry.center().y()))
        result["submenu"] = True  # the next answer is the submenu's
        for p in (pointer_global(), on_other, on_other):
            pen(menu, MENU, "move", p)
        check(wait_for(submenu.isVisible), "the Other submenu did not open")
        submenu.setObjectName(SUBMENU)
        action, first = first_item(submenu)
        result["item"] = action.text()
        target = on_other + QtCore.QPoint(dx, 0)
        put_first_item_at(submenu, target - QtCore.QPoint(1, first.height() // 2))
        check(submenu.actionAt(submenu.mapFromGlobal(target)) == action, "the first item of the submenu is not at %r"
              % submenu.mapFromGlobal(target))
        for event_type in ("move", "move", "release"):  # the first move comes with the Enter
            pen(submenu, SUBMENU, event_type, target)
    return handler


# past the drag distance: it triggers that item
before = len(app.getChildren())
result = right_click(into_submenu(distance + 3))
check(not result["open"] and len(app.getChildren()) == before + 1,
      "a press-drag-release %d px into the Other submenu onto %r did not create it: %r, %d nodes before, %d after"
      % (distance + 3, result["item"], result, before, len(app.getChildren())))

# 3 px from where the submenu opened: Qt 5 (Natron's Menu) triggers the item; Qt 6 ignores the release, and the menus
# stay open
before = len(app.getChildren())
result = right_click(into_submenu(3))
if QT6:
    check(result["open"] and "dialog" not in result and len(app.getChildren()) == before,
          "with Qt 6, a press-drag-release 3 px into the Other submenu onto %r closed the menu or created a node: %r, "
          "%d nodes before, %d after" % (result["item"], result, before, len(app.getChildren())))
else:
    check(not result["open"] and len(app.getChildren()) == before + 1,
          "a press-drag-release 3 px into the Other submenu onto %r did not create it: %r, %d nodes before, %d after"
          % (result["item"], result, before, len(app.getChildren())))
