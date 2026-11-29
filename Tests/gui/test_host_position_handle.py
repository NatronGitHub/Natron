# Regression test for #2115 and #2118: the position handle that Natron draws for a 2D parameter (Gui/HostOverlay.cpp,
# used when the plug-in sets kOfxParamPropUseHostOverlayHandle) keys an animated position, its drag is one undo step,
# and the point ends at the release point; the undo of a drag on a keyframe restores that keyframe.
# #2115: the handle set the static value only, which the animation curve hides, made no undo command, and set the
# point at the previous pen event, so that a one-step drag moved nothing.
# #2118: the undo command read the old value at frame 0 instead of the frame of the drag, and undo set it back at the
# current frame instead of the frame of the drag.
# net.natron.test.HostOverlayHandle (Tests/OfxTestPlugin/NatronTestPluginHostOverlayHandle.cpp) asks for the host's
# handle on its Double2D parameters of type XYAbsolute and NormalisedXYAbsolute; its own overlay draws nothing, so a
# drag can only move Natron's handle.
import NatronGuiTest
from natrontest import *

HANDLE = "net.natron.test.HostOverlayHandle"
require_plugin(GENERATOR)
require_plugin(HANDLE)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
node = app.createNode(HANDLE)
check(node is not None, "createNode(%s) failed" % HANDLE)
node.connectInput(0, gen)
viewer.connectInput(0, node)

# the overlay of a node is shown while its settings panel is open: select it and press Return
open_settings_panel(node)
fit_viewer()

xy = node.getParam("xyAbsolute")
# the other handle stays at (0, 0), the bottom-left corner of the image, away from the drags below
other = node.getParam("normalisedXYAbsolute")
other_start = (other.getValue(0), other.getValue(1))
cx, cy = rod_center(gen)
TOL = 5.0  # pixel rounding of the pen events; a drag step is 20 or more


def value_at(frame):
    return (xy.getValueAtTime(frame, 0), xy.getValueAtTime(frame, 1))


def key_times():
    """The key times of both dimensions."""
    return tuple([xy.getKeyTime(i, d)[1] for i in range(xy.getNumKeys(d))] for d in (0, 1))


def check_keys(expected, what):
    check(key_times() == (expected, expected), "keys %s: %r, expected %r in both dimensions" % (what, key_times(), expected))


def check_point(value, expected, what):
    check_close(value[0], expected[0], TOL, what + " x")
    check_close(value[1], expected[1], TOL, what + " y")


# not animated, a drag with a single motion event, which is the release point
xy.setValue(cx, 0)
xy.setValue(cy, 1)
wait_idle()
NatronGuiTest.drag("Viewer1", cx, cy, cx + 100, cy + 50, steps=1)
wait_idle()
print("static value after a one-step drag: %r" % (value_at(1),))
check_point(value_at(1), (cx + 100, cy + 50), "static value after a one-step drag")
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
wait_idle()
check_point(value_at(1), (cx, cy), "static value after undo")

# a horizontal drag between two keys keys both dimensions, as the overlay of a plug-in does, also y, whose value
# doesn't change: its keys have the same value, which the pen gives back exactly
xy.setValueAtTime(cx - 200, 1, 0)
xy.setValueAtTime(cy, 1, 1)
xy.setValueAtTime(cx + 200, 30, 0)
xy.setValueAtTime(cy, 30, 1)
app.timelineSetTime(15)
wait_idle()
start = value_at(15)
NatronGuiTest.drag("Viewer1", start[0], start[1], start[0] + 200, start[1], steps=10)
wait_idle()
print("frame 15 after a horizontal drag: %r, keys %r" % (value_at(15), key_times()))
check_keys([1.0, 15.0, 30.0], "after a horizontal drag at frame 15")
check_point(value_at(15), (start[0] + 200, start[1]), "frame 15 after a horizontal drag")
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
wait_idle()
check_keys([1.0, 30.0], "after undo of the horizontal drag")

# animated: keys at frames 1 and 30
xy.setValueAtTime(cx - 200, 1, 0)
xy.setValueAtTime(cy - 100, 1, 1)
xy.setValueAtTime(cx + 200, 30, 0)
xy.setValueAtTime(cy + 100, 30, 1)

# between the keys, a drag adds a key at the current frame, at the release point
app.timelineSetTime(15)
wait_idle()
start = value_at(15)
NatronGuiTest.drag("Viewer1", start[0], start[1], start[0] + 200, start[1] - 150, steps=10)
wait_idle()
print("frame 15 after the drag: %r, keys %r" % (value_at(15), key_times()))
check_keys([1.0, 15.0, 30.0], "after the drag at frame 15")
check_point(value_at(15), (start[0] + 200, start[1] - 150), "frame 15 after the drag")
check_point(value_at(30), (cx + 200, cy + 100), "key at frame 30 after the drag at frame 15")

# one undo removes the key
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
wait_idle()
print("frame 15 after undo: %r, keys %r" % (value_at(15), key_times()))
check_keys([1.0, 30.0], "after undo")
check_point(value_at(15), start, "frame 15 after undo")

# on a key, a drag moves the key. The target y is the value at frame 0 (that of the key at frame 1) on purpose: the
# undo command compared the new value with the value at frame 0, and did not set an equal one (#2118).
app.timelineSetTime(30)
wait_idle()
NatronGuiTest.drag("Viewer1", cx + 200, cy + 100, cx + 300, cy - 100, steps=10)
wait_idle()
print("frame 30 after the drag: %r, keys %r" % (value_at(30), key_times()))
check_keys([1.0, 30.0], "after the drag at frame 30")
check_point(value_at(30), (cx + 300, cy - 100), "key at frame 30 after the drag")

# undo at another frame restores the key at frame 30 and adds no key at the current frame (#2118)
app.timelineSetTime(20)
wait_idle()
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
wait_idle()
print("frame 30 after undo at frame 20: %r, keys %r" % (value_at(30), key_times()))
check_keys([1.0, 30.0], "after undo at frame 20")
check_point(value_at(30), (cx + 200, cy + 100), "key at frame 30 after undo at frame 20")

# redo, still at frame 20, moves the key at frame 30 again and adds no key at frame 20
NatronGuiTest.sendKey("Viewer1", "Ctrl+Shift+Z")
wait_idle()
print("frame 30 after redo at frame 20: %r, keys %r" % (value_at(30), key_times()))
check_keys([1.0, 30.0], "after redo at frame 20")
check_point(value_at(30), (cx + 300, cy - 100), "key at frame 30 after redo at frame 20")

check((other.getValue(0), other.getValue(1)) == other_start,
      "normalisedXYAbsolute moved: %r" % ((other.getValue(0), other.getValue(1)),))
