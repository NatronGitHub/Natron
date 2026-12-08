"""Dragging tabs between panes and floating windows (panes and windows of #2316).

Guards the tab drags, done as the user does (press on the tab, move, release; see
test_gl_panel_tab_drag.py for the OpenGL panels): a tab dropped on another pane moves into it; dropped
outside the main window, it floats in a new window; dropped on a floating pane, it joins it. When the
last tab of a floating window goes back into the main window, the window closes and its pane is deleted.
In a floating window split in two panes, dragging the only tab of one of them out leaves the window with
the other pane and its tabs, and moving its only tab from one pane to the other ("<tab> here" in the
pane menu, or a drag into the other pane) keeps the window open, as does dropping the tab back on its own tab bar.

The drops are real everywhere but on macOS, where a drop that the test can't do (see drop_point()) is replaced by
GuiApp.moveTab(); elsewhere it fails the test.
"""
import sys

from natronpanes import *

main = main_window()
# above the windows of the other applications, without taking the focus: on macOS, QApplication::widgetAt(), which
# finds the pane under a dropped tab, finds no widget where another application's window covers the main window
main.raise_()
wait_idle()
home = pane_of(NODE_GRAPH_LABEL)[0]
properties = pane_of(PROPERTIES_LABEL)[0]
check(home != properties, "the %s and %s tabs are in the same pane" % (NODE_GRAPH_LABEL, PROPERTIES_LABEL))
n_start = len(pane_widgets())


def drop_point(name, xs=(0.5, 0.35, 0.65), ys=(0.5, 0.35, 0.65, 0.25, 0.75)):
    """A global point of the pane name, at one of the fractions xs and ys of its size, where a drop finds the pane
    under the mouse (QApplication::widgetAt() finds the pane or one of its children there), or None.

    On macOS, widgetAt() finds no widget in a floating window of an application that is not active (see
    can_drop_on()), nor where a window of another application covers a window of Natron.
    """
    pane = pane_widget(name)
    for fy in ys:
        for fx in xs:
            p = pane.mapToGlobal(QtCore.QPoint(int(pane.width() * fx), int(pane.height() * fy)))
            under = QtWidgets.QApplication.widgetAt(p)
            if under is not None and (under is pane or pane.isAncestorOf(under)):
                return p
    return None


def cannot_drop(what):
    """A drop that the test can't do here, what: on macOS (see drop_point()) the test goes on without it; elsewhere it
    fails."""
    check(sys.platform == "darwin", "%s: no point of the pane is found under the mouse" % what)
    print("%s: no point of the pane is found under the mouse here" % what)


def show_window_of(name):
    """Raises the window of the pane name, and activates it if it is a floating window: on macOS,
    QApplication::widgetAt() finds no widget in a floating window (an NSPanel) of an application that is not active."""
    w = win(pane_widget(name))
    w.raise_()
    if w is not main:
        w.activateWindow()
    wait_idle()


def drag_into(label, script_name, name):
    """Drags the tab label into the middle of the pane name (see cannot_drop() where no drop can find the pane)."""
    show_window_of(name)
    target = drop_point(name)
    if target is not None:
        drag_tab_to(label, target)
    else:
        cannot_drop("dragging the %s into %s" % (label, name))
        check(app.moveTab(script_name, app.getTabWidget(name)), "cannot move the %s into %s" % (label, name))
        wait_idle()


def window_of(label):
    return win(pane_widget(pane_of(label)[0]))


# 1. into another pane
drag_into(PROPERTIES_LABEL, PROPERTIES, home)
check(pane_of(PROPERTIES_LABEL)[0] == home, "the %s dropped on %s is in %s" % (PROPERTIES_LABEL, home, pane_of(PROPERTIES_LABEL)[0]))
check(app.getTabWidget(properties) is not None and tab_labels(properties) == [],
      "the emptied docked pane %s is not open and empty" % properties)
check_layout_consistent("dragging a tab into another pane")

# 1b. where in the pane: a drop in the middle of the Node Graph's pane goes into it, also over a child widget of the
#     pane that is smaller than it (up to Natron 2.5, the drop zones compared the position in the pane with the size
#     of the widget under the mouse, and such a drop split the pane); a drop near its right border splits it
SPLIT = 0.13  # TAB_DRAG_WIDGET_PERCENT_FOR_SPLITTING


def zone(x, y, w, h):
    """The drop zone of the position (x, y) in a rectangle of size w x h (TabWidget's drop rules)."""
    if x < 0 or x >= w or y < 0 or y >= h:
        return "none"
    if x / w < SPLIT:
        return "left"
    if x / w > 1 - SPLIT:
        return "right"
    if y / h < SPLIT:
        return "top"
    if y / h > 1 - SPLIT:
        return "bottom"
    return "all"


def middle_point_over_small_child(name):
    """A point in the middle zone of the pane name, over a child widget for whose size the point is near a border."""
    pane = pane_widget(name)
    for fy in [i / 20.0 for i in range(4, 17)]:
        for fx in [i / 40.0 for i in range(8, 33)]:
            local = QtCore.QPoint(int(pane.width() * fx), int(pane.height() * fy))
            g = pane.mapToGlobal(local)
            under = QtWidgets.QApplication.widgetAt(g)
            if under is None or under is pane or not pane.isAncestorOf(under):
                continue
            if zone(local.x(), local.y(), under.width(), under.height()) in ("left", "right", "top", "bottom"):
                return g
    return None


target = middle_point_over_small_child(home)
if target is None:
    cannot_drop("a drop in the middle of %s over a child widget smaller than it" % home)
    drag_into(CURVE_EDITOR_LABEL, CURVE_EDITOR, home)
else:
    drag_tab_to(CURVE_EDITOR_LABEL, target)
check(pane_of(CURVE_EDITOR_LABEL)[0] == home and len(pane_widgets()) == n_start,
      "the %s dropped in the middle of %s went into %s (panes: %r)"
      % (CURVE_EDITOR_LABEL, home, pane_of(CURVE_EDITOR_LABEL)[0], open_pane_names()))
target = drop_point(home, xs=(0.96,))
if target is None:
    cannot_drop("a drop near the right border of %s" % home)
else:
    before = open_pane_names()
    drag_tab_to(CURVE_EDITOR_LABEL, target)
    right = new_pane_after(before, "the drop near the right border of %s" % home)
    check(tab_labels(right) == [CURVE_EDITOR_LABEL] and win(pane_widget(right)) is main
          and pane_widget(right).x() > pane_widget(home).x(),
          "the drop near the right border of %s did not put the %s in a new pane on its right" % (home, CURVE_EDITOR_LABEL))
    drag_into(CURVE_EDITOR_LABEL, CURVE_EDITOR, home)
    click(header_buttons(right)[2])  # close the emptied split
    process_deferred_deletes()
check(len(pane_widgets()) == n_start, "%d panes alive, %d at the start" % (len(pane_widgets()), n_start))

# 2. out of the main window: a floating window
drag_tab_to(PROPERTIES_LABEL, free_point(main))
window = window_of(PROPERTIES_LABEL)
check(class_name(window) == "Natron::FloatingWidget", "the %s dropped outside the main window is in a %s"
      % (PROPERTIES_LABEL, class_name(window)))
floating = pane_of(PROPERTIES_LABEL)[0]
place_floating(window)  # on the screen, where the drops below find it
check(tab_labels(floating) == [PROPERTIES_LABEL], "the floating pane has the tabs %r" % tab_labels(floating))

# 3. into the floating pane
drag_into(CURVE_EDITOR_LABEL, CURVE_EDITOR, floating)
check(pane_of(CURVE_EDITOR_LABEL)[0] == floating, "the %s dropped on the floating pane is in %s"
      % (CURVE_EDITOR_LABEL, pane_of(CURVE_EDITOR_LABEL)[0]))
check(sorted(tab_labels(floating)) == sorted([PROPERTIES_LABEL, CURVE_EDITOR_LABEL]),
      "the floating pane has the tabs %r" % tab_labels(floating))

# 4. a split floating window: the only tab of one pane dragged back; the window stays with the other pane
second = split(floating)
check(win(pane_widget(second)) is window, "the split of the floating pane is not in its window")
drag_into(CURVE_EDITOR_LABEL, CURVE_EDITOR, second)
check(tab_labels(second) == [CURVE_EDITOR_LABEL], "the pane %s has the tabs %r" % (second, tab_labels(second)))
drag_into(CURVE_EDITOR_LABEL, CURVE_EDITOR, properties)
process_deferred_deletes()
check(pane_of(CURVE_EDITOR_LABEL)[0] == properties, "the %s did not go to %s" % (CURVE_EDITOR_LABEL, properties))
check(window in floating_windows(), "the floating window closed when one of its two panes was emptied")
check(pane_of(PROPERTIES_LABEL)[0] == floating and window_of(PROPERTIES_LABEL) is window,
      "the %s left its floating window" % PROPERTIES_LABEL)
check_layout_consistent("emptying one pane of a split floating window")

# 5. "Properties bin here" in the empty pane of the floating window: the window's only tab moves from one of its
#    panes to the other, which empties the window for a moment, but it stays open
pane_menu(second, "Properties bin here")
process_deferred_deletes()
check(window in floating_windows(), "the floating window closed when its only tab moved inside it with the menu")
check(pane_of(PROPERTIES_LABEL)[0] == second, "the %s is not in %s" % (PROPERTIES_LABEL, second))
pane_menu(floating, "Properties bin here")
process_deferred_deletes()
check(window in floating_windows() and pane_of(PROPERTIES_LABEL)[0] == floating,
      "the floating window closed when its only tab moved back with the menu")

# 5b. the window's only tab dragged into its other, empty pane, then dropped back on its own tab bar: the window stays
#     open (the drag closed the window before the drop, and the tab floated or went into the main window)
show_window_of(second)
target = drop_point(second)
if target is None:
    cannot_drop("dragging the %s into the empty pane %s of its window" % (PROPERTIES_LABEL, second))
else:
    drag_tab_to(PROPERTIES_LABEL, target)
    process_deferred_deletes()
    check(window in floating_windows() and pane_of(PROPERTIES_LABEL)[0] == second,
          "the %s dragged into the empty pane %s of its window is in %s (window shown: %s)"
          % (PROPERTIES_LABEL, second, pane_of(PROPERTIES_LABEL)[0], window in floating_windows()))
    bar, index = tab_bar(PROPERTIES_LABEL)
    drag_tab_to(PROPERTIES_LABEL, bar.mapToGlobal(bar.tabRect(index).center()))
    process_deferred_deletes()
    check(window in floating_windows() and pane_of(PROPERTIES_LABEL)[0] == second,
          "the %s dropped back on its own tab bar is in %s (window shown: %s)"
          % (PROPERTIES_LABEL, pane_of(PROPERTIES_LABEL)[0], window in floating_windows()))
    check_layout_consistent("dragging the only tab of a floating window inside it")

# 6. the last tab of the floating window back into the main window: the window closes, its panes are deleted
drag_into(PROPERTIES_LABEL, PROPERTIES, properties)
process_deferred_deletes()
check(not floating_windows(), "the floating window is still shown after its last tab left")
check(pane_of(PROPERTIES_LABEL)[0] == properties and window_of(PROPERTIES_LABEL) is main,
      "the %s did not go back to %s" % (PROPERTIES_LABEL, properties))
check(len(pane_widgets()) == n_start, "%d panes alive, %d at the start" % (len(pane_widgets()), n_start))
check_layout_consistent("dragging the last tab of a floating window back")
print("tabs dragged between docked and floating panes")
