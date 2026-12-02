"""Dragging tabs between panes (panes and windows of #2316).

Guards the tab drags, done as the user does (press on the tab, move, release; see
test_gl_panel_tab_drag.py for the OpenGL panels): a tab dropped on another pane moves into it, a drop in
the middle of a pane goes into it, and a drop near a border of the pane splits it.
"""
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


def drag_into(label, script_name, name):
    """Drags the tab label into the middle of the pane name, or moves it there with GuiApp.moveTab() where no drop
    can find the pane (see drop_point())."""
    target = drop_point(name)
    if target is not None:
        drag_tab_to(label, target)
    else:
        print("the pane %s can't be found under the mouse here: moving the %s with app.moveTab()" % (name, label))
        check(app.moveTab(script_name, app.getTabWidget(name)), "cannot move the %s into %s" % (label, name))
        wait_idle()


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
    print("no child widget of %s where the old drop rules split the pane: middle drop only" % home)
    drag_into(CURVE_EDITOR_LABEL, CURVE_EDITOR, home)
else:
    drag_tab_to(CURVE_EDITOR_LABEL, target)
check(pane_of(CURVE_EDITOR_LABEL)[0] == home and len(pane_widgets()) == n_start,
      "the %s dropped in the middle of %s went into %s (panes: %r)"
      % (CURVE_EDITOR_LABEL, home, pane_of(CURVE_EDITOR_LABEL)[0], open_pane_names()))
target = drop_point(home, xs=(0.96,))
if target is None:
    print("the right border of %s can't be found under the mouse here: no drop there" % home)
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

print("tabs dragged between docked panes")
