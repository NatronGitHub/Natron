"""A closed pane gives up its script name: no two live panes share a name, and app.<name> goes away.

Regression test: a closed pane may stay alive (FloatingWidget::closeEvent() takes its pane out of the
window with QScrollArea::takeWidget(), which orphans it, and nothing deletes it), and it kept its name.
Gui::getAvailablePaneName() only looks at the open panes, so the next new pane got the same name: after
a floating panel was docked back, the next floated panel's pane and the closed one were both "pane4"
(gui.gl_panel_tab_drag on Qt 6, in the RB-2.6 to RB-2.7 forward merge #2076). The closed pane's
app.<name> variable also stayed, bound to the closed pane.

For a docked and a floating pane: split a pane, close the new one, split again; every live pane has
its own name, and the closed name is no longer an attribute of app1 unless a new pane took it.
"""
import __main__

from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

# Natron declares app1.<pane name> in __main__ (TabWidget::setObjectName_mt_safe()); under Natron --test,
# this script runs with its own globals, where app is another object for the same App (GuiTest.cpp _run())
app1 = __main__.app1


def live_pane_names():
    """The names of all the TabWidget objects alive, closed ones included."""
    return [w.objectName() for w in QtWidgets.QApplication.allWidgets()
            if w.metaObject().className() == "Natron::TabWidget"]


def check_unique_names(what):
    """Fails the test, naming what was just done, if two live panes have the same name."""
    names = [n for n in live_pane_names() if n]
    duplicates = sorted(set(n for n in names if names.count(n) > 1))
    check(not duplicates, "after %s, several live panes are named %r (all names: %r)" % (what, duplicates, sorted(names)))


home = None
for name in sorted(n for n in live_pane_names() if n):
    if app.getTabWidget(name) is not None:
        home = name
        break
check(home is not None, "no open pane")
check_unique_names("the start")

for floating in (False, True):
    what = "closing a %s pane" % ("floating" if floating else "docked")
    pane = app.getTabWidget(home).splitHorizontally()
    check(pane is not None, "cannot split %s" % home)
    closed_name = pane.getScriptName()
    check(getattr(app1, closed_name, None) is not None, "no app1.%s variable for the new pane" % closed_name)
    if floating:
        pane.floatPane()
        wait_idle()
    pane.closePane()  # pane wraps a closed TabWidget now: not used again
    wait_idle()
    check(app.getTabWidget(closed_name) is None, "app.getTabWidget(%r) still finds the pane after %s" % (closed_name, what))
    variable_left = hasattr(app1, closed_name)  # checked last: the duplicate name below is the bug of #2076
    check_unique_names(what)

    new_pane = app.getTabWidget(home).splitHorizontally()
    check(new_pane is not None, "cannot split %s again" % home)
    wait_idle()
    print("%s: closed %s, then a new pane named %s" % (what, closed_name, new_pane.getScriptName()))
    check_unique_names("%s and splitting again" % what)
    check(app.getTabWidget(new_pane.getScriptName()) is not None, "the new pane is not found by its name")
    check(not variable_left, "app1.%s was still defined after %s" % (closed_name, what))
    new_pane.closePane()
    wait_idle()

print("pane names stay unique when panes are closed")
