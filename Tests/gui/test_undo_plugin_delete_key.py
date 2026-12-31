# Regression test: the undo of a plug-in's edit that deleted a key of a parameter gives the key back. A key that a
# plug-in deleted (paramDeleteKey(), e.g. in its answer to a button) made no undo command, in an edit block too. In
# the viewer, the overlay of net.natron.test.OverlayDrag (Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp) sets a
# key of x at the current frame to its value plus 1 when R is pressed, and deletes the key of x at the current frame
# when D is pressed, each in an edit block. The deletion is one more undo step of the node's panel, which its undos and
# redos don't change. A key set before a render and deleted during it is deleted from the curve that the GUI shows only,
# until the render ends: the undo after it gives the key back (the node's render takes "delay" milliseconds, so that
# the viewer renders meanwhile). The key I sets a key of x, deletes it and sets it again, in one edit block: its undo
# undoes the changes in the reverse order, back to no key there, and its redo gives the last key, not the deletion.
# The key V deletes all the keys of x and of y (paramDeleteAllKeys(), as a plug-in that loads a file of keys for several
# parameters), then sets a key of x, in one edit block: its undo gives back every key of both, and the values between
# them.
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

DRAG = "net.natron.test.OverlayDrag"
require_plugin(GENERATOR)
require_plugin(DRAG)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
node = app.createNode(DRAG)
check(node is not None, "createNode(%s) failed" % DRAG)
node.connectInput(0, gen)
viewer.connectInput(0, node)
open_settings_panel(node)
fit_viewer()

x = node.getParam("x")
x.setValue(3.0)  # from Python: not on the undo stack
# the mouse over the viewer gives it the keyboard focus, and the overlay its GainFocus
cx, cy = rod_center(gen)
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
wait_idle()


def state():
    """The number of keys of x, its value at the current frame, and at frame 10."""
    return (x.getNumKeys(), x.getValue(), x.getValueAtTime(10))


def press(key):
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()


def stack():
    """The index and the commands of the undo stack of the settings panel."""
    s = NatronGuiTest.getUndoStack(node)
    return s["index"], s["commands"]


def delete_key(what, frame, key_value, during_render=False):
    """D at frame, which has a key of value key_value (also during a render): one more undo step of the panel; twice,
    its undo gives the key back and its redo deletes it again, without changing the commands of the panel."""
    v.seek(frame)
    wait_idle()
    keys = x.getNumKeys()
    index0, commands0 = stack()
    if during_render:
        start_render()
        NatronGuiTest.sendKey("Viewer1", "D")
        check_rendering(what)
        wait_idle()
    else:
        press("D")
    after = state()
    index1, commands1 = stack()
    print("%s: after D at frame %d: %r, panel %r" % (what, frame, after, (index1, commands1)))
    check(x.getNumKeys() == keys - 1, "%s: D did not delete the key at frame %d: %r" % (what, frame, after))
    check(len(commands1) == len(commands0) + 1 and index1 == index0 + 1,
          "%s: D is not one more step of the panel: %r, %r before" % (what, (index1, commands1), (index0, commands0)))
    for rnd in range(2):
        undo("Viewer1")
        print("%s, round %d, after the undo: %r, panel %r" % (what, rnd, state(), stack()))
        check(x.getNumKeys() == keys and abs(x.getValueAtTime(frame) - key_value) < 1e-9,
              "%s, round %d: the undo of the deletion of a key: %r keys, %r at frame %d, not %r"
              % (what, rnd, x.getNumKeys(), x.getValueAtTime(frame), frame, key_value))
        check(stack() == (index0, commands1), "%s, round %d, the undo: the panel %r, not %r"
              % (what, rnd, stack(), (index0, commands1)))
        redo("Viewer1")
        print("%s, round %d, after the redo: %r, panel %r" % (what, rnd, state(), stack()))
        check(state() == after, "%s, round %d: the redo of the deletion: %r, not %r" % (what, rnd, state(), after))
        check(stack() == (index1, commands1), "%s, round %d, the redo: the panel %r, not %r"
              % (what, rnd, stack(), (index1, commands1)))


def check_rendering(what):
    """Checks that the viewer still renders (the values that the overlay sets are queued)."""
    check(NatronGuiTest.isRendering(), "%s: the render has ended, increase the delay" % what)


def start_render():
    """A render (a change of the delay), once the render thread has started."""
    delay.setValue(delay.getValue() + 1)
    check(wait_until(NatronGuiTest.isRendering, 2.0, step=QtCore.QCoreApplication.processEvents),
          "no render after the delay change")
    time.sleep(0.2)  # the render thread has started (see test_overlay_drag_undo.py)


v = app.getViewer("Viewer1")
for frame in (1, 10):
    v.seek(frame)
    wait_idle()
    press("R")
print("after R at frames 1 and 10: %r" % (state(),))
check(x.getNumKeys() == 2 and x.getValueAtTime(1) == 4.0 and x.getValueAtTime(10) == 5.0, "the keys: %r" % (state(),))
delete_key("a key", 1, 4.0)
check(x.getValueAtTime(1) == 5.0, "after the deletion at frame 1: %r" % (state(),))

# a key set at frame 5 before a render, deleted during it (the plug-in sees the keys of the render's curve, which has
# the key), the undo once the render ended
v.seek(5)
wait_idle()
key5 = x.getValueAtTime(5) + 1.0
press("R")
check(x.getNumKeys() == 2 and x.getValueAtTime(5) == key5, "R at frame 5: %r" % (state(),))
delay = node.getParam("delay")
delay.setValue(1000)
wait_idle()
delete_key("a key deleted during a render", 5, key5, during_render=True)

# I at frame 5, which has no key: a key set, deleted and set again in one block (after an edit of y with T, so that the
# block doesn't merge into the previous step, which changed x)
delay.setValue(0)
wait_idle()
v.seek(5)
wait_idle()
press("T")
before = state()
keys = x.getNumKeys()
value5 = x.getValueAtTime(5)
index0, commands0 = stack()
press("I")
after = state()
index1, commands1 = stack()
print("after I at frame 5: %r, panel %r" % (after, (index1, commands1)))
check(x.getNumKeys() == keys + 1 and x.getValueAtTime(5) == value5 + 2.0, "I at frame 5: %r" % (after,))
check(len(commands1) == len(commands0) + 1 and index1 == index0 + 1,
      "I is not one more step of the panel: %r, %r before" % ((index1, commands1), (index0, commands0)))
for rnd in range(2):
    undo("Viewer1")
    print("I, round %d, after the undo: %r, panel %r" % (rnd, state(), stack()))
    check(state() == before and x.getNumKeys() == keys and x.getValueAtTime(5) == value5,
          "I, round %d: the undo gave %r, not %r" % (rnd, state(), before))
    check(stack() == (index0, commands1), "I, round %d, the undo: the panel %r" % (rnd, stack()))
    redo("Viewer1")
    print("I, round %d, after the redo: %r, panel %r" % (rnd, state(), stack()))
    check(state() == after and x.getNumKeys() == keys + 1 and x.getValueAtTime(5) == value5 + 2.0,
          "I, round %d: the redo gave %r, not %r" % (rnd, state(), after))
    check(stack() == (index1, commands1), "I, round %d, the redo: the panel %r" % (rnd, stack()))

# V at frame 7, between the keys of x at frames 5 and 10: all the keys of x and of y deleted, then a key of x set at
# frame 7, in one block (after an edit of y with T, as for I). y gets keys at frames 3 and 12 from Python (not on the
# undo stack); T changes it at frame 7.
y = node.getParam("y")
y_static = y.getValue()
y.setValueAtTime(y_static + 10.0, 3)
y.setValueAtTime(y_static + 20.0, 12)
wait_idle()
v.seek(7)
wait_idle()
press("T")


def all_keys():
    return key_frames(x), key_frames(y)


def y_state():
    return (y.getNumKeys(), y.getValue(), y.getValueAtTime(5))


keys_before = all_keys()
before = state(), y_state()
value7 = x.getValueAtTime(7)
index0, commands0 = stack()
check(len(keys_before[0]) == 2 and len(keys_before[1]) == 3, "the keys before V: %r" % (keys_before,))
press("V")
after = state(), y_state()
index1, commands1 = stack()
print("after V at frame 7: %r, panel %r" % (after, (index1, commands1)))
check(x.getNumKeys() == 1 and x.getKeyTime(0, 0)[1] == 7 and abs(x.getValueAtTime(7) - (value7 + 1.0)) < 1e-9,
      "V at frame 7: x %r" % (after,))
check(y.getNumKeys() == 0, "V at frame 7: y has the keys %r" % (key_frames(y),))
check(len(commands1) == len(commands0) + 1 and index1 == index0 + 1,
      "V is not one more step of the panel: %r, %r before" % ((index1, commands1), (index0, commands0)))
for rnd in range(2):
    undo("Viewer1")
    keys = all_keys()
    print("V, round %d, after the undo: %r, keys %r, panel %r" % (rnd, (state(), y_state()), keys, stack()))
    check(keys == keys_before and (state(), y_state()) == before and abs(x.getValueAtTime(7) - value7) < 1e-9,
          "V, round %d: the undo gave the keys %r and %r, not %r and %r"
          % (rnd, keys, (state(), y_state()), keys_before, before))
    check(stack() == (index0, commands1), "V, round %d, the undo: the panel %r" % (rnd, stack()))
    redo("Viewer1")
    print("V, round %d, after the redo: %r, panel %r" % (rnd, (state(), y_state()), stack()))
    check((state(), y_state()) == after and x.getNumKeys() == 1 and y.getNumKeys() == 0,
          "V, round %d: the redo gave %r, not %r" % (rnd, (state(), y_state()), after))
    check(stack() == (index1, commands1), "V, round %d, the redo: the panel %r" % (rnd, stack()))
