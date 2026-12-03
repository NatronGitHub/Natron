# Regression test for #839: the edits of one overlay drag are one undo step, and two drags are two.
# The overlay of net.natron.test.OverlayDrag (Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp) sets its
# parameters y then x in one edit block at each pen motion, as the Transform overlay sets all its parameters,
# but y changes only at every other motion. The first changed parameter of a block makes a new undo command,
# which was merged into the previous one only by a check that depends on heap layout (#1445): the second
# motion of a drag, where y changes first, could start a new undo step, and the next drag could be merged
# into the previous one.
# #1955: while the viewer renders, the values that the drag sets are queued until the render ends. The node's
# render takes "delay" milliseconds here, so that the viewer renders during the drags. On the main thread,
# getValueAtTime() returned the value from before the queue (a static value, or a key missing from the GUI
# curve), so the undo command of each motion read a stale old value: mergeWith() logged a warning at each
# motion (a qDebug(), compiled in Debug builds only, as on CI), and an undo during the render compared with it
# and left the dragged value. A key that an undo removed during the render came back when the render ended.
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

# the overlay of a node is shown while its settings panel is open: select it and press Return
open_settings_panel(node)
fit_viewer()

x = node.getParam("x")
y = node.getParam("y")
delay = node.getParam("delay")
cx, cy = rod_center(gen)


def values():
    return (x.getValue(), y.getValue())


def values_at(frame):
    return (x.getValueAtTime(frame), y.getValueAtTime(frame))


def check_merge_log(what):
    """Checks that no mergeWith warning was logged since the last clearMessageLog()."""
    warnings = [m for m in NatronGuiTest.getMessageLog() if "mergeWith" in m]
    check(not warnings, "%s logged %d mergeWith warnings, e.g. %r" % (what, len(warnings), warnings[:1]))
    NatronGuiTest.clearMessageLog()


def check_rendering(what):
    """Checks that the viewer still renders (the values set by the drag are queued)."""
    check(NatronGuiTest.isRendering(), "%s: the render has ended, increase the delay" % what)


def start_render(what):
    """Starts a render (a change of the delay) and waits until the node renders, so that the next sets are queued."""
    delay.setValue(delay.getValue() + 1)
    check(wait_until(NatronGuiTest.isRendering, 2.0, step=QtCore.QCoreApplication.processEvents),
          "%s: no render after the delay change" % what)
    # isRendering() is also true while the render is only queued: the node is marked as rendering once the render
    # thread has started, well within 0.2 s of the 1 s render
    time.sleep(0.2)


check(values() == (0.0, 0.0), "initial x, y: %r" % (values(),))
delay.setValue(50)
wait_idle()
NatronGuiTest.clearMessageLog()

NatronGuiTest.drag("Viewer1", cx, cy, cx + 200, cy, steps=10)
wait_idle()
first = values()
print("after the first drag: %r" % (first,))
check_close(first[0], cx + 200, 10.0, "x after the first drag")
check(first[1] > 0, "y after the first drag: %r" % (first[1],))

NatronGuiTest.drag("Viewer1", cx + 200, cy, cx + 300, cy, steps=10)
wait_idle()
second = values()
print("after the second drag: %r" % (second,))
check_close(second[0], cx + 300, 10.0, "x after the second drag")
check_merge_log("the drags")

# one Undo per drag
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
wait_idle()
print("after one undo: %r" % (values(),))
check(values() == first, "after one undo, x, y are %r instead of %r (the values after the first drag)" % (values(), first))
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
wait_idle()
print("after two undos: %r" % (values(),))
check(values() == (0.0, 0.0), "after two undos, x, y are %r instead of (0, 0)" % (values(),))

# A long render, so that the checks below run before it ends.
delay.setValue(1000)
wait_idle()
frame = app.timelineGetTime()

# Static: during the render, getValueAtTime() returns the dragged value, and an undo before the render ends
# restores the value before the drag.
NatronGuiTest.drag("Viewer1", cx, cy, cx + 200, cy, steps=10)
check_rendering("static drag")
during = values_at(frame)
print("static, during the render: %r" % (during,))
check_close(during[0], cx + 200, 10.0, "static x at the current frame during the render")
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
check_rendering("static undo")
wait_idle()
print("static, after the undo during the render: %r" % (values(),))
check(values() == (0.0, 0.0), "after the undo during the render, x, y are %r instead of (0, 0)" % (values(),))
check_merge_log("the static drag")

# Animated, on a key: during the render, getValueAtTime() returns the dragged key (the GUI curve has it), and
# an undo before the render ends restores the key.
for param in (x, y):
    param.setValueAtTime(0.0, frame)
    param.setValueAtTime(0.0, frame + 29)
wait_idle()
NatronGuiTest.drag("Viewer1", cx, cy, cx + 200, cy, steps=10)
check_rendering("animated drag on a key")
during = values_at(frame)
print("animated, on a key, during the render: %r" % (during,))
check_close(during[0], cx + 200, 10.0, "animated x on the key during the render")
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
check_rendering("animated undo on a key")
wait_idle()
print("animated, on a key, after the undo during the render: %r" % (values_at(frame),))
check(values_at(frame) == (0.0, 0.0), "after the undo during the render, the keys are %r instead of (0, 0)" % (values_at(frame),))
check_merge_log("the animated drag on a key")

# Animated, between the keys: the drag adds a key at the current frame, which the timeline marks at once
# (once per parameter, whatever the number of motions), and which an undo before the render ends removes for
# good, with its marks.
app.timelineSetTime(frame + 10)
wait_idle()
marks = sorted(NatronGuiTest.getTimelineKeyframes())
print("timeline keyframe marks before the drag between the keys: %r" % (marks,))
check(marks.count(frame + 10) == 0, "a keyframe mark at frame %d before the drag: %r" % (frame + 10, marks))
# a render before the pen down, so that the first motion, which adds the key, is queued too
start_render("drag between the keys")
NatronGuiTest.drag("Viewer1", cx, cy, cx + 200, cy, steps=10)
check_rendering("animated drag between the keys")
during = values_at(frame + 10)
print("animated, between the keys, during the render: %r" % (during,))
check_close(during[0], cx + 200, 10.0, "animated x between the keys during the render")
during_marks = sorted(NatronGuiTest.getTimelineKeyframes())
check(during_marks == sorted(marks + [frame + 10, frame + 10]),
      "the timeline keyframe marks during the render are %r instead of %r and two at %d" % (during_marks, marks, frame + 10))
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
check_rendering("animated undo between the keys")
wait_idle()
keys = (x.getNumKeys(), y.getNumKeys())
print("animated, between the keys, after the undo during the render: %r, keys %r" % (values_at(frame + 10), keys))
check(keys == (2, 2), "after the undo during the render, x and y have %r keys instead of 2" % (keys,))
check(values_at(frame + 10) == (0.0, 0.0), "after the undo during the render, x, y are %r instead of (0, 0)" % (values_at(frame + 10),))
after_marks = sorted(NatronGuiTest.getTimelineKeyframes())
check(after_marks == marks, "after the undo during the render, the timeline keyframe marks are %r instead of %r" % (after_marks, marks))
check_merge_log("the animated drag between the keys")

def param_field(name):
    """The value field (spinbox) of a one-dimensional parameter in the settings panel."""
    widgets = QtWidgets.QApplication.allWidgets()
    rows = [w for w in widgets if w.property("paramName") == name]  # the widgets of the parameter in its panel row
    fields = [w for w in widgets if isinstance(w, QtWidgets.QLineEdit) and "SpinBox" in w.metaObject().className()
              and any(r is w or r.isAncestorOf(w) for r in rows)]
    check(len(fields) == 1, "%d %s fields in the settings panel" % (len(fields), name))
    return fields[0]


def type_value(name, value):
    """Types a value in the field of a parameter and presses Return, as the user does (one undo step)."""
    field = param_field(name)
    field.setText(str(value))
    check(QtCore.QMetaObject.invokeMethod(field, "returnPressed"), "returnPressed() failed")
    QtCore.QCoreApplication.processEvents()


def undo():
    """Undoes one step of the panel's undo history."""
    NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
    wait_idle()


def redo():
    """Redoes one step of the panel's undo history."""
    NatronGuiTest.sendKey("Viewer1", "Ctrl+Shift+Z")
    wait_idle()


# Animated, typed in the panel three times at a frame without a key during a render: the first change adds a
# key and the others modify it, as outside a render, so that the timeline has one mark for it. The undo of the
# others sets the key back to the first value, and the undo of the first removes it, with its mark. Each change
# used to add a key as the internal curve saw it, and a mark (at frame 0), of which the undo removed one; the undo
# of a modified key removed it, and the undo of an added key set a key at frame 0.
app.timelineSetTime(frame + 20)
wait_idle()
marks = sorted(NatronGuiTest.getTimelineKeyframes())
start_render("panel edits")
for value in (100, 200, 300):
    type_value("x", value)
check_rendering("panel edits")
check(x.getValueAtTime(frame + 20) == 300.0, "x typed in the panel during the render: %r" % (x.getValueAtTime(frame + 20),))
during_marks = sorted(NatronGuiTest.getTimelineKeyframes())
check(during_marks == sorted(marks + [frame + 20]),
      "the timeline keyframe marks during the render are %r instead of %r and one at %d" % (during_marks, marks, frame + 20))
wait_idle()
undo()  # the second and third changes (one undo step)
step_marks = sorted(NatronGuiTest.getTimelineKeyframes())
print("panel edits: after one undo, x has %d keys, x = %r, the timeline marks are %r"
      % (x.getNumKeys(), x.getValueAtTime(frame + 20), step_marks))
check(x.getNumKeys() == 3, "after one undo of the panel edits, x has %d keys instead of 3" % x.getNumKeys())
check(x.getValueAtTime(frame + 20) == 100.0, "after one undo of the panel edits, x is %r instead of 100" % (x.getValueAtTime(frame + 20),))
check(step_marks == sorted(marks + [frame + 20]),
      "after one undo of the panel edits, the timeline keyframe marks are %r instead of %r and one at %d" % (step_marks, marks, frame + 20))
undo()  # the first change
after_marks = sorted(NatronGuiTest.getTimelineKeyframes())
print("panel edits: after two undos, x has %d keys, the timeline marks are %r" % (x.getNumKeys(), after_marks))
check(x.getNumKeys() == 2, "after two undos of the panel edits, x has %d keys instead of 2" % x.getNumKeys())
check(x.getKeyIndex(0) == -1, "after two undos of the panel edits, x has a key at frame 0")
check(x.getValueAtTime(frame + 20) == 0.0, "after two undos of the panel edits, x is %r instead of 0" % (x.getValueAtTime(frame + 20),))
check(after_marks == marks, "after two undos of the panel edits, the timeline keyframe marks are %r instead of %r" % (after_marks, marks))

# Static, during a render: a key set, then a typed value, modifies that key; the removal of the only key, then a
# typed value, leaves the parameter static with that value. The queued value was keyed (or not) as the internal
# curve, which gets the key or the removal only when the render ends, saw it.
y.removeAnimation()
wait_idle()
check(y.getNumKeys() == 0, "y has %d keys instead of 0" % y.getNumKeys())
start_render("key, then typed value")
y.setValueAtTime(y.getValue(), frame + 20)  # as Set Key: a key at the value shown
type_value("y", 9)
check_rendering("key, then typed value")
wait_idle()
print("after a key and a typed value: y has %d keys, y = %r" % (y.getNumKeys(), y.getValueAtTime(frame + 20)))
check(y.getNumKeys() == 1, "after a key and a typed value, y has %d keys instead of 1" % y.getNumKeys())
check(y.getValueAtTime(frame + 20) == 9.0, "after a key and a typed value, y is %r instead of 9" % (y.getValueAtTime(frame + 20),))
start_render("removal of the only key")
y.deleteValueAtTime(frame + 20)
type_value("y", 7)
check_rendering("removal of the only key")
wait_idle()
print("after the removal of the only key and a typed value: y has %d keys, y = %r" % (y.getNumKeys(), y.getValue()))
check(y.getNumKeys() == 0, "after the removal of the only key and a typed value, y has %d keys instead of 0" % y.getNumKeys())
check(y.getValue() == 7.0, "after the removal of the only key and a typed value, y is %r instead of 7" % (y.getValue(),))

# Outside a render: the undo of a value typed on a key sets the key's old value back, and redo sets the typed
# value again, at the frame of the key also when the timeline is at another frame. The undo removed the key, and
# the redo set the value at the current frame.
delay.setValue(0)
wait_idle()
app.timelineSetTime(frame)
wait_idle()
check(x.getValueAtTime(frame) == 0.0 and x.getKeyIndex(frame) != -1, "x has no key 0 at frame %d" % frame)
outside_marks = sorted(NatronGuiTest.getTimelineKeyframes())
type_value("x", 50)
wait_idle()
check(x.getValueAtTime(frame) == 50.0, "x typed on its key: %r" % (x.getValueAtTime(frame),))
app.timelineSetTime(frame + 5)
wait_idle()
undo()
print("after the undo of a value typed on a key: x has %d keys, x = %r" % (x.getNumKeys(), x.getValueAtTime(frame)))
check(x.getNumKeys() == 2 and x.getKeyIndex(frame) != -1, "after the undo of a value typed on a key, x has lost its key")
check(x.getValueAtTime(frame) == 0.0, "after the undo of a value typed on a key, x is %r instead of 0" % (x.getValueAtTime(frame),))
check(sorted(NatronGuiTest.getTimelineKeyframes()) == outside_marks,
      "after the undo of a value typed on a key, the timeline keyframe marks are %r instead of %r"
      % (sorted(NatronGuiTest.getTimelineKeyframes()), outside_marks))
redo()
check(x.getValueAtTime(frame) == 50.0, "after the redo of a value typed on a key, x is %r instead of 50" % (x.getValueAtTime(frame),))
check(x.getNumKeys() == 2 and x.getKeyIndex(frame + 5) == -1, "after the redo at another frame, x has %d keys" % x.getNumKeys())
check(sorted(NatronGuiTest.getTimelineKeyframes()) == outside_marks,
      "after the redo of a value typed on a key, the timeline keyframe marks are %r instead of %r (one per key)"
      % (sorted(NatronGuiTest.getTimelineKeyframes()), outside_marks))

# Outside a render, the values typed on two keys are two undo steps, each of which sets its own key back. They
# were merged into one.
app.timelineSetTime(frame + 29)
wait_idle()
type_value("x", 70)
app.timelineSetTime(frame)
wait_idle()
type_value("x", 60)
wait_idle()
check(values_at(frame)[0] == 60.0 and x.getValueAtTime(frame + 29) == 70.0,
      "x typed on two keys: %r, %r" % (x.getValueAtTime(frame), x.getValueAtTime(frame + 29)))
undo()
print("after one undo of the values typed on two keys: %r, %r" % (x.getValueAtTime(frame), x.getValueAtTime(frame + 29)))
check(x.getValueAtTime(frame) == 50.0 and x.getValueAtTime(frame + 29) == 70.0,
      "after one undo of the values typed on two keys, x is %r, %r instead of 50, 70"
      % (x.getValueAtTime(frame), x.getValueAtTime(frame + 29)))
undo()
check(x.getValueAtTime(frame) == 50.0 and x.getValueAtTime(frame + 29) == 0.0,
      "after two undos of the values typed on two keys, x is %r, %r instead of 50, 0"
      % (x.getValueAtTime(frame), x.getValueAtTime(frame + 29)))
check(x.getNumKeys() == 2, "after the undos of the values typed on two keys, x has %d keys instead of 2" % x.getNumKeys())
