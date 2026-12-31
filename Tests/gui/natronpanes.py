# Helpers shared by the GUI tests of the panes and windows (#2316): the panes (Natron::TabWidget), their
# header buttons and menu, their tabs, and the floating windows. A test does "from natronpanes import *".
import sys

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

app = natron.getGuiInstance(0)  # the test script's app

# the script names of the tabs (GuiApp.moveTab()) and their labels
CURVE_EDITOR, CURVE_EDITOR_LABEL = "curveEditor", "Curve Editor"
DOPE_SHEET, DOPE_SHEET_LABEL = "dopeSheetEditor", "Dope Sheet"
NODE_GRAPH, NODE_GRAPH_LABEL = "nodeGraph", "Node Graph"
PROPERTIES, PROPERTIES_LABEL = "properties", "Properties"

BUTTON_NAME = "panesTestButton"  # given by these helpers to the widget they click
TAB_BAR_NAME = "panesTestTabBar"  # given to the tab bar of a dragged tab


# Wrappers kept alive: with PySide2, a wrapper returned by a Qt function (e.g. QMainWindow.menuBar(),
# QWidget.parentWidget()) may be "already deleted" when the same function is called again after the first
# wrapper was dropped (see test_gl_panel_tab_drag.py).
_alive = []


def keep(obj):
    _alive.append(obj)
    return obj


def win(w):
    """w.window(), kept alive."""
    return keep(w.window())


def parent(w):
    """w.parentWidget(), kept alive."""
    return keep(w.parentWidget())


def class_name(w):
    return w.metaObject().className()


def main_window():
    wins = [w for w in top_level_widgets() if class_name(w) == "Natron::Gui"]
    check(len(wins) == 1, "found %d main windows" % len(wins))
    return keep(wins[0])


def floating_windows():
    """The floating windows shown (Natron::FloatingWidget), the ones of panes and of properties panels."""
    return [w for w in top_level_widgets()
            if class_name(w) == "Natron::FloatingWidget" and w.isVisible()]


def process_deferred_deletes():
    """Deletes the widgets that Natron deleted with deleteLater() (QObject::deleteLater()).

    A test runs from one event of the event loop, which never returns until the end of the test, and
    QCoreApplication::processEvents() (NatronGuiTest.waitIdle()) does not delete what deleteLater() was
    called on at that level: a pane closed from the test script would stay alive.
    """
    t = QtCore.QEvent.DeferredDelete
    QtCore.QCoreApplication.sendPostedEvents(None, t.value if hasattr(t, "value") else int(t))  # an int (PySide6: an enum)
    wait_idle()


def open_pane_names():
    """The script names of the open (registered) panes, sorted."""
    return sorted(n for n in (w.objectName() for w in pane_widgets()) if n and app.getTabWidget(n) is not None)


def pane_widget(name):
    """The pane (a Natron::TabWidget widget) named name."""
    panes = [w for w in pane_widgets() if w.objectName() == name]
    check(len(panes) == 1, "found %d panes named %r" % (len(panes), name))
    return panes[0]


def tab_labels(name):
    p = app.getTabWidget(name)
    check(p is not None, "no open pane named %r" % name)
    return [p.getTabLabel(j) for j in range(p.count())]


def pane_of(label):
    """The script name of the open pane that has the tab label, and the index of the tab in it."""
    found = []
    for name in open_pane_names():
        labels = tab_labels(name)
        if label in labels:
            found.append((name, labels.index(label)))
    check(len(found) == 1, "the %s tab is in %d panes: %r" % (label, len(found), found))
    return found[0]


def check_layout_consistent(what):
    """Every pane alive is open and shown, has its own name, and the floating windows shown have panes.

    A closed pane is deleted (process_deferred_deletes() first): a pane left alive is hidden, or unnamed.
    """
    widgets = pane_widgets()
    names = [w.objectName() for w in widgets]
    check(all(names), "after %s, %d live panes have no name (closed panes not deleted)" % (what, names.count("")))
    check(len(set(names)) == len(names), "after %s, several live panes have the same name: %r" % (what, sorted(names)))
    for w in widgets:
        name = w.objectName()
        check(app.getTabWidget(name) is not None, "after %s, the live pane %s is not open" % (what, name))
        check(w.isVisible(), "after %s, the open pane %s is hidden (its window: %s)"
              % (what, name, class_name(win(w))))
    for fw in floating_windows():
        has_content = any(win(p) is fw for p in widgets) or \
            any(class_name(c) == "Natron::DockablePanel" for c in keep(fw.findChildren(QtWidgets.QWidget)))
        check(has_content, "after %s, a floating window is shown without a pane or panel" % what)


def header_buttons(name):
    """The buttons of the header of the pane name, left to right: the menu, float and close buttons."""
    pane = pane_widget(name)
    headers = [c for c in keep(pane.children()) if isinstance(c, QtWidgets.QWidget) and class_name(c) == "Natron::TabWidgetHeader"]
    check(len(headers) == 1, "the pane %s has %d headers" % (name, len(headers)))
    buttons = [c for c in keep(headers[0].children()) if isinstance(c, QtWidgets.QAbstractButton)]
    buttons.sort(key=lambda b: b.x())
    check(len(buttons) == 3, "the header of the pane %s has %d buttons, not 3" % (name, len(buttons)))
    return buttons


def name_for_events(w, name=BUTTON_NAME):
    """Gives w the object name name (the previous widget of that name loses it), for NatronGuiTest.penEvent()."""
    for other in all_widgets():
        try:
            if other.objectName() == name and other is not w:
                other.setObjectName("")
        except RuntimeError:  # a wrapper of a deleted widget (PySide2)
            pass
    w.setObjectName(name)
    return name


def click(w):
    """Clicks the widget w with the left button, as the user does."""
    name = name_for_events(w)
    c = w.rect().center()
    NatronGuiTest.penEvent(name, "move", c.x(), c.y(), "none")
    NatronGuiTest.penEvent(name, "press", c.x(), c.y())
    NatronGuiTest.penEvent(name, "release", c.x(), c.y())  # w may be deleted now (a close button)
    wait_idle()


def pane_menu(name, item):
    """Chooses item (e.g. "Split vertical") in the menu of the left corner button of the pane name."""
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([item])
    click(header_buttons(name)[0])
    log = NatronGuiTest.getDialogLog()
    check([d["answer"] for d in log if d["type"] == "menu"] == [item],
          "the menu of the pane %s did not answer %r: %r" % (name, item, log))


def new_pane_after(names_before, what):
    """The name of the one pane opened since open_pane_names() was names_before."""
    new = sorted(set(open_pane_names()) - set(names_before))
    check(len(new) == 1, "%s opened %d panes: %r" % (what, len(new), new))
    return new[0]


def split(name, vertical=True):
    """Splits the pane name with its menu; returns the name of the new pane."""
    before = open_pane_names()
    pane_menu(name, "Split vertical" if vertical else "Split horizontal")
    return new_pane_after(before, "splitting %s" % name)


def tab_bar(label):
    """The visible tab bar that has the tab label, and the index of that tab; names it TAB_BAR_NAME."""
    found = []
    for w in all_widgets():
        if w.inherits("QTabBar") and w.isVisible():
            labels = [w.tabText(i) for i in range(w.count())]
            if label in labels:
                found.append((w, labels.index(label)))
    check(len(found) == 1, "found %d visible tab bars with the %s tab" % (len(found), label))
    bar, index = found[0]
    name_for_events(bar, TAB_BAR_NAME)
    return bar, index


def drag_tab_to(label, global_pos, steps=20):
    """Drags the tab label to the global position global_pos (a QPoint), as the user does.

    The tab bar grabs the mouse during a tab drag: all the events go to it.
    """
    bar, index = tab_bar(label)
    under = QtWidgets.QApplication.widgetAt(global_pos)
    print("dragging the %s tab to %r, over %s" % (label, (global_pos.x(), global_pos.y()),
                                                 class_name(under.window()) if under is not None else "no widget"))
    start = bar.tabRect(index).center()
    end = bar.mapFromGlobal(global_pos)
    NatronGuiTest.penEvent(TAB_BAR_NAME, "move", start.x(), start.y(), "none")
    NatronGuiTest.penEvent(TAB_BAR_NAME, "press", start.x(), start.y())
    # still on the tab, but further than QApplication::startDragDistance(): the tab drag starts
    x0 = start.x() + QtWidgets.QApplication.startDragDistance() + 2
    NatronGuiTest.penEvent(TAB_BAR_NAME, "move", x0, start.y())
    for i in range(1, steps + 1):
        NatronGuiTest.penEvent(TAB_BAR_NAME, "move", x0 + (end.x() - x0) * i / steps,
                               start.y() + (end.y() - start.y()) * i / steps)
    NatronGuiTest.penEvent(TAB_BAR_NAME, "release", end.x(), end.y())
    wait_idle()


def free_point(main, keep_width=False):
    """A point of the primary screen right of the main window, over no widget of Natron (a drop there floats the tab).

    Gives the main window the left half of the screen first, unless keep_width (in the middle of a drag).
    """
    screen = QtGui.QGuiApplication.primaryScreen().geometry()
    if not keep_width and main.frameGeometry().right() > screen.x() + screen.width() // 2 + 20:
        main.setGeometry(screen.x(), screen.y(), screen.width() // 2, screen.height())
        wait_idle()
    frame = main.frameGeometry()
    for x in range(frame.right() + 20, screen.right() - 20, 40):
        for y in range(screen.top() + 20, screen.bottom() - 100, 80):
            p = QtCore.QPoint(x, y)
            if QtWidgets.QApplication.widgetAt(p) is None:
                return p
    check(False, "no free point right of the main window, where a tab could float")


def place_floating(window):
    """Moves the floating window window to the right half of the primary screen, beside the main window."""
    screen = QtGui.QGuiApplication.primaryScreen().availableGeometry()
    window.setGeometry(screen.x() + screen.width() // 2 + 40, screen.y() + 60, screen.width() // 2 - 80, screen.height() // 2)
    wait_idle()


def can_drop_on(global_pos):
    """Whether QApplication::widgetAt() finds a widget of Natron at global_pos, as a tab drop needs.

    On macOS, the floating windows (NSPanel) of an application that is not active are hidden, and found by
    no widgetAt(): a test drops a tab on a floating window only where it can.
    """
    return QtWidgets.QApplication.widgetAt(global_pos) is not None


def cannot_drop(what):
    """A drop that the test can't do here, what: on macOS, where QApplication::widgetAt() may find no widget under
    the mouse (see can_drop_on()), the test goes on without it; elsewhere it fails."""
    check(sys.platform == "darwin", "%s: no point of the pane is found under the mouse" % what)
    print("%s: no point of the pane is found under the mouse here" % what)


def pane_center(name):
    pane = pane_widget(name)
    return pane.mapToGlobal(pane.rect().center())


def menu_bar_action(menu, item):
    """The action item (its text, e.g. "Export Layout...") of the menu bar's menu menu (e.g. "Layout")."""
    for top in keep(main_window().menuBar()).actions():
        if top.text().replace("&", "") == menu and top.menu() is not None:
            for a in top.menu().actions():
                if a.text().replace("&", "") == item:
                    return a
    check(False, "no item %r in the %r menu of the menu bar" % (item, menu))


def choose_in_menu_bar(menu, item):
    """Chooses item in the menu bar's menu menu, as the user does (the action is triggered)."""
    action = menu_bar_action(menu, item)
    check(action.isEnabled(), "%s > %s is disabled" % (menu, item))
    action.trigger()
    wait_idle()


def type_file_name(path):
    """A dialog answer (NatronGuiTest.setDialogAnswers()) that types path in a file dialog and presses Return."""
    def handler(title, text, cls):
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "no modal file dialog (%s)" % cls)
        line_edit = dialog.findChild(QtWidgets.QLineEdit, "fileNameLineEdit")
        check(line_edit is not None, "no file name field in the %s" % cls)
        line_edit.setText(path)
        press = QtGui.QKeyEvent(QtCore.QEvent.KeyPress, QtCore.Qt.Key_Return, QtCore.Qt.NoModifier)
        QtWidgets.QApplication.sendEvent(line_edit, press)  # the field ignores Return: the dialog gets it
        if dialog.isVisible():
            dialog.reject()
        return None
    return handler


def layout_description():
    """The layout of the panes: the tree of splitters of the main window, and the sorted trees of the floating windows.

    A splitter is ("H" or "V", [its children]), a pane the list of its tab labels. A floating window of a
    properties panel is "panel".
    """
    def is_splitter(w):
        return w is not None and w.inherits("QSplitter")

    def tree(w):
        if class_name(w) == "Natron::TabWidget":
            return tab_labels(w.objectName())
        kids = [w.widget(i) for i in range(w.count())]
        return ("H" if w.orientation() == QtCore.Qt.Horizontal else "V",
                [tree(k) for k in kids if class_name(k) == "Natron::TabWidget" or is_splitter(k)])

    # top-down: QWidget.parentWidget() may return an invalid wrapper with PySide2 (see test_gl_panel_tab_drag.py)
    main_splitters = [w for w in all_widgets() if w.objectName() == "ToolbarSplitter"]
    check(len(main_splitters) == 1, "found %d splitters of the main window's toolbar" % len(main_splitters))
    top = main_splitters[0]
    roots = [top.widget(i) for i in range(top.count())]
    roots = [r for r in roots if class_name(r) == "Natron::TabWidget" or is_splitter(r)]
    check(len(roots) == 1, "the main window has %d roots of panes" % len(roots))
    floating = []
    for fw in floating_windows():
        areas = keep(fw.findChildren(QtWidgets.QScrollArea))
        content = areas[0].widget() if areas else None
        if content is not None and (class_name(content) == "Natron::TabWidget" or is_splitter(content)):
            floating.append(repr(tree(content)))
        else:
            floating.append("panel")
    return (tree(roots[0]), sorted(floating))
