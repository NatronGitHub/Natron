# Regression test for #1445: two edit blocks that change different parameters are two undo steps, whatever
# the order of the parameters in memory. In the viewer, the overlay of net.natron.test.OverlayDrag
# (Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp) adds 1 to x when E is pressed and to y when T is pressed,
# each in its own edit block, outside any drag. MultipleKnobEditsUndoCommand::mergeWith() merged the second block
# into the first one when the second parameter came after the first one in its walk, so that one of the two orders
# below was a single undo step. Two presses of the same key are two undo steps too, and a held key, with its repeats, is
# one, also when another key is released, or a modifier key pressed and released, while it is held.
# During a playback, just after a parameter change (which leaves an overlay redraw pending), the overlay still traps E,
# and K, which it does not trap, still reaches the viewer and stops the playback (#2435): the status of that redraw was
# returned as the one of the key action, so the viewer took K as trapped by the overlay.
import NatronGuiTest
from natrontest import *

DRAG = "net.natron.test.OverlayDrag"
require_plugin(GENERATOR, DRAG)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
node = app.createNode(DRAG)
check(node is not None, "createNode(%s) failed" % DRAG)
node.connectInput(0, gen)
viewer.connectInput(0, node)

# the overlay of a node is shown while its settings panel is open: select it and press Return
open_settings_panel(node)
fit_viewer()

x = node.getParam("x")
y = node.getParam("y")
# the mouse over the viewer gives it the keyboard focus, and the overlay its GainFocus, before which an OpenFX
# interact gets no key action
cx, cy = rod_center(gen)
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
wait_idle()


def values():
    return (x.getValue(), y.getValue())


def press(key):
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()


check(values() == (0.0, 0.0), "initial x, y: %r" % (values(),))

# x then y, then y then x: one undo step per key press in both orders
for keys, after_first in (("ET", (1.0, 0.0)), ("TE", (0.0, 1.0))):
    for key in keys:
        press(key)
    print("after %s: %r" % (" then ".join(keys), values()))
    check(values() == (1.0, 1.0), "after %s, x, y are %r instead of (1, 1)" % (" then ".join(keys), values()))
    undo("Viewer1")
    print("after one undo: %r" % (values(),))
    check(values() == after_first,
          "after %s and one undo, x, y are %r instead of %r: the two edits were one undo step"
          % (" then ".join(keys), values(), after_first))
    undo("Viewer1")
    print("after two undos: %r" % (values(),))
    check(values() == (0.0, 0.0), "after %s and two undos, x, y are %r instead of (0, 0)" % (" then ".join(keys), values()))

# the same parameter twice: one undo step per key press
press("E")
press("E")
print("after E then E: %r" % (values(),))
check(values() == (2.0, 0.0), "after E then E, x, y are %r instead of (2, 0)" % (values(),))
undo("Viewer1")
print("after one undo: %r" % (values(),))
check(values() == (1.0, 0.0),
      "after E then E and one undo, x, y are %r instead of (1, 0): the two edits of x were one undo step"
      % (values(),))
undo("Viewer1")
check(values() == (0.0, 0.0), "after E then E and two undos, x, y are %r instead of (0, 0)" % (values(),))

# a held key: one undo step for the key down and its repeats (X11 and Wayland send each repeat as an auto-repeat
# release and press pair)
QtCore, QtGui, QtWidgets = qt_modules()
press("E")
viewers = find_widgets(lambda w: w.metaObject().className().split("::")[-1] == "ViewerTab")
check(len(viewers) == 1, "%d ViewerTab widgets" % len(viewers))


def key(action, name, modifiers=QtCore.Qt.NoModifier):
    """A key event in the viewer: action is "down", "repeat" or "up"."""
    text = name.lower() if len(name) == 1 else ""
    events = {"down": ((QtCore.QEvent.KeyPress, False),),
              "repeat": ((QtCore.QEvent.KeyRelease, True), (QtCore.QEvent.KeyPress, True)),
              "up": ((QtCore.QEvent.KeyRelease, False),)}
    for event_type, repeat in events[action]:
        QtWidgets.QApplication.sendEvent(
            viewers[0], QtGui.QKeyEvent(event_type, getattr(QtCore.Qt, "Key_" + name), modifiers, text, repeat))


key("down", "E")
key("repeat", "E")
key("repeat", "E")
key("up", "E")
wait_idle()
print("after E, then E held for two repeats: %r" % (values(),))
check(values() == (4.0, 0.0), "after E, then E held for two repeats, x, y are %r instead of (4, 0)" % (values(),))
undo("Viewer1")
print("after one undo: %r" % (values(),))
check(values() == (1.0, 0.0), "after E held for two repeats and one undo, x, y are %r instead of (1, 0)" % (values(),))
undo("Viewer1")
check(values() == (0.0, 0.0), "after the undo of the first E, x, y are %r instead of (0, 0)" % (values(),))

# Shift pressed and released while E is held: still one undo step
key("down", "E")
key("down", "Shift", QtCore.Qt.ShiftModifier)
key("repeat", "E")
key("up", "Shift")
key("repeat", "E")
key("repeat", "E")
key("up", "E")
wait_idle()
print("after E held for three repeats, with Shift pressed and released: %r" % (values(),))
check(values() == (4.0, 0.0), "after E held for three repeats, with Shift, x, y are %r instead of (4, 0)" % (values(),))
undo("Viewer1")
check(values() == (0.0, 0.0), "after E held, with Shift pressed and released, and one undo, x, y are %r instead of "
      "(0, 0)" % (values(),))

# T pressed while E is held, then E released while T is held: one undo step for each key
key("down", "E")
key("repeat", "E")
key("down", "T")
key("up", "E")
key("repeat", "T")
key("repeat", "T")
key("up", "T")
wait_idle()
print("after E held, then T held, E released first: %r" % (values(),))
check(values() == (2.0, 3.0), "after E held, then T held, x, y are %r instead of (2, 3)" % (values(),))
undo("Viewer1")
print("after one undo: %r" % (values(),))
check(values() == (2.0, 0.0), "after E held, then T held, and one undo, x, y are %r instead of (2, 0)" % (values(),))
undo("Viewer1")
check(values() == (0.0, 0.0), "after E held, then T held, and two undos, x, y are %r instead of (0, 0)" % (values(),))

# during a playback, just after a parameter change: E is trapped by the overlay, and K stops the playback
app.getProjectParam("frameRange").set(1, 1000)
v = app.getViewer("Viewer1")
v.setFrameRange(1, 1000)
v.seek(1)
wait_idle()
x0 = x.getValue()
NatronGuiTest.sendKey("Viewer1", "L")
try:
    check_playback_runs(app, "L")
    y.setValue(y.getValue() + 1.0)
    NatronGuiTest.waitIdle(0.25, 0.0)
    NatronGuiTest.sendKey("Viewer1", "E")
    NatronGuiTest.waitIdle(0.1, 0.0)
    check_playback_runs(app, "E during a playback")
finally:
    NatronGuiTest.sendKey("Viewer1", "K")
check_playback_stopped(app, "a parameter change during a playback, then K")
print("E during a playback, after a parameter change: x %r -> %r" % (x0, x.getValue()))
check(x.getValue() == x0 + 1.0, "E during a playback, after a parameter change: x is %r instead of %r"
      % (x.getValue(), x0 + 1.0))
