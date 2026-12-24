# Regression test for #1554: Natron exits cleanly with a Python panel in a floating pane, a floating node
# settings panel, a modal dialog that was created but not shown, and two viewers in one pane; and with a
# Python panel closed in a pane that Python still holds, which hung Natron at exit (#3182).
import NatronGui
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

require_plugin(GENERATOR)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
viewer.connectInput(0, gen)
viewer2 = app.createNode("fr.inria.built-in.Viewer")
check(viewer2 is not None, "no second viewer")
viewer2.connectInput(0, gen)
wait_idle()
viewerTabs = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerTab"]
check(len(viewerTabs) == 2, "%d viewer tabs" % len(viewerTabs))
check(viewerTabs[0].parentWidget() is not None and viewerTabs[1].parentWidget() is not None, "a viewer tab has no parent")

# a Python panel, registered, in a pane that is then floated
panel = NatronGui.PyPanel("fr.natron.test.exitPanel", "Exit test panel", True, app)
panel.createStringParam("text", "Text")
app.registerPythonPanel(panel, "test_exit_panels_panel")
panes = [p for p in (app.getTabWidget("pane%d" % i) for i in range(1, 12)) if p is not None]
check(panes, "no pane")
pane = panes[-1]
check(pane.appendTab(panel), "appendTab() failed")
pane.floatPane()
wait_idle()


def tab_labels(tab_widget):
    return [tab_widget.getTabLabel(i) for i in range(tab_widget.count())]


# a Python panel closed in a pane of the main window, which Python still holds
docked = panes[0]
check(docked.getScriptName() != pane.getScriptName(), "one pane only")
closed_panel = NatronGui.PyPanel("closedPanel", "Closed panel", False, app)
check(docked.appendTab(closed_panel), "appendTab() of the panel to close failed")
wait_idle()
labels = [docked.getTabLabel(i) for i in range(docked.count())]
check("Closed panel" in labels, "the panel to close is not in its pane: %r" % labels)
docked.closeTab(labels.index("Closed panel"))
wait_idle()
# hidden, and a child of the main window, which deletes it before its own data: left a child of the pane, it
# was deleted after that data, and ~PyPanel() looped on the freed tab list
check(not closed_panel.isVisible(), "the closed panel is visible")
parent = closed_panel.parentWidget()
check(parent is not None and parent.metaObject().className() == "Natron::Gui",
      "the closed panel is a child of %s" % (parent.metaObject().className() if parent is not None else None))

# inserted again before the other tabs of the pane: a hidden child of the pane until it is made current
check(docked.count() > 0, "the pane has no other tab")
current = docked.getCurrentIndex()
docked.insertTab(0, closed_panel)
wait_idle()
check(docked.getTabLabel(0) == "Closed panel", "the inserted panel is not the first tab: %r" % docked.getTabLabel(0))
check(not closed_panel.isVisible(), "the inserted panel, not current, is visible")
parent = closed_panel.parentWidget()
check(parent is not None and parent.metaObject().className() == "Natron::TabWidget",
      "the inserted panel is a child of %s" % (parent.metaObject().className() if parent is not None else None))
docked.setCurrentIndex(0)
wait_idle()
check(closed_panel.isVisible(), "the inserted panel, made current, is hidden")


# inserted or appended again into its own pane: it stays where it is, listed once and shown
count = docked.count()
docked.insertTab(0, closed_panel)
wait_idle()
check(not docked.appendTab(closed_panel), "appendTab() of a tab of the pane succeeded")
wait_idle()
check(docked.count() == count and tab_labels(docked).count("Closed panel") == 1,
      "the panel inserted in its own pane is listed %d times" % tab_labels(docked).count("Closed panel"))
check(closed_panel.isVisible(), "the current panel, inserted in its own pane, is hidden")
# appended to another pane: moved there; and inserted back
check(pane.appendTab(closed_panel), "appendTab() to another pane failed")
wait_idle()
check("Closed panel" not in tab_labels(docked), "the panel moved to another pane is still in its pane")
check(tab_labels(pane).count("Closed panel") == 1, "the moved panel is listed %r" % tab_labels(pane))
docked.insertTab(0, closed_panel)
wait_idle()
check("Closed panel" not in tab_labels(pane), "the panel inserted back is still in the other pane")
check(tab_labels(docked).index("Closed panel") == 0,
      "the panel inserted back is not the first tab: %r" % tab_labels(docked))
# and closed again, to exit with it closed
docked.closeTab(0)
wait_idle()
docked.setCurrentIndex(current)
wait_idle()

# a modal dialog, created but not shown
dialog = app.createModalDialog()
dialog.addWidget(QtWidgets.QLabel("exit test"))

# the settings panel of the Generator, floated
open_settings_panel(gen)
panels = [w for w in all_widgets()
          if w.metaObject().className() in ("Natron::NodeSettingsPanel", "Natron::DockablePanel") and w.isVisible()
          and w.objectName() == gen.getScriptName()]
check(panels, "no visible settings panel for %s" % gen.getScriptName())
check(QtCore.QMetaObject.invokeMethod(panels[0], "floatPanel"), "floatPanel() failed")
wait_idle()
floating = [w for w in top_level_widgets()
            if w.metaObject().className() == "Natron::FloatingWidget" and w.isVisible()]
check(len(floating) >= 2, "%d floating windows" % len(floating))
print("%d floating windows, %d viewer tabs" % (len(floating), len(viewerTabs)))
