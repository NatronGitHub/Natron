# Regression test: each edit block of a plug-in (paramEditBegin()/paramEditEnd()) is its own undo step, also when it
# first changes the same parameter as the previous block. Two presses of a push button whose block changes the same
# parameters were merged into one undo step: one Undo undid both. All the changes of one block are still one step, and
# so are the blocks of one drag in a parameter interact, and those that answer the arrow keys in a parameter's field.
# The push button "increment" of net.natron.test.OverlayDrag (Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp)
# adds 1 to y then to x in one block, and the parameter interact of its parameter "pad" sets y then x in one block at
# each pen motion, and adds 1 to x when E is pressed. net.natron.test.Params sets "blockTarget" to twice
# "blockSource", in a block, at each edit of blockSource.
import NatronGuiTest
from natrontest import *

DRAG = "net.natron.test.OverlayDrag"
PARAMS = "net.natron.test.Params"
require_plugin(DRAG, PARAMS)

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode(DRAG)
check(node is not None, "createNode(%s) failed" % DRAG)
open_settings_panel(node)
wait_idle()
x = node.getParam("x")
y = node.getParam("y")


def values():
    return (x.getValue(), y.getValue())


def steps(target=node):
    """The index in the undo stack of the settings panel of target."""
    return NatronGuiTest.getUndoStack(target)["index"]


def undo_steps(expected, what):
    """Undoes, one step at a time: the values after each undo must be those of expected."""
    for i, value in enumerate(expected):
        undo(node.getScriptName())
        print("%s, after %d undos: %r" % (what, i + 1, values()))
        check(values() == value, "%s: after %d undos, x, y are %r instead of %r" % (what, i + 1, values(), value))


# two presses of a button: two steps, each with both parameters
buttons = param_widgets("increment", "QPushButton")  # Natron::Button has no Q_OBJECT
check(len(buttons) == 1, "increment: %d buttons" % len(buttons))
index0 = steps()
for i in range(2):
    mouse_click(buttons[0])
    wait_idle()
print("after two presses: %r, %d steps" % (values(), steps() - index0))
check(values() == (2.0, 2.0), "two presses of the button set x, y to %r, not (2, 2)" % (values(),))
undo_steps([(1.0, 1.0), (0.0, 0.0)], "two presses of the button")
redo(node.getScriptName())
check(values() == (1.0, 1.0), "the redo of the first press gave %r" % (values(),))
redo(node.getScriptName())
check(values() == (2.0, 2.0), "the redo of the second press gave %r" % (values(),))
undo_steps([(1.0, 1.0), (0.0, 0.0)], "after the redos")

# the parameter interact of "pad"
pads = param_widgets("pad", "QOpenGLWidget")
check(len(pads) == 1, "%d interact widgets for pad, not 1" % len(pads))
pad = pads[0]
none = QtCore.Qt.NoModifier
left = QtCore.Qt.LeftButton
right = QtCore.Qt.RightButton


def mouse(event_type, px, button, pressed):
    QtWidgets.QApplication.sendEvent(pad, QtGui.QMouseEvent(event_type, QtCore.QPointF(px, 5), button, pressed, none))


def drag_pad(start, right_button=False):
    """A drag of 5 motions of one pixel in the interact: y changes first at every other motion. With right_button, the
    right button is clicked after the second motion, then pressed again (the plug-in stops at the pen up of the click and
    starts again at the next pen down), and released last."""
    buttons_down = left
    mouse(QtCore.QEvent.MouseButtonPress, start, left, left)
    for i in range(1, 6):
        if right_button and i == 3:
            mouse(QtCore.QEvent.MouseButtonPress, start + 2, right, left | right)
            mouse(QtCore.QEvent.MouseButtonRelease, start + 2, right, left)
            mouse(QtCore.QEvent.MouseButtonPress, start + 2, right, left | right)
            buttons_down = left | right
        mouse(QtCore.QEvent.MouseMove, start + i, QtCore.Qt.NoButton, buttons_down)
    if right_button:
        mouse(QtCore.QEvent.MouseButtonRelease, start + 5, left, right)
    mouse(QtCore.QEvent.MouseButtonRelease, start + 5, right if right_button else left, QtCore.Qt.NoButton)
    wait_idle()


# two drags: two steps
drag_pad(2)
first = values()
check(first == (7.0, 2.0), "the first drag in the interact set x, y to %r, not (7, 2)" % (first,))
drag_pad(10)
check(values() == (15.0, 2.0), "the second drag in the interact set x, y to %r, not (15, 2)" % (values(),))
undo_steps([first, (0.0, 0.0)], "two drags in the parameter interact")
# the right button pressed and released during a drag doesn't cut it
drag_pad(2, right_button=True)
check(values() == (7.0, 1.0), "the drag with the right button too set x, y to %r, not (7, 1)" % (values(),))
undo_steps([(0.0, 0.0)], "a drag with the right button too in the parameter interact")


def key(event_type, repeat):
    QtWidgets.QApplication.sendEvent(pad, QtGui.QKeyEvent(event_type, QtCore.Qt.Key_E, none, "e", repeat))


# two key presses in it: two steps
for i in range(2):
    key(QtCore.QEvent.KeyPress, False)
    key(QtCore.QEvent.KeyRelease, False)
wait_idle()
check(values() == (2.0, 0.0), "two key presses in the interact set x, y to %r, not (2, 0)" % (values(),))
undo_steps([(1.0, 0.0), (0.0, 0.0)], "two key presses in the parameter interact")
close_settings_panel(node)

# the Up key pressed three times in the field of a parameter that the plug-in answers with a block: its steps merge
params = app.createNode(PARAMS)
check(params is not None, "createNode(%s) failed" % PARAMS)
open_settings_panel(params)
wait_idle()
source = params.getParam("blockSource")
target = params.getParam("blockTarget")
field = param_field("blockSource", count=1)
field.setFocus()
field.end(False)
index0 = steps(params)
field_keys(field, "Up,Up,Up")
after = (source.getValue(), target.getValue())
print("Up three times: %r, %d steps" % (after, steps(params) - index0))
check(after[0] != 0.0 and after[1] == 2.0 * after[0], "Up three times set %r" % (after,))
check(steps(params) == index0 + 1, "Up three times made %d steps, not 1" % (steps(params) - index0))
undo(params.getScriptName())
check((source.getValue(), target.getValue()) == (0.0, 0.0), "the undo of Up three times gave %r, not (0, 0)"
      % ((source.getValue(), target.getValue()),))
