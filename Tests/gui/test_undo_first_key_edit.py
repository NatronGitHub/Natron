# Regression test: the undo of a plug-in's edit that set the first key of a parameter gives back the value before it.
# The undo of such an edit (MultipleKnobEditsUndoCommand) removed the key, and the removal of the only key of a curve
# keeps the value of the curve as the static value: the parameter kept the new value, not animated. In the viewer, the
# overlay of net.natron.test.OverlayDrag (Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp) sets a key of x, at the
# current frame, to its value plus 1, in an edit block when R is pressed. Its undo gives back the static value of x,
# its redo the key. A second key, at another frame, is another undo step: its undo removes that key only, and the next
# undo the first one, which gives back the static value. While the viewer renders, the edits are made on the curve
# that the GUI shows (#1955): a key set and undone during a render, and a key set before a render and undone during
# it, which the render's curve still has (the undo set the old value back as a key there), give back the static value
# too (the node's render takes "delay" milliseconds, so that the viewer renders while the key is set or undone). The
# key Q sets x as a static value, then its first key, in one edit block: undone during a render, the static value
# before the block is set back as the static value, as the curve that the GUI shows has no key any more, while the
# render's curve still has one.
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


check(state() == (0, 3.0, 3.0), "initial x: %r" % (state(),))
v = app.getViewer("Viewer1")
v.seek(1)
wait_idle()
press("R")
print("after R: %r" % (state(),))
check(state() == (1, 4.0, 4.0), "R did not set the first key of x: %r" % (state(),))
for rnd in range(2):
    undo("Viewer1")
    print("round %d, after the undo: %r" % (rnd, state()))
    check(state() == (0, 3.0, 3.0), "the undo of the first key: %r, not (0, 3, 3)" % (state(),))
    redo("Viewer1")
    print("round %d, after the redo: %r" % (rnd, state()))
    check(state() == (1, 4.0, 4.0), "the redo of the first key: %r, not (1, 4, 4)" % (state(),))

# a second key, at frame 10
v.seek(10)
wait_idle()
press("R")
print("after R at frame 10: %r" % (state(),))
check(state() == (2, 5.0, 5.0) and x.getValueAtTime(1) == 4.0, "R did not set a second key: %r" % (state(),))
# the second edit block of x, at another frame, is its own undo step (it merged into the first one, and one undo
# removed both keys): its undo removes the key at frame 10, the next one the first key, which gives back the value
# before both
undo("Viewer1")
print("after its undo: %r" % (state(),))
check(state() == (1, 4.0, 4.0), "the undo of the second key: %r, not (1, 4, 4)" % (state(),))
undo("Viewer1")
print("after the undo of the first key: %r" % (state(),))
check(state() == (0, 3.0, 3.0), "the undo of the two keys: %r, not (0, 3, 3)" % (state(),))
redo("Viewer1")
redo("Viewer1")
print("after their redo: %r" % (state(),))
check(state() == (2, 5.0, 5.0) and x.getValueAtTime(1) == 4.0, "the redo of the two keys: %r" % (state(),))

# during a render


def check_rendering(what):
    """Checks that the viewer still renders (the values that the overlay sets are queued)."""
    check(NatronGuiTest.isRendering(), "%s: the render has ended, increase the delay" % what)


def start_render():
    """A render (a change of the delay), once the render thread has started."""
    delay.setValue(delay.getValue() + 1)
    check(wait_until(NatronGuiTest.isRendering, 2.0, step=QtCore.QCoreApplication.processEvents),
          "no render after the delay change")
    time.sleep(0.2)  # the render thread has started (see test_overlay_drag_undo.py)


undo("Viewer1")
undo("Viewer1")
check(state() == (0, 3.0, 3.0), "before the render: %r" % (state(),))
v.seek(1)
delay = node.getParam("delay")
delay.setValue(1000)
wait_idle()
# the first key and its undo, both during a render: both are queued
start_render()
NatronGuiTest.sendKey("Viewer1", "R")
check_rendering("R")
print("after R during the render: %r" % (state(),))
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
check_rendering("the undo")
wait_idle()
print("after its undo during the render, once the render ended: %r" % (state(),))
check(state() == (0, 3.0, 3.0), "the undo of the first key during a render: %r, not (0, 3, 3)" % (state(),))
# the first key before a render, its undo during the render: the undo removes it from the GUI's curve only, while the
# curve of the render still has it
press("R")
check(state() == (1, 4.0, 4.0), "R before the render: %r" % (state(),))
start_render()
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
check_rendering("the undo")
wait_idle()
print("after the undo during the render of a key set before it, once the render ended: %r" % (state(),))
check(state() == (0, 3.0, 3.0), "the undo during a render of a first key set before it: %r, not (0, 3, 3)" % (state(),))
# a static value then the first key in one edit block (Q) before a render, undone during it: the undo of the key
# leaves the GUI's curve without keys, then the undo of the static value sets back the value before the block as the
# static value, not as a key of the render's curve, which still has the key
press("Q")
print("after Q: %r" % (state(),))
check(state() == (1, 5.0, 5.0), "Q before the render: %r, not (1, 5, 5)" % (state(),))
start_render()
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
check_rendering("the undo of Q")
wait_idle()
print("after the undo of Q during the render, once the render ended: %r" % (state(),))
check(state() == (0, 3.0, 3.0), "the undo during a render of a static value and a first key: %r, not (0, 3, 3)" % (state(),))
