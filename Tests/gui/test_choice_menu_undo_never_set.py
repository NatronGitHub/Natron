# Regression test for #2744: a layer menu that was never set is not saved, so that it follows the options of its
# inputs when they change. Picking a menu item in the panel then Undo, Paste Value then Undo, and Reset to default
# leave such a menu never set. The firstLayer menu of the test plug-in ChoiceRestore (Tests/OfxTestPlugin/
# NatronTestPluginChoice.cpp) without inputs has the options none, y, w, as the output layer of a Shuffle had them
# (none, then the planes of the project); once a Generator is connected, x comes first and none is gone. A menu that
# was set keeps its option there (none, which is missing) and the project saves it.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText

CHOICE = "net.natron.test.ChoiceRestore"
GENERATOR = "net.natron.test.Generator"
require_plugin(CHOICE)
require_plugin(GENERATOR)


def find_combobox(node, param_name):
    """The menu of a Choice parameter in the settings panel of node, by its paramName property."""
    panel = settings_panel(node)

    def in_panel(w):
        while w is not None:
            if w == panel:
                return True
            w = w.parentWidget()
        return False
    boxes = [w for w in all_widgets()
             if w.property("paramName") == param_name
             and w.metaObject().className() == "Natron::ComboBox"  # KnobComboBox has no Q_OBJECT
             and in_panel(w)]
    check(len(boxes) == 1, "%d menus for %s" % (len(boxes), param_name))
    return boxes[0]


class MenuSelector(QtCore.QObject):
    """Calls the setCurrentIndex(int) slot of a ComboBox, which has no Python bindings."""
    select = QtCore.Signal(int)

    def __init__(self, widget):
        super(MenuSelector, self).__init__()
        check(QtCore.QObject.connect(self, QtCore.SIGNAL("select(int)"), widget, QtCore.SLOT("setCurrentIndex(int)")),
              "cannot connect to ComboBox::setCurrentIndex(int)")


tmp = tempfile.mkdtemp(prefix="natron-choice-undo-never-set-")
try:
    def menu(box, item):
        """Right-click the menu box and choose item; fail if the right-click menu has no such item."""
        NatronGuiTest.clearDialogLog()
        context_menu(box, item)
        log = NatronGuiTest.getDialogLog()
        check(len(log) == 1 and log[0]["type"] == "menu" and log[0]["answer"] == item,
              "the right-click menu did not run %r: %r" % (item, log))

    # the source of Paste Value (a parameter can't be pasted on itself): another ChoiceRestore, set to the menu item 1,
    # which the project always saves (its value is not the default)
    source = app.createNode(CHOICE)
    check(source is not None, "createNode(%s) failed" % CHOICE)
    open_settings_panel(source)
    source_box = find_combobox(source, "firstLayer")
    source_selector = MenuSelector(source_box)  # kept: the connection lives as long as it does
    source_selector.select.emit(1)
    wait_idle()
    check(source.getParam("firstLayer").getValue() == 1,
          "the source menu: %d" % source.getParam("firstLayer").getValue())
    menu(source_box, "Copy/Copy Value")
    close_settings_panel(source)
    wait_idle()

    node = app.createNode(CHOICE)
    check(node is not None, "createNode(%s) failed" % CHOICE)
    generator = app.createNode(GENERATOR)
    check(generator is not None, "createNode(%s) failed" % GENERATOR)
    panel = node.getScriptName()
    open_settings_panel(node)
    layer = node.getParam("firstLayer")
    box = find_combobox(node, "firstLayer")
    selector = MenuSelector(box)
    check(layer.getValue() == 0 and layer.getOption(0) == "none",
          "firstLayer without inputs: %d (%s)" % (layer.getValue(), layer.getOption(layer.getValue())))
    check(layer.getNumOptions() > 1, "firstLayer without inputs has %d options" % layer.getNumOptions())

    def saved_with_inputs(name):
        """Connect the Generator, save the project as XML, disconnect it; whether the project saves the firstLayer of
        node (the source's is always saved)."""
        node.connectInput(0, generator)
        wait_idle()
        path = os.path.join(tmp, name + ".ntp")
        check(app.saveProjectCopy(path, TEXT), "saveProjectCopy(%s) failed" % path)
        node.disconnectInput(0)
        wait_idle()
        with open(path) as f:
            count = f.read().count("<Name>firstLayer</Name>")
        check(count in (1, 2), "%s: firstLayer saved %d times" % (name, count))
        return count == 2

    check(not saved_with_inputs("initial"), "the project saves firstLayer, which was never set")

    # a menu item picked, then Undo
    selector.select.emit(1)
    wait_idle()
    check(layer.getValue() == 1, "the menu item 1 selected %d" % layer.getValue())
    undo(panel)
    check(layer.getValue() == 0, "undo of the menu item: %d" % layer.getValue())
    check(not saved_with_inputs("undo-pick"), "undo of a menu item: the project saves firstLayer")

    # Paste Value, then Undo
    menu(box, "Paste Value")
    check(layer.getValue() == 1, "Paste Value: %d" % layer.getValue())
    undo(panel)
    check(layer.getValue() == 0, "undo of Paste Value: %d" % layer.getValue())
    check(not saved_with_inputs("undo-paste"), "undo of Paste Value: the project saves firstLayer")

    # Reset to default, its undo and redo
    selector.select.emit(1)
    wait_idle()
    menu(box, "Reset to default")
    check(layer.getValue() == 0, "Reset to default: %d" % layer.getValue())
    check(not saved_with_inputs("reset"), "Reset to default: the project saves firstLayer")
    undo(panel)
    check(layer.getValue() == 1, "undo of Reset to default: %d" % layer.getValue())
    redo(panel)
    check(layer.getValue() == 0 and not saved_with_inputs("reset-redo"), "redo of Reset to default")

    # a menu set to none keeps it, through a menu item picked and its Undo: the project saves it (set from Python,
    # which is not on the undo stack: picks that follow one another in the panel make one undo step)
    layer.setValue(1)
    layer.setValue(0)
    wait_idle()
    check(saved_with_inputs("set"), "a menu set to none: the project does not save firstLayer")
    selector.select.emit(1)
    wait_idle()
    undo(panel)
    check(layer.getValue() == 0 and saved_with_inputs("set-undo"),
          "a menu set to none, after a menu item and its undo: the project does not save firstLayer")
finally:
    shutil.rmtree(tmp, ignore_errors=True)
