# Regression test for #1744: Space toggled a read-only checkbox (AnimatedCheckBox::keyPressEvent()),
# e.g. a disabled Boolean parameter, although a click doesn't.
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def find_checkbox(param_name):
    """The checkbox of a Boolean parameter in the open settings panels, by its paramName property."""
    boxes = [w for w in all_widgets()
             if w.property("paramName") == param_name
             and w.metaObject().className() == "Natron::AnimatedCheckBox"]
    check(len(boxes) == 1, "%d checkboxes for %s" % (len(boxes), param_name))
    return boxes[0]


def press_space(widget):
    """Send Space to the widget, without the keyboard focus (NATRON_TEST_NO_FOCUS)."""
    for event_type in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
        event = QtGui.QKeyEvent(event_type, QtCore.Qt.Key_Space, QtCore.Qt.NoModifier, " ")
        QtWidgets.QApplication.sendEvent(widget, event)
    wait_idle()


g = app.createNode("fr.inria.built-in.Group")
check(g is not None, "createNode(Group) failed")
read_only = g.createBooleanParam("natronTestReadOnly", "Read-only")
read_only.setEnabled(False)
editable = g.createBooleanParam("natronTestEditable", "Editable")
g.refreshUserParamsGUI()
open_settings_panel(g)

# the editable one toggles: the key reaches the checkbox
press_space(find_checkbox("natronTestEditable"))
check(editable.getValue(), "Space did not toggle an editable checkbox")
press_space(find_checkbox("natronTestReadOnly"))
check(not read_only.getValue(), "Space toggled a read-only checkbox")

# a checkbox with an expression doesn't toggle, also after a render of its node, which makes the parameters of the node
# read-only while it renders (KnobHolder::setKnobsFrozen(), KnobGuiBool::setReadOnly())
require_plugin(GENERATOR)
cache = app.createNode("fr.inria.built-in.DiskCache")
cache.connectInput(0, app.createNode(GENERATOR))
driven = cache.createBooleanParam("natronTestExpression", "Expression")
cache.refreshUserParamsGUI()
open_settings_panel(cache)
driven.setExpression("True", False)
wait_idle()
clicks = []
box = find_checkbox("natronTestExpression")
QtCore.QObject.connect(box, QtCore.SIGNAL("clicked(bool)"), clicks.append)
press_space(box)
check(not clicks, "Space toggled a checkbox with an expression")
app.render(cache, 1, 1)
check(app.waitForRenders(30.), "the DiskCache still renders")
wait_idle()
press_space(box)
check(not clicks, "Space toggled a checkbox with an expression after a render of its node")
driven.setExpression("", False)
wait_idle()
press_space(box)
check(len(clicks) == 1, "Space did not toggle the checkbox without its expression")
