# Viewer frame stepping and playback (#2316): the Left/Right keys step one frame, Ctrl+Left/Right go to the first and
# last frames, Shift+Left/Right step by the frame increment of the viewer, Ctrl+Shift+Left/Right go to the previous
# and next keyframes of the nodes whose settings panel is open, a frame typed in the current frame field is shown,
# the player buttons step too, Alt+I/Alt+O set the playback in and out points at the current frame, L, J and K
# play forward, backward and stop, looping at the in and out points, and the playback mode button sets Bounce,
# which turns back there; after Previous Keyframe during a playback (which restarts it), the current frame follows the
# playback, and K stops it; a parameter change during a playback does not hold it on one frame, and K still stops it;
# J during a playback still plays backward if a parameter changes at once; a node deleted during a playback does not
# stop it; after a colour change during a playback then K at once, the viewer shows the new colour.
# At each frame, the viewer displays the image of that frame: a constant whose grey value is animated (keyframes 0, 0.3
# and 0.9 at frames 1, 4 and 10).
# NatronGuiTest: timeout 300 (about 55 s in a Release build on the Linux CI; a Debug build takes about twice that)
import time

import NatronEngine
import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
require_plugin(CONSTANT)

FIRST, LAST = 1, 10
app.getProjectParam("frameRange").set(FIRST, LAST)
viewer = viewer_node(app)
v = app.getViewer("Viewer1")
v.setFrameRange(FIRST, LAST)
const = app.createNode(CONSTANT)
color = const.getParam("color")
for frame in (1, 4, 10):
    value = 0.1 * (frame - 1)
    for dim in range(3):
        color.setValueAtTime(value, frame, dim)
color.setValue(1.0, 3)
viewer.connectInput(0, const)
# the keyframes of the nodes whose settings panel is open are the ones of the timeline
open_settings_panel(const)
v.seek(FIRST)
fit_viewer()
x, y = rod_center(const)


def check_frame(expected, what):
    wait_idle()
    frame = v.getCurrentFrame()
    check(frame == expected, "%s: at frame %d, expected %d" % (what, frame, expected))
    r, g, b, a = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)
    check_close(r, srgb8(color.getValueAtTime(expected, 0)), 3, "%s: the displayed grey at frame %d" % (what, expected))


check_frame(FIRST, "start")
NatronGuiTest.sendKey("Viewer1", "Right")
check_frame(2, "Right")
NatronGuiTest.sendKey("Viewer1", "Right")
check_frame(3, "Right twice")
NatronGuiTest.sendKey("Viewer1", "Left")
check_frame(2, "Left")
NatronGuiTest.sendKey("Viewer1", "Ctrl+Right")
check_frame(LAST, "Ctrl+Right (last frame)")
NatronGuiTest.sendKey("Viewer1", "Ctrl+Left")
check_frame(FIRST, "Ctrl+Left (first frame)")

# the increment field, then Shift+Right/Left
type_in_field("viewerFrameIncrement", "3")
NatronGuiTest.sendKey("Viewer1", "Shift+Right")
check_frame(4, "Shift+Right with an increment of 3")
NatronGuiTest.sendKey("Viewer1", "Shift+Right")
check_frame(7, "Shift+Right twice")
NatronGuiTest.sendKey("Viewer1", "Shift+Left")
check_frame(4, "Shift+Left")

# keyframes: 1, 4, 10
NatronGuiTest.sendKey("Viewer1", "Ctrl+Shift+Right")
check_frame(10, "Ctrl+Shift+Right (next keyframe) from frame 4")
NatronGuiTest.sendKey("Viewer1", "Ctrl+Shift+Left")
check_frame(4, "Ctrl+Shift+Left (previous keyframe) from frame 10")
NatronGuiTest.sendKey("Viewer1", "Ctrl+Shift+Left")
check_frame(1, "Ctrl+Shift+Left from frame 4")

# the current frame field
type_in_field("viewerCurrentFrame", "6")
check_frame(6, "6 typed in the current frame field")

# the player buttons
click_widget("viewerNextFrame")
check_frame(7, "the next frame button")
click_widget("viewerPreviousFrame")
check_frame(6, "the previous frame button")
click_widget("viewerLastFrame")
check_frame(LAST, "the last frame button")
click_widget("viewerFirstFrame")
check_frame(FIRST, "the first frame button")
click_widget("viewerNextKeyFrame")
check_frame(4, "the next keyframe button")
click_widget("viewerPreviousKeyFrame")
check_frame(1, "the previous keyframe button")

# Alt+I / Alt+O: the playback range
v.seek(3)
NatronGuiTest.sendKey("Viewer1", "Alt+I")
v.seek(8)
NatronGuiTest.sendKey("Viewer1", "Alt+O")
wait_idle()
check(tuple(v.getFrameRange()) == (3, 8),
      "Alt+I at frame 3 and Alt+O at frame 8: playback range %r" % (v.getFrameRange(),))
NatronGuiTest.sendKey("Viewer1", "Ctrl+Left")
check_frame(3, "Ctrl+Left goes to the playback in point")


# the displayed grey of each frame, all different (0.1 more at each frame)
GREYS = dict((frame, srgb8(color.getValueAtTime(frame, 0))) for frame in range(FIRST, LAST + 1))


def displayed_frame():
    """The frame whose grey the viewer displays, or None."""
    r = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)[0]
    frames = [frame for frame, grey in GREYS.items() if abs(grey - r) <= 3]
    return frames[0] if len(frames) == 1 else None


def play(key, expected, what):
    """Starts the playback with key, checks that it displays the frames expected after the current one, one by one,
    that the current frame is the displayed one at each step, and that K stops it there."""
    start = v.getCurrentFrame()
    check(displayed_frame() == start, "%s: frame %d displays the grey of frame %r" % (what, start, displayed_frame()))
    seen = [start]  # the current frames
    shown = [start]  # the displayed frames
    mismatches = []

    def stepped():
        frame = v.getCurrentFrame()
        displayed = displayed_frame()
        if frame != seen[-1]:
            seen.append(frame)
            if displayed != frame:
                mismatches.append((frame, displayed))
        if displayed is not None and displayed != shown[-1]:
            shown.append(displayed)
        return len(seen) > len(expected) and len(shown) > len(expected)

    NatronGuiTest.sendKey("Viewer1", key)
    try:
        # at 2 frames per second, the poll (every 0.05 s) sees each frame
        ok = wait_until(stepped, 20, step=lambda: NatronGuiTest.waitIdle(0.05, 0.0))
    finally:
        NatronGuiTest.sendKey("Viewer1", "K")
    print("%s: current frames %r, displayed frames %r" % (what, seen, shown))
    check(ok, "%s: the playback did not show %d frames after frame %d: %r, %r" % (what, len(expected), start, seen,
                                                                                  shown))
    check(shown[1:] == expected, "%s: the playback displayed the frames %r after frame %d, not %r"
          % (what, shown[1:], start, expected))
    check(seen[1:] == expected, "%s: the current frame went through %r after frame %d, not %r"
          % (what, seen[1:], start, expected))
    check(not mismatches, "%s: (current frame, displayed frame) differ during the playback: %r" % (what, mismatches))
    # stopped: the frame does not change any more, and it is the one displayed when K was pressed
    check(NatronGuiTest.waitIdle(10), "%s: the playback did not stop with K" % what)
    stopped = v.getCurrentFrame()
    NatronGuiTest.waitIdle(1.0, 0.8)
    check(v.getCurrentFrame() == stopped, "%s: frame %d after K, then %d" % (what, stopped, v.getCurrentFrame()))
    check(stopped == shown[-1], "%s: K stopped at frame %d, not at the frame displayed, %d"
          % (what, stopped, shown[-1]))
    check(displayed_frame() == stopped, "%s: frame %d after K displays the grey of frame %r"
          % (what, stopped, displayed_frame()))
    return start, stopped


# a low frame rate, so that the playback shows each frame long enough to be seen: the fps field is editable once its
# check box is checked
click_widget("viewerFpsEdit")
check(find_widget("viewerFpsEdit").isChecked() and find_widget("viewerFps").isEnabled(),
      "a click on the fps check box did not make the fps field editable")
type_in_field("viewerFps", "2")
fps_text = find_widget("viewerFps").text()
check(fps_text in ("2", "2.0"), "the fps field shows %r, not 2" % fps_text)
v.seek(5)
wait_idle()
start, stopped = play("L", [6, 7, 8], "L (play forward)")
print("L: frame %d -> %d" % (start, stopped))
v.seek(5)
wait_idle()
# backward, it loops from the in point (3) to the out point (8)
start, stopped = play("J", [4, 3, 8], "J (play backward)")
print("J: frame %d -> %d" % (start, stopped))

# the playback mode button: Bounce turns back at the out point, a forward playback from the in point goes on forward,
# and a backward one from the out point goes on backward
PlaybackMode = NatronEngine.Natron.PlaybackModeEnum
check(v.getPlaybackMode() == PlaybackMode.ePlaybackModeLoop, "the playback mode is %s, not Loop" % v.getPlaybackMode())
click_widget("viewerPlaybackMode")
wait_idle()
check(v.getPlaybackMode() == PlaybackMode.ePlaybackModeBounce,
      "the playback mode button set %s, not Bounce" % v.getPlaybackMode())
v.seek(6)
wait_idle()
play("L", [7, 8, 7], "L in Bounce mode, from frame 6")
v.seek(3)
wait_idle()
play("L", [4, 5, 6], "L in Bounce mode, from the in point")
v.seek(8)
wait_idle()
play("J", [7, 6, 5], "J in Bounce mode, from the out point")


def loop_frames(start, count):
    """The frames a forward playback in Loop mode shows after start, in the playback range 3 to 8."""
    frames = []
    frame = start
    for _ in range(count):
        frame = 3 if frame >= 8 else frame + 1
        frames.append(frame)
    return frames


def stop_and_check(what):
    """K, then the playback is stopped on the displayed frame."""
    NatronGuiTest.sendKey("Viewer1", "K")
    check(NatronGuiTest.waitIdle(10), "%s: K did not stop the playback" % what)
    stopped = v.getCurrentFrame()
    NatronGuiTest.waitIdle(1.0, 0.8)
    check(v.getCurrentFrame() == stopped, "%s: frame %d after K, then %d" % (what, stopped, v.getCurrentFrame()))
    check(displayed_frame() == stopped, "%s: frame %d after K displays the grey of frame %r"
          % (what, stopped, displayed_frame()))


# Previous Keyframe (Ctrl+Shift+Left) during a playback moves the current frame to the keyframe at frame 4, and
# restarts the playback there: the current frame follows it, and K stops it
v.setPlaybackMode(PlaybackMode.ePlaybackModeLoop)
v.seek(5)
wait_idle()
NatronGuiTest.sendKey("Viewer1", "L")
try:
    check(wait_until(lambda: displayed_frame() == 6, 5, step=lambda: NatronGuiTest.waitIdle(0.05, 0.0)),
          "the playback from frame 5 did not display frame 6")
    NatronGuiTest.sendKey("Viewer1", "Ctrl+Shift+Left")
    check(v.getCurrentFrame() == 4, "Previous Keyframe during a playback: frame %d, not 4" % v.getCurrentFrame())
    # 7, 8, 3, then 4 again, at 2 fps
    moved = wait_until(lambda: v.getCurrentFrame() != 4 and v.getCurrentFrame() == displayed_frame(), 6,
                       step=lambda: NatronGuiTest.waitIdle(0.05, 0.0))
    print("after Previous Keyframe during a playback: frame %d, displayed %r"
          % (v.getCurrentFrame(), displayed_frame()))
finally:
    stop_and_check("Previous Keyframe during a playback")
check(moved, "after Previous Keyframe during a playback, the current frame stayed at 4")

# a parameter changed during a playback (here the alpha of the constant, not animated, which leaves the displayed grey)
# restarts it: it goes on with the next frame at the same pace, so that a change every 0.7 s at 2 fps does not hold it
# on one frame, and K then stops it
v.seek(3)
wait_idle()
shown = [displayed_frame()]
alpha = 1.0
NatronGuiTest.sendKey("Viewer1", "L")
try:
    t0 = time.monotonic()
    next_edit = t0 + 0.7
    while time.monotonic() - t0 < 4.0:
        NatronGuiTest.waitIdle(0.05, 0.0)
        if time.monotonic() >= next_edit:
            alpha = 0.99 if alpha == 1.0 else 1.0
            color.setValue(alpha, 3)
            next_edit += 0.7
        displayed = displayed_frame()
        if displayed is not None and displayed != shown[-1]:
            shown.append(displayed)
finally:
    print("a parameter change every 0.7 s: displayed frames %r" % (shown,))
    stop_and_check("a parameter change every 0.7 s")
check(len(shown) >= 6 and shown[1:] == loop_frames(3, len(shown) - 1),
      "a parameter change every 0.7 s: the playback displayed the frames %r, not one by one from frame 3" % (shown,))
color.setValue(1.0, 3)


def backward_steps(frames):
    """True if each frame is the one before the previous one, in the playback range 3 to 8 (8 after 3)."""
    return all(b == (8 if a <= 3 else a - 1) for a, b in zip(frames, frames[1:]))


# J during a forward playback, with a parameter change right after it: the playback goes backward (the start that J
# queued renders the change, a restart must not replace it)
v.seek(3)
wait_idle()
NatronGuiTest.sendKey("Viewer1", "L")
try:
    check(wait_until(lambda: displayed_frame() == 5, 5, step=lambda: NatronGuiTest.waitIdle(0.05, 0.0)),
          "the playback from frame 3 did not display frame 5")
    NatronGuiTest.sendKey("Viewer1", "J")
    color.setValue(0.99, 3)
    shown = [displayed_frame()]

    def three_more():
        displayed = displayed_frame()
        if displayed is not None and displayed != shown[-1]:
            shown.append(displayed)
        return len(shown) > 3

    wait_until(three_more, 5, step=lambda: NatronGuiTest.waitIdle(0.05, 0.0))
    print("J and a parameter change during a forward playback: displayed frames %r" % (shown,))
finally:
    stop_and_check("J and a parameter change during a forward playback")
color.setValue(1.0, 3)
check(len(shown) > 3 and backward_steps(shown), "J and a parameter change during a forward playback: the playback "
      "displayed the frames %r, not backward" % (shown,))

# a node deleted during a playback (here one connected to another input of the viewer) does not stop it
other = app.createNode(CONSTANT)
viewer.connectInput(1, other)
v.setAInput(0)  # the input connected last is shown as A
wait_idle()
v.seek(3)
wait_idle()
NatronGuiTest.sendKey("Viewer1", "L")
try:
    check(wait_until(lambda: displayed_frame() == 4, 5, step=lambda: NatronGuiTest.waitIdle(0.05, 0.0)),
          "the playback from frame 3 did not display frame 4")
    # as the user does: select it and press Backspace in the node graph (an undoable deletion)
    app.selectNode(other, True)
    NatronGuiTest.sendKey("NodeGraph", "Backspace")
    went_on = wait_until(lambda: displayed_frame() == 6, 3, step=lambda: NatronGuiTest.waitIdle(0.05, 0.0))
    print("a node deleted during a playback: frame %d, displayed %r" % (v.getCurrentFrame(), displayed_frame()))
finally:
    stop_and_check("a node deleted during a playback")
check(went_on, "the playback stopped when a node was deleted")

# a colour changed during a playback, then K at once (a user's reaction time): the viewer shows the new colour (here
# on a second, not animated, constant shown as A)
fixed = app.createNode(CONSTANT)
fixed_color = fixed.getParam("color")
fixed_color.set(0.2, 0.2, 0.2, 1.0)
viewer.disconnectInput(0)
check(viewer.connectInput(0, fixed), "the second constant could not be connected to the viewer")
v.setAInput(0)
for value in (0.6, 0.3, 0.7, 0.4):
    v.seek(3)
    wait_idle()
    NatronGuiTest.sendKey("Viewer1", "L")
    try:
        check(wait_until(lambda: v.getCurrentFrame() == 5, 5, step=lambda: NatronGuiTest.waitIdle(0.05, 0.0)),
              "a colour change then K: the playback from frame 3 did not reach frame 5")
        fixed_color.set(value, value, value, 1.0)
        NatronGuiTest.waitIdle(0.1, 0.0)
    finally:
        NatronGuiTest.sendKey("Viewer1", "K")
    check(NatronGuiTest.waitIdle(10), "a colour change then K: the playback did not stop")
    shown_red = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)[0]
    print("a colour change to %g then K: displayed %d" % (value, shown_red))
    check_close(shown_red, srgb8(value), 3, "a colour change to %g then K: the displayed grey" % value)
