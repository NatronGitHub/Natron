# A frame that is still rendering when the viewer goes on to another one, already in the viewer cache and so displayed
# at once, must not replace it when it finishes: the viewer would show another frame than the current one until the next
# render. It may be displayed only as long as nothing newer is (feedback, while the newer frame renders too).
# A render that failed must not change what happens to the next ones, nor clear the viewer once a newer frame is
# displayed.
# Pull request: https://github.com/NatronGitHub/Natron/pull/3419
# The render waits in net.natron.test.GatedRender (Tests/OfxTestPlugin/NatronTestPluginGatedRender.cpp) until
# "GatedRender.go" is set, and fails if "GatedRender.fail" was set when it started; its image is 0.5, which a Grade
# multiplies by a value of its own for each frame.
import time

import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
GATED = "net.natron.test.GatedRender"
GRADE = "net.sf.openfx.GradePlugin"
for plugin in (CONSTANT, GATED, GRADE):
    require_plugin(plugin)

FIRST, LAST = 1, 10
app.getProjectParam("frameRange").set(FIRST, LAST)
viewer = viewer_node(app)
v = app.getViewer("Viewer1")
const = app.createNode(CONSTANT)
gated = app.createNode(GATED)
grade = app.createNode(GRADE)
color = const.getParam("color")  # animated, so that the image of each frame is rendered
multiply = grade.getParam("multiply")
for c in range(3):
    for frame in (FIRST, LAST):
        color.setValueAtTime(0.1 * frame, frame, c)
        multiply.setValueAtTime(0.2 * frame, frame, c)
check(gated.connectInput(0, const) and grade.connectInput(0, gated), "the nodes are not connected")
set_test_plugin_counter("GatedRender.go", 1)
set_test_plugin_counter("GatedRender.fail", 0)
v.seek(3)
viewer.disconnectInput(0)
check(viewer.connectInput(0, grade), "the viewer is not connected")
fit_viewer()
wait_idle()
x, y = rod_center(const)
GREYS = {f: srgb8(0.5 * multiply.getValueAtTime(f, 0)) for f in range(FIRST, LAST + 1)}


def displayed_frame():
    """The frame whose grey the viewer shows, or None."""
    red = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)[0]
    frames = [f for f, grey in GREYS.items() if abs(grey - red) <= 3]
    return frames[0] if len(frames) == 1 else None


def wait_for(condition, what):
    """Process the events until condition() is true, for 8 s at most (GatedRender gives up after 10 s)."""
    deadline = time.monotonic() + 8
    while not condition() and time.monotonic() < deadline:
        NatronGuiTest.waitIdle(0.01, 0.0)
    check(condition(), what)


def seek_in_render(frame):
    """Go to frame, which is not in the cache, and wait until it renders (its render then waits)."""
    set_test_plugin_counter("GatedRender.go", 0)
    set_test_plugin_counter("GatedRender.inRender", 0)
    v.seek(frame)
    wait_for(lambda: test_plugin_counter("GatedRender.inRender") == 1, "frame %d is not rendering" % frame)


def end_render(expected, what):
    """Let the renders finish: the viewer must show the frame expected."""
    set_test_plugin_counter("GatedRender.go", 1)
    wait_idle()
    shown = displayed_frame()
    print("%s: the current frame is %d, the viewer shows %r" % (what, v.getCurrentFrame(), shown))
    current = v.getCurrentFrame()
    check(current == expected and shown == expected,
          "%s: the current frame is %d, the viewer shows %r, expected %d" % (what, current, shown, expected))


check(displayed_frame() == 3, "frame 3 is not displayed")
v.seek(4)
wait_idle()
check(displayed_frame() == 4, "frame 4 is not displayed")
# frame 5 renders, then frame 3, in the cache: displayed at once, while frame 5 still renders, it stays
seek_in_render(5)
v.seek(3)
wait_for(lambda: displayed_frame() == 3, "frame 3, in the cache, is not displayed while frame 5 renders")
check(test_plugin_counter("GatedRender.go") == 0, "frame 5 did not wait")
end_render(3, "a cached frame during the render of another one")
# frame 6 renders, then frame 7, not in the cache: displayed last
seek_in_render(6)
v.seek(7)
end_render(7, "a frame during the render of another one")
# a frame that was not displayed is, once it is the current one
v.seek(5)
end_render(5, "back to the frame that finished late")


def seek_in_failing_render(frame):
    """seek_in_render(), for a render that fails when it ends."""
    set_test_plugin_counter("GatedRender.fail", 1)
    seek_in_render(frame)
    set_test_plugin_counter("GatedRender.fail", 0)


# frame 8 fails: the viewer is cleared
seek_in_failing_render(8)
set_test_plugin_counter("GatedRender.go", 1)
wait_idle()
check(displayed_frame() is None, "the viewer still shows frame %r after the failure of frame 8" % displayed_frame())
# then frame 9 renders during a seek to another frame: this render, the oldest one, is not aborted, and its image is in
# the cache (the failed render was still taken for the oldest one)
seek_in_render(9)
v.seek(3)
end_render(3, "a cached frame during the render of another one, after a failure")
renders = test_plugin_counter("GatedRender.gateRenders")
v.seek(9)
end_render(9, "back to the frame rendered after a failure")
check(test_plugin_counter("GatedRender.gateRenders") == renders, "frame 9 renders again: its render was aborted")
# frame 8 renders, then frame 3, displayed from the cache: the failure of frame 8 doesn't clear it
seek_in_failing_render(8)
v.seek(3)
wait_for(lambda: displayed_frame() == 3, "frame 3, in the cache, is not displayed while frame 8 renders")
end_render(3, "a cached frame, then the failure of another one")
# the same when frame 8 fails after frame 7 was requested, but before it is displayed: this script doesn't serve the
# events in between. The time only lets frame 8 fail: too short, this is the case above
seek_in_failing_render(8)
v.seek(7)
set_test_plugin_counter("GatedRender.go", 1)
time.sleep(0.5)
end_render(7, "a cached frame, requested before the failure of another one")
check(test_plugin_counter("GatedRender.waitTimeout") == 0, "a render waited for more than 10 s")
