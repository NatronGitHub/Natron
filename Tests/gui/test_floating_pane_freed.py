"""A closed floating window deletes its pane (#2104, part of #2086; panes and windows of #2316).

Up to Natron 2.5, when a floating window closed (its last tab dragged back into the main window, its pane
closed, or the window closed), FloatingWidget::closeEvent() took the pane out of the window
(QScrollArea::takeWidget()) and nothing deleted it: each float-and-dock left a hidden pane, with its header
and buttons, until Natron quit. The window now deletes the closed pane, and a PyTabWidget of that pane
raises RuntimeError.

The test floats a pane in three ways and closes its window in three ways, and checks after each that no
closed pane is left alive.
"""
from natronpanes import *

main = main_window()
home = pane_of(NODE_GRAPH_LABEL)[0]
n_before = len(pane_widgets())


def check_freed(what):
    process_deferred_deletes()
    check(not floating_windows(), "a floating window is still shown after %s" % what)
    n = len(pane_widgets())
    check(n == n_before, "after %s, %d panes are alive, %d before: the closed pane was not deleted" % (what, n, n_before))
    check_layout_consistent(what)
    print("%s: no pane left" % what)


def float_pane(name):
    """Floats the pane name with Python; returns its floating window."""
    app.getTabWidget(name).floatPane()
    wait_idle()
    window = win(pane_widget(name))
    check(class_name(window) == "Natron::FloatingWidget", "the pane %s is in a %s after floatPane()" % (name, class_name(window)))
    return window


# 1. a tab dragged out of the main window (a new pane in a floating window), and back into its pane
drag_tab_to(CURVE_EDITOR_LABEL, free_point(main))
floating = pane_of(CURVE_EDITOR_LABEL)[0]
check(win(pane_widget(floating)) is not main, "the %s dragged out of the main window did not float" % CURVE_EDITOR_LABEL)
drag_tab_to(CURVE_EDITOR_LABEL, pane_center(home))
where = pane_of(CURVE_EDITOR_LABEL)[0]
check(where == home, "the %s did not go back to the pane %s, but into %s (in a %s), panes: %r"
      % (CURVE_EDITOR_LABEL, home, where, class_name(win(pane_widget(where))), open_pane_names()))
check_freed("dragging a floating tab back into the main window")

# 2. a floating pane closed with its close button; a PyTabWidget of it raises RuntimeError once it is deleted
name = split(home)
pane = app.getTabWidget(name)
float_pane(name)
click(header_buttons(name)[2])
check_freed("closing a floating pane with its close button")
try:
    count = pane.count()
except RuntimeError:
    count = None
check(count is None, "count() of the closed floating pane returned %r instead of raising RuntimeError" % (count,))

# 3. a floating window closed (its title bar button), with its tabs
name = split(home)
check(app.moveTab(DOPE_SHEET, app.getTabWidget(name)), "cannot move the %s into %s" % (DOPE_SHEET_LABEL, name))
window = float_pane(name)
window.close()
check_freed("closing a floating window")
check(win(pane_widget(pane_of(DOPE_SHEET_LABEL)[0])) is main, "the %s did not go back to the main window" % DOPE_SHEET_LABEL)
