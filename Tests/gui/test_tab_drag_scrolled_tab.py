"""Dragging a tab that the scroll buttons of its tab bar cut (https://github.com/NatronGitHub/Natron/pull/3283).

A pane whose tabs don't fit shows scroll arrows. Pressing a tab that the arrows cut scrolls it into view
(QTabBar::mousePressEvent()), which moves it from under the mouse. The drag that the next moves start must take
that tab: it took the tab under the mouse once the drag distance was passed, often none, and the tab didn't move
(the drop of test_tab_drag_panes.py on the floating pane, with the main window on half of a 1280-pixel screen).

The press scrolls the tab only with a style that selects a tab on the press (SH_TabBar_SelectMouseType, Fusion's on
Linux, where CI runs the GUI tests): the test then checks that the press made the tab current and moved it from under
the first move of the drag. The native macOS style selects on the release, where the press scrolls nothing: the test
still drags the tab and checks that it floats.
"""
from natronpanes import *

main = main_window()
main.raise_()
wait_idle()
home = pane_of(NODE_GRAPH_LABEL)[0]
screen = QtGui.QGuiApplication.primaryScreen().availableGeometry()


def cut_last_tab():
    """The tab bar of the home pane, the index of its last tab, and the visible part of that tab (a QRect in the bar)
    if the left scroll button cuts it, else None."""
    bar, _ = tab_bar(NODE_GRAPH_LABEL)
    last = bar.count() - 1
    buttons = [c for c in keep(bar.children()) if isinstance(c, QtWidgets.QToolButton) and c.isVisible()]
    if not bar.usesScrollButtons() or not buttons:
        return bar, last, None
    arrows = min(b.geometry().left() for b in buttons)
    tab = bar.tabRect(last)
    if tab.left() + 10 < arrows < tab.right():
        return bar, last, QtCore.QRect(tab.left(), tab.top(), arrows - tab.left(), tab.height())
    return bar, last, None


# the widest main window whose home pane cuts its last tab: the Properties bin keeps its width, so on a small screen
# (1024 pixels) the pane of a window on half of it is too narrow for that tab, which the tab bar then hides
visible = None
for width in range(screen.width(), 200, -20):
    main.setGeometry(screen.x(), screen.y(), width, screen.height())
    wait_idle()
    bar, last, visible = cut_last_tab()
    if visible is not None:
        break
check(visible is not None, "no width of the main window makes the scroll buttons of %s cut its last tab" % home)
label = bar.tabText(last)
check(pane_of(label)[0] == home, "the %s tab is not in %s" % (label, home))

# press on the visible part of the tab, next to the scroll buttons: the tab bar scrolls the tab into view, which moves
# its right end to the buttons, and the first move of the drag to the right, past the drag distance, is over no tab
press = QtCore.QPoint(visible.right() - 2, visible.center().y())
x0 = press.x() + QtWidgets.QApplication.startDragDistance() + 2  # the first move past the drag distance
# (asked of the application's style, which answers for the bar: the wrapper of bar.style() is "already deleted")
style = keep(QtWidgets.QApplication.style())
select = style.styleHint(QtWidgets.QStyle.SH_TabBar_SelectMouseType, None, bar)
selects_on_press = int(select) == int(QtCore.QEvent.MouseButtonPress)
print("the tab bar selects a tab on the %s" % ("press" if selects_on_press else "release"))
if selects_on_press:
    check(bar.currentIndex() != last, "the %s tab is current before the press" % label)
NatronGuiTest.penEvent(TAB_BAR_NAME, "move", press.x(), press.y(), "none")
NatronGuiTest.penEvent(TAB_BAR_NAME, "press", press.x(), press.y())
wait_idle()
if selects_on_press:
    check(bar.currentIndex() == last, "the press didn't make the %s tab current" % label)
    check(bar.tabAt(QtCore.QPoint(x0, press.y())) != last,
          "the press didn't scroll the %s tab from under the first move of the drag" % label)
# then drag it out of the main window, where it floats (the main window keeps its width, which the press measured)
target = free_point(main, keep_width=True)
end = bar.mapFromGlobal(target)
for i in range(21):
    NatronGuiTest.penEvent(TAB_BAR_NAME, "move", x0 + (end.x() - x0) * i / 20,
                           press.y() + (end.y() - press.y()) * i / 20)
NatronGuiTest.penEvent(TAB_BAR_NAME, "release", end.x(), end.y())
wait_idle()
pane = pane_of(label)[0]
check(class_name(win(pane_widget(pane))) == "Natron::FloatingWidget",
      "the %s tab, cut by the scroll buttons and dragged out of the main window, is in %s (%s)"
      % (label, pane, class_name(win(pane_widget(pane)))))
