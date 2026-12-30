# Regression test: the undo and the redo of a parameter change, of Reset to default and of a connection call the
# plug-in's kOfxActionInstanceChanged with the reason "user edited", as the change itself did. A plug-in that then sets
# other parameters in an edit block (paramEditBegin()/paramEditEnd()) pushed one more undo command onto the undo stack
# of its settings panel while an undo stack was undoing or redoing. On the stack that runs (a parameter change),
# QUndoStack::push() deletes the commands from the current index on: an Undo added a command and lost the steps to redo,
# and a Redo deleted the command that it was redoing (a use after free, by reading QUndoStack::redo(), which reads the
# command after its redo(); this test can't show it). On the panel's stack while the node graph's runs (a connection),
# the push added a step that the user didn't make and dropped that panel's steps to redo. The edits that the plug-in
# makes during an undo or a redo are now applied without an undo command: they are part of the effect of that undo or
# redo, which makes them again each time.
#
# Grain (openfx-misc) sets the sizes, irregularities and intensities of a preset in an edit block when the user picks it
# in the Presets menu, or resets the menu to its default. The pick (or the reset) and the plug-in's answer are one undo
# step (they were two, the answer before the pick); undoing it gives back the values before it, redoing it the values
# after it, with the same steps every time. A Constant (openfx-misc) whose
# Frame Range follows its Source sets it, in an edit block, when its Source changes: undoing and redoing a connection
# in the node graph sets the Frame Range of the Source of the time, and adds no step to the panel of the Constant (or
# changes none of its steps). The plug-in's answer to the connection itself is part of the connection's step, on the
# node graph's stack, not a step of the panel, whose undo would leave the Frame Range of the other Source.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

GRAIN = "net.sf.openfx.GrainPlugin"
CONSTANT = "net.sf.openfx.ConstantPlugin"
FRAME_RANGE = "net.sf.openfx.FrameRange"
for plugin in (GRAIN, CONSTANT, FRAME_RANGE, GENERATOR):
    require_plugin(plugin)

# a preset of Grain, which sets the red, green and blue sizes, irregularities and intensities
PRESET = 1
CHANNELS = ("red", "green", "blue")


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
    """Calls the setCurrentIndex(int) slot of a ComboBox (a pick in the menu), which has no Python bindings."""
    select = QtCore.Signal(int)

    def __init__(self, widget):
        super(MenuSelector, self).__init__()
        check(QtCore.QObject.connect(self, QtCore.SIGNAL("select(int)"), widget, QtCore.SLOT("setCurrentIndex(int)")),
              "cannot connect to ComboBox::setCurrentIndex(int)")


def stack(node):
    """The index and the commands of the undo stack of the settings panel of node."""
    s = NatronGuiTest.getUndoStack(node)
    return s["index"], s["commands"]


def do(target, app_method, shortcut):
    """The undo or the redo of target: "app" for App.undo() or App.redo() (the node graph's stack, whichever stack is
    active), else the shortcut in target."""
    if target == "app":
        app_method()
        wait_idle()
    else:
        shortcut(target)


def undo_redo(what, target, watched, steps, values, before, after):
    """Twice: undo the steps of an edit in target, then redo them, each time checking that the stack of the panel of
    watched keeps its commands (and moves its index when target is that panel), and that values() is before once all the
    steps are undone, after once they are redone."""
    index1, commands1 = stack(watched)
    own = target == watched.getScriptName()
    for rnd in range(2):
        for i in range(steps):
            do(target, app.undo, undo)
            index, commands = stack(watched)
            print("%s, round %d, undo %d: index %d, %r, values %r" % (what, rnd, i + 1, index, commands, values()))
            check(commands == commands1, "%s, undo %d: the commands of the panel changed: %r, not %r"
                  % (what, i + 1, commands, commands1))
            check(index == (index1 - i - 1 if own else index1), "%s, undo %d: index %d" % (what, i + 1, index))
        check(values() == before, "%s: the undo gave %r, not %r" % (what, values(), before))
        for i in range(steps):
            do(target, app.redo, redo)
            index, commands = stack(watched)
            print("%s, round %d, redo %d: index %d, %r, values %r" % (what, rnd, i + 1, index, commands, values()))
            check(commands == commands1, "%s, redo %d: the commands of the panel changed: %r, not %r"
                  % (what, i + 1, commands, commands1))
            check(index == (index1 - steps + i + 1 if own else index1), "%s, redo %d: index %d" % (what, i + 1, index))
        check(values() == after, "%s: the redo gave %r, not %r" % (what, values(), after))


# A preset picked in the menu, then Reset to default of the menu
node = app.createNode(GRAIN)
check(node is not None, "createNode(%s) failed" % GRAIN)
panel = node.getScriptName()
open_settings_panel(node)
presets = node.getParam("presets")
check(presets is not None and presets.getValue() == 0, "Grain has no Presets menu at 0")


def values():
    """The preset, then the size (both dimensions), irregularity and intensity of each channel."""
    v = [presets.getValue()]
    for c in CHANNELS:
        size = node.getParam(c + "Size")
        v += [round(size.getValue(0), 6), round(size.getValue(1), 6),
              round(node.getParam(c + "Irregularity").getValue(), 6),
              round(node.getParam(c + "Intensity").getValue(), 6)]
    return v


# the user's own values (from Python: not on the undo stack)
node.getParam("redSize").setValue(5.0, 0)
node.getParam("redSize").setValue(5.0, 1)
node.getParam("greenIntensity").setValue(0.9)
wait_idle()
user = values()
index0, commands0 = stack(node)
check(index0 == len(commands0), "the stack is not at its end: %r" % (stack(node),))

box = find_combobox(node, "presets")
selector = MenuSelector(box)
selector.select.emit(PRESET)
wait_idle()
picked = values()
check(picked[0] == PRESET and picked[1:] != user[1:], "the preset was not applied: %r, the user's %r" % (picked, user))
index1, commands1 = stack(node)
print("after the pick: index %d, %r" % (index1, commands1))
steps = len(commands1) - len(commands0)
check(index1 == len(commands1) and steps == 1, "the pick and the plug-in's answer are not one undo step: %r" % (stack(node),))
undo_redo("preset", panel, node, steps, values, user, picked)

NatronGuiTest.clearDialogLog()
context_menu(box, "Reset to default")
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["answer"] == "Reset to default", "the right-click menu did not reset: %r" % (log,))
reset = values()
check(reset[0] == 0 and reset != picked, "Reset to default gave %r" % (reset,))
index2, commands2 = stack(node)
print("after the reset: index %d, %r" % (index2, commands2))
steps = len(commands2) - len(commands1)
check(index2 == len(commands2) and steps == 1, "the reset and the plug-in's answer are not one undo step: %r" % (stack(node),))
undo_redo("reset", panel, node, steps, values, picked, reset)

# A connection of the Source of a Constant whose Frame Range follows its Source (From Source), in the node graph: a
# FrameRange node of frames 10 to 20 instead of one of frames 3 to 7
generator = app.createNode(GENERATOR)
ranges = []
for i, (first, last) in enumerate(((3, 7), (10, 20))):
    r = app.createNode(FRAME_RANGE)
    check(r is not None, "createNode(%s) failed" % FRAME_RANGE)
    r.connectInput(0, generator)
    r.getParam("frameRange").setValue(first, 0)
    r.getParam("frameRange").setValue(last, 1)
    r.setPosition(300 * i, 0)
    ranges.append(r)
generator.setPosition(150, -300)
constant = app.createNode(CONSTANT)
constant.setPosition(0, 300)
source = input_index(constant, "Source")
from_source = constant.getParam("frameRangeFromSource")
check(from_source is not None, "Constant has no From Source parameter")
from_source.setValue(True)
constant.connectInput(source, ranges[0])  # from Python: not on an undo stack
open_settings_panel(constant)
wait_idle()
frame_range = constant.getParam("frameRange")


def source_range():
    """The Source of the Constant, then its Frame Range."""
    return [input_name(constant, source), frame_range.getValue(0), frame_range.getValue(1)]


check(source_range() == [ranges[0].getScriptName(), 3, 7], "the Frame Range from the Source: %r" % (source_range(),))
panel_before = stack(constant)
x0, y0 = edge_point(constant, source, 0.3)
rx, ry = node_center(ranges[1])
NatronGuiTest.drag("NodeGraph", x0, y0, rx, ry)
wait_idle()
connected = source_range()
print("after the connection: %r, panel %r" % (connected, stack(constant)))
check(connected == [ranges[1].getScriptName(), 10, 20], "the connection: %r" % (connected,))
check(stack(constant) == panel_before, "the plug-in's answer to the connection is a step of the panel: %r, not %r"
      % (stack(constant), panel_before))
# a value typed in the panel: the last step of the panel is not an edit block, which the next one would merge into
red = param_field("color", "SpinBox", 0)
set_field(red, "0.5")
check(constant.getParam("color").getValue(0) == 0.5, "the typed red: %r" % (constant.getParam("color").getValue(0),))
undo_redo("connection", "app", constant, 1, source_range, [ranges[0].getScriptName(), 3, 7], connected)
