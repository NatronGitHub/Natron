"""A tab dropped near an edge of a pane goes into a new pane on that side (#3022,
https://github.com/NatronGitHub/Natron/issues/3022).

The drop splits the pane, as its preview frame shows: near the left or top edge, the new pane is left of or above the
old one, near the right or bottom edge, right of or below it, and the dropped tab is alone in the new pane. A drop near
the left or top edge put the tab in the old pane, now on the right or at the bottom, and left the new pane empty. The
same holds in a floating window. A drop anywhere on an empty pane puts the tab into it, without a split.

The drops are real everywhere but on macOS, where a drop that the test can't do (see cannot_drop()) is left out, and
the test is skipped if it could do none; elsewhere it fails the test.
"""
from natronpanes import *

SPLIT = 0.13  # TAB_DRAG_WIDGET_PERCENT_FOR_SPLITTING

main = main_window()
main.raise_()  # see test_tab_drag_panes.py
wait_idle()
home = pane_of(PROPERTIES_LABEL)[0]  # the pane that is split
origin = pane_of(CURVE_EDITOR_LABEL)[0]  # the pane of the dragged tab
check(home != origin, "the %s and %s tabs are in the same pane" % (PROPERTIES_LABEL, CURVE_EDITOR_LABEL))
drops = 0  # the drops done


def point_near(name, side):
    """A global point of the pane name in its drop zone near the edge side, over the pane or one of its children (where
    a drop finds the pane), or None."""
    pane = pane_widget(name)
    headers = [c for c in keep(pane.children())
               if isinstance(c, QtWidgets.QWidget) and class_name(c) == "Natron::TabWidgetHeader"]
    check(len(headers) == 1, "the pane %s has %d headers" % (name, len(headers)))
    w, h = pane.width(), pane.height()
    below_header = headers[0].geometry().bottom() + 1
    middle_y = (below_header + h) // 2
    local = {"left": (int(w * SPLIT / 3), middle_y),
             "right": (int(w * (1 - SPLIT / 3)), middle_y),
             "top": (w // 2, below_header + 2),
             "bottom": (w // 2, int(h * (1 - SPLIT / 3)))}[side]
    if side == "top":
        check(local[1] < h * SPLIT, "the header of %s covers the top drop zone" % name)
    p = pane.mapToGlobal(QtCore.QPoint(*local))
    under = QtWidgets.QApplication.widgetAt(p)
    if under is not None and (under is pane or pane.isAncestorOf(under)):
        return p
    return None


def corner(name):
    return pane_widget(name).mapToGlobal(QtCore.QPoint(0, 0))


def drop_splits(target_pane, side):
    """Drops the Curve Editor near the edge side of target_pane, checks that it is alone in a new pane on that side,
    in the same window, then moves it back and closes the new pane."""
    global drops
    what = "a drop near the %s edge of %s" % (side, target_pane)
    target = point_near(target_pane, side)
    if target is None:
        cannot_drop(what)
        return
    drops += 1
    before = open_pane_names()
    drag_tab_to(CURVE_EDITOR_LABEL, target)
    new = new_pane_after(before, what)
    check(tab_labels(new) == [CURVE_EDITOR_LABEL], "%s: the new pane %s has %r" % (what, new, tab_labels(new)))
    check(CURVE_EDITOR_LABEL not in tab_labels(target_pane), "%s: it has %r" % (what, tab_labels(target_pane)))
    check(win(pane_widget(new)) is win(pane_widget(target_pane)), "%s: the new pane %s is in another window" % (what, new))
    a, b = corner(new), corner(target_pane)
    on_its_side = {"left": a.x() < b.x() and a.y() == b.y(),
                   "right": a.x() > b.x() and a.y() == b.y(),
                   "top": a.y() < b.y() and a.x() == b.x(),
                   "bottom": a.y() > b.y() and a.x() == b.x()}[side]
    check(on_its_side, "%s: the new pane %s is at %r, %s at %r"
          % (what, new, (a.x(), a.y()), target_pane, (b.x(), b.y())))
    check_layout_consistent(what)
    # back to its pane, and the emptied split is closed
    check(app.moveTab(CURVE_EDITOR, app.getTabWidget(origin)), "cannot move the %s back into %s" % (CURVE_EDITOR_LABEL, origin))
    wait_idle()
    click(header_buttons(new)[2])
    process_deferred_deletes()
    check(open_pane_names() == before, "after closing %s: panes %r, %r before" % (new, open_pane_names(), before))


# 1. the four edges of a docked pane
for side in ("left", "right", "top", "bottom"):
    drop_splits(home, side)

# 2. near an edge of an empty pane: the tab goes into it, without a split
panes_before_split = open_pane_names()
empty = split(home)
for side in ("left", "top"):
    what = "a drop near the %s edge of the empty pane %s" % (side, empty)
    target = point_near(empty, side)
    if target is None:
        cannot_drop(what)
        continue
    drops += 1
    before = open_pane_names()
    drag_tab_to(CURVE_EDITOR_LABEL, target)
    check(open_pane_names() == before, "%s: panes %r, %r before" % (what, open_pane_names(), before))
    check(tab_labels(empty) == [CURVE_EDITOR_LABEL], "%s: it has %r" % (what, tab_labels(empty)))
    check_layout_consistent(what)
    check(app.moveTab(CURVE_EDITOR, app.getTabWidget(origin)), "cannot move the %s back into %s" % (CURVE_EDITOR_LABEL, origin))
    wait_idle()
click(header_buttons(empty)[2])
process_deferred_deletes()
check(open_pane_names() == panes_before_split, "after closing the empty pane %s: panes %r, %r before"
      % (empty, open_pane_names(), panes_before_split))
print("panes before floating the %s: %r (home %s)" % (PROPERTIES_LABEL, open_pane_names(), home))

# 3. the left and top edges of the pane of a floating window: the new pane goes first in that window
drag_tab_to(PROPERTIES_LABEL, free_point(main))
window = win(pane_widget(pane_of(PROPERTIES_LABEL)[0]))
check(class_name(window) == "Natron::FloatingWidget", "the %s dropped outside the main window is in a %s"
      % (PROPERTIES_LABEL, class_name(window)))
floating = pane_of(PROPERTIES_LABEL)[0]
place_floating(window)
window.raise_()
window.activateWindow()  # see show_window_of() in test_tab_drag_panes.py
wait_idle()
for side in ("left", "top"):
    drop_splits(floating, side)
# back into its pane, or, if that pane closed when its only tab floated, into the pane of the Curve Editor
back = home if home in open_pane_names() else origin
check(app.moveTab(PROPERTIES, app.getTabWidget(back)), "cannot move the %s back into %s" % (PROPERTIES_LABEL, back))
wait_idle()
process_deferred_deletes()
check(not floating_windows(), "the floating window is still shown after its last tab left")

if drops == 0:
    NatronGuiTest.skip("no drop could find a pane under the mouse here")
print("%d drops near the edges of panes" % drops)
