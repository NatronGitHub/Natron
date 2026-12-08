"""A PyTabWidget of a closed pane raises RuntimeError instead of using the deleted pane (#2086, #2316).

A closed docked pane is deleted (with its splitter), but up to Natron 2.5 a PyTabWidget kept a raw pointer
to it: a script that kept the object of a pane that the user closed used the deleted pane, which could
crash Natron or return garbage. PyTabWidget now holds a QPointer, and raises RuntimeError, as a Param of a
deleted parameter does.

The test splits a pane from Python, keeps two objects of the new pane, closes the pane with its close
button, and calls every function of both objects, and GuiApp.moveTab() with one of them.
"""
import NatronGui
from natronpanes import *

home = pane_of(NODE_GRAPH_LABEL)[0]
n_before = len(pane_widgets())
pane = app.getTabWidget(home).splitHorizontally()
check(pane is not None, "cannot split %s" % home)
name = pane.getScriptName()
other = app.getTabWidget(name)
check(other is not None and other.count() == 0, "app.getTabWidget(%r) does not find the new empty pane" % name)

click(header_buttons(name)[2])  # the close button
process_deferred_deletes()
check(app.getTabWidget(name) is None, "the pane %s is still open after its close button was clicked" % name)
check(len(pane_widgets()) == n_before, "the closed pane %s was not deleted: %d panes alive, %d before"
      % (name, len(pane_widgets()), n_before))

# a Python panel, registered but in no pane, for appendTab(), insertTab() and removeTab(QWidget) (wrappers with code
# of their own in typesystem_natronGui.xml)
panel = NatronGui.PyPanel("fr.natron.test.paneClosedPanel", "Pane closed test panel", False, app)
app.registerPythonPanel(panel, "test_pane_closed_python_panel")

calls = [
    ("appendTab()", lambda p: p.appendTab(panel)),
    ("insertTab()", lambda p: p.insertTab(0, panel)),
    ("removeTab(panel)", lambda p: p.removeTab(panel)),
    ("count()", lambda p: p.count()),
    ("getScriptName()", lambda p: p.getScriptName()),
    ("getTabLabel(0)", lambda p: p.getTabLabel(0)),
    ("getCurrentIndex()", lambda p: p.getCurrentIndex()),
    ("setCurrentIndex(0)", lambda p: p.setCurrentIndex(0)),
    ("currentWidget()", lambda p: p.currentWidget()),
    ("removeTab(0)", lambda p: p.removeTab(0)),
    ("closeTab(0)", lambda p: p.closeTab(0)),
    ("closeCurrentTab()", lambda p: p.closeCurrentTab()),
    ("setNextTabCurrent()", lambda p: p.setNextTabCurrent()),
    ("floatCurrentTab()", lambda p: p.floatCurrentTab()),
    ("floatPane()", lambda p: p.floatPane()),
    ("splitHorizontally()", lambda p: p.splitHorizontally()),
    ("splitVertically()", lambda p: p.splitVertically()),
    ("closePane()", lambda p: p.closePane()),
    ("app.moveTab()", lambda p: app.moveTab(CURVE_EDITOR, p)),
]
for which, p in (("the object used to split", pane), ("another object", other)):
    for what, call in calls:
        try:
            result = call(p)
        except RuntimeError as e:
            print("%s of %s: RuntimeError: %s" % (what, which, e))
            continue
        check(False, "%s of %s of the closed pane returned %r instead of raising RuntimeError" % (what, which, result))

app.unregisterPythonPanel(panel)
wait_idle()
check(open_pane_names() and len(pane_widgets()) == n_before, "the calls on the closed pane changed the panes")
check_layout_consistent("closing a pane and using its PyTabWidget")
print("every function of a closed pane's PyTabWidget raises RuntimeError")
