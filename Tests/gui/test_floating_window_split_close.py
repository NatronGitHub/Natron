"""Closing a floating window closes all its panes, also when it is split (#2086, panes and windows of #2316).

Up to Natron 2.5, closing a floating window whose content was split closed only its first pane:
FloatingWidget walked the splitters while TabWidget::closePane() moved the other side of each split out
of them, so the other panes stayed open but hidden, with their tabs, and kept their script names.

The test floats a pane with the Curve Editor, splits it twice from its menu (the Dope Sheet goes into one
of the new panes), and closes the floating window. Every pane of the window must be closed, and its tabs
moved back into the main window, where they are shown.
"""
from natronpanes import *

main = main_window()
home = pane_of(NODE_GRAPH_LABEL)[0]
first = split(home)
check(app.moveTab(CURVE_EDITOR, app.getTabWidget(first)), "cannot move the %s into %s" % (CURVE_EDITOR_LABEL, first))
wait_idle()

# float the pane from its menu: it is the only pane of a new floating window
before = floating_windows()
pane_menu(first, "Float pane")
windows = [w for w in floating_windows() if w not in before]
check(len(windows) == 1, "floating the pane %s opened %d windows" % (first, len(windows)))
window = windows[0]
check(win(pane_widget(first)) is window, "the pane %s is not in the floating window" % first)

# split it twice: three panes in the window, the Dope Sheet in the second one
second = split(first, vertical=False)
check(app.moveTab(DOPE_SHEET, app.getTabWidget(second)), "cannot move the %s into %s" % (DOPE_SHEET_LABEL, second))
third = split(second)
wait_idle()
in_window = [n for n in (first, second, third) if win(pane_widget(n)) is window]
check(in_window == [first, second, third], "only the panes %r are in the floating window" % in_window)
print("floating window with the panes %s, %s and %s" % (first, second, third))

window.close()  # as its title bar button does
process_deferred_deletes()

check(window not in floating_windows(), "the floating window is still shown")
left = [n for n in (first, second, third) if app.getTabWidget(n) is not None]
check(not left, "the panes %r of the closed floating window are still open" % left)
for label in (CURVE_EDITOR_LABEL, DOPE_SHEET_LABEL):
    name = pane_of(label)[0]
    check(win(pane_widget(name)) is main, "the %s tab is in the pane %s, not in the main window" % (label, name))
check_layout_consistent("closing the floating window")
print("closing the split floating window closed its three panes")
