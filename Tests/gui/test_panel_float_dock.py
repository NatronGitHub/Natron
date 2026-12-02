"""A node's properties panel, docked and floating (panes and windows of #2316).

Guards the buttons of a properties panel: the float button moves the panel into a floating window and,
clicked again, back into the Properties pane, first; the close button of a floating panel, or closing its
window, closes the panel (it is no longer shown, and reopening it docks it again), and closes no other
panel when the maximum number of open panels is reached (up to Natron 2.5, it docked the panel back
first, which closed the oldest docked panel). The parameters keep their values through all this.
"""
from natronpanes import *

require_plugin(GENERATOR)

gen = app.createNode(GENERATOR)
other = app.createNode(GENERATOR)
wait_idle()
name = gen.getScriptName()
properties = pane_of(PROPERTIES_LABEL)[0]


def panel(node_name=name):
    panels = [w for w in QtWidgets.QApplication.allWidgets()
              if class_name(w) == "Natron::NodeSettingsPanel" and w.objectName() == node_name]
    check(len(panels) == 1, "found %d settings panels of %s" % (len(panels), node_name))
    return panels[0]


def docked_panels():
    """The node names of the settings panels shown in the main window."""
    return sorted(w.objectName() for w in QtWidgets.QApplication.allWidgets()
                  if class_name(w) == "Natron::NodeSettingsPanel" and w.isVisible() and win(w) is main_window())


def panel_buttons():
    """The minimize, float and close buttons of the header of the panel (its last three buttons)."""
    p = panel()
    # from QApplication.allWidgets(): with PySide2, findChildren() may return wrappers of deleted widgets
    buttons = [b for b in QtWidgets.QApplication.allWidgets()
               if isinstance(b, QtWidgets.QAbstractButton) and p.isAncestorOf(b) and b.isVisible()
               and b.mapTo(p, QtCore.QPoint(0, 0)).y() < 40]
    buttons.sort(key=lambda b: b.mapTo(p, QtCore.QPoint(0, 0)).x())
    check(len(buttons) >= 3 and buttons[-3].isCheckable() and not buttons[-2].isCheckable(),
          "the header of the panel of %s has no minimize, float and close buttons" % name)
    return buttons[-3:]


def check_docked(what):
    p = panel()
    check(p.isVisible(), "the panel of %s is hidden after %s" % (name, what))
    check(win(p) is main_window(), "the panel of %s is in a %s after %s" % (name, class_name(win(p)), what))
    check(pane_widget(properties).isAncestorOf(p), "the panel of %s is not in the Properties pane after %s" % (name, what))
    check(not floating_windows(), "a floating window is shown after %s" % what)


def check_floating(what):
    p = panel()
    check(p.isVisible(), "the panel of %s is hidden after %s" % (name, what))
    check(class_name(win(p)) == "Natron::FloatingWidget", "the panel of %s is in a %s after %s"
          % (name, class_name(win(p)), what))
    check(floating_windows() == [win(p)], "%d floating windows after %s" % (len(floating_windows()), what))
    return win(p)


def check_closed(what):
    process_deferred_deletes()
    check(not floating_windows(), "a floating window is still shown after %s" % what)
    check(not panel().isVisible(), "the panel of %s is still shown after %s" % (name, what))
    check(gen.getParam("par").getValue() == 3.0, "par of %s is %r after %s" % (name, gen.getParam("par").getValue(), what))


gen.getParam("par").setValue(3.0)
open_settings_panel(gen)
check_docked("opening it")

# float and dock with the float button
click(panel_buttons()[1])
check_floating("the float button")
click(panel_buttons()[1])
check_docked("the float button again")
open_settings_panel(other)  # the panel of gen is docked again first: another panel opened goes above it
check_docked("opening another panel")

# the close button of the floating panel
click(panel_buttons()[1])
check_floating("the float button")
click(panel_buttons()[2])
check_closed("the close button of the floating panel")
open_settings_panel(gen)
check_docked("reopening it after closing it floating")

# its floating window closed
click(panel_buttons()[1])
window = check_floating("the float button")
window.close()
check_closed("closing the floating window of the panel")
open_settings_panel(gen)
check_docked("reopening it after closing its window")

# the maximum number of open panels reached: closing the floating panel closes no other panel
open_settings_panel(other)
open_settings_panel(gen)
docked = docked_panels()
check(other.getScriptName() in docked and name in docked, "the docked panels are %r" % docked)
max_panels = natron.getSettings().getParam("maxPanels")
default_max = max_panels.getValue()
max_panels.set(len(docked))  # the test mode does not save the settings
click(panel_buttons()[1])
check_floating("the float button, with %d panels at most" % len(docked))
click(panel_buttons()[2])
check_closed("the close button of the floating panel, with %d panels at most" % len(docked))
check(docked_panels() == sorted(n for n in docked if n != name),
      "closing the floating panel of %s with %d panels at most left the docked panels %r, %r before"
      % (name, len(docked), docked_panels(), docked))
max_panels.set(default_max)
check_layout_consistent("floating and docking a panel")
print("the panel was floated, docked and closed")
