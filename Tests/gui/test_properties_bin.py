# Properties panel (#2316, https://github.com/NatronGitHub/Natron/issues/2316): several settings panels in the
# Properties bin: the last opened one on top, at most "Maximum number of open settings panels" of them (the
# oldest closes), and the buttons of a panel's header: rename the node in its name field, the panel's undo and
# redo, restore the defaults, centre the node graph on the node, minimize and close the panel. A name that Natron
# refuses in the name field renames nothing and adds no undo step.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

GROUP = "fr.inria.built-in.Group"


def open_panels():
    """The script names of the settings panels in the Properties bin, from top to bottom."""
    panels = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeSettingsPanel" and w.isVisible()
                          and w.parentWidget() is not None)
    panels.sort(key=lambda p: p.mapTo(p.window(), QtCore.QPoint(0, 0)).y())
    return [p.objectName() for p in panels]


def header_button(node, tooltip_part):
    panel = settings_panel(node)
    name = panel.objectName()
    found = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and tooltip_part in w.toolTip()
                         and _in_panel(w, name))
    check(len(found) == 1, "the %r button of the panel of %s: %d" % (tooltip_part, node.getScriptName(), len(found)))
    return found[0]


def _in_panel(w, name):
    while w is not None:
        if w.metaObject().className() == "Natron::NodeSettingsPanel":
            return w.objectName() == name
        w = w.parentWidget()
    return False


nodes = []
for i in range(4):
    n = app.createNode(GROUP)
    n.setPosition(300 * i, 0)
    p = n.createDoubleParam("value", "Value")
    p.setDefaultValue(1.0)
    p.restoreDefaultValue()
    n.refreshUserParamsGUI()
    nodes.append(n)
wait_idle()
names = [n.getScriptName() for n in nodes]

# each panel opens on top of the others
settings = natron.getSettings()
max_panels = settings.getParam("maxPanels")
max_panels.set(3)
for n in nodes[:3]:
    open_settings_panel(n)
check(open_panels() == [names[2], names[1], names[0]], "the open panels: %r" % open_panels())
# a fourth one closes the oldest
open_settings_panel(nodes[3])
check(open_panels() == [names[3], names[2], names[1]], "with at most 3 panels: %r" % open_panels())
max_panels.set(10)

node = nodes[3]
param = node.getParam("value")

# the name field of the header renames the node (the label), as one undo step of the panel
fields = [w for w in find_widgets(lambda w: w.metaObject().className() == "Natron::LineEdit" and w.isVisible()
                                  and _in_panel(w, names[3]) and w.text() == node.getLabel())]
check(len(fields) == 1, "the name field of the panel of %s: %d" % (names[3], len(fields)))
set_field(fields[0], "Renamed")
check(node.getLabel() == "Renamed", "the name field did not rename the node: %r" % node.getLabel())
# a name that Natron refuses (the script name of another node) shows why, renames nothing and adds no undo step to the
# panel (its step passes on the obsolete flag of the refused rename)
stack0 = NatronGuiTest.getUndoStack(node)
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["ok"])
set_field(fields[0], names[2])
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["type"] == "dialog", "the name of %s: the dialogs shown %r" % (names[2], log))
check(node.getLabel() == "Renamed", "the name of %s renamed the node: %r" % (names[2], node.getLabel()))
check(NatronGuiTest.getUndoStack(node) == stack0, "the name of %s, refused: the undo stack of the panel went from %r "
      "to %r" % (names[2], stack0, NatronGuiTest.getUndoStack(node)))

# the undo and redo buttons of the panel
param.set(1.0)
click_page(node, "User")
boxes = param_widgets("value", "SpinBox")
check(len(boxes) == 1, "value: %d fields" % len(boxes))
set_field(boxes[0], "5")
check_close(param.get(), 5.0, 1e-9, "typed value")
header_button(node, "Undo the last change").click()
wait_idle()
check_close(param.get(), 1.0, 1e-9, "the panel's undo button")
header_button(node, "Redo the last change").click()
wait_idle()
check_close(param.get(), 5.0, 1e-9, "the panel's redo button")

# restore the defaults, and undo
header_button(node, "Restore default values").click()
wait_idle()
check_close(param.get(), 1.0, 1e-9, "the restore defaults button")
undo(settings_panel(node).objectName())
check_close(param.get(), 5.0, 1e-9, "undo of restore defaults")

# centre the node graph on the node: zoomed in on another node, the node is out of the view, then in it
far = app.createNode(GROUP)
far.setPosition(3000, 3000)
wait_idle()
app.selectNode(far, True)
NatronGuiTest.sendKey("NodeGraph", "F")  # frames the selected node, at zoom 1 at most
wait_idle()


def in_view(n):
    x, y, w, h = NatronGuiTest.getVisibleRect()
    cx, cy = node_center(n)
    return x <= cx <= x + w and y <= cy <= y + h


check(not in_view(nodes[1]), "%s is in the view before the click" % names[1])
header_button(nodes[1], "Centers the node graph").click()
wait_idle()
check(in_view(nodes[1]), "the centre button did not bring %s into the view: %r" % (names[1], NatronGuiTest.getVisibleRect()))

# minimize: only the header is shown; again: the parameters are back
minimize = header_button(node, "Minimize the panel")
minimize.click()
wait_idle()
check(param_widgets("value", "SpinBox") == [], "the minimized panel still shows its parameters")
minimize.click()
wait_idle()
check(len(param_widgets("value", "SpinBox")) == 1, "the panel shows its parameters again")

# close
header_button(node, "Close the panel").click()
wait_idle()
check(names[3] not in open_panels(), "the close button did not close the panel: %r" % open_panels())
