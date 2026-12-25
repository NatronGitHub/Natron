# Functional test of the viewer timeline, next to test_timeline.py (#2316,
# https://github.com/NatronGitHub/Natron/issues/2316):
# - the playback range follows the frame range of the project until the user sets it on the timeline; then it keeps
#   its own, also in the project saved and opened again, where it still doesn't follow the project's;
# - a right-button drag zooms the timeline on the frames dragged over, a right click (no drag) on the frame range of
#   the project, the wheel zooms around the frame under the pointer, and a middle-button drag pans: the frames under
#   the pointer stay under it. None of these changes the current frame or the playback range.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

TL = "TimeLine"  # the timeline of Viewer1: x is a frame, y a widget y

viewer_node(app)
viewer = app.getViewer("Viewer1")
frame_range = app.getProjectParam("frameRange")
_, _, width, height = NatronGuiTest.getWidgetPosition(TL, 0, 0)
y = height / 2.0


def x_of(frame, tl=TL):
    return NatronGuiTest.getWidgetPosition(tl, frame, 0)[0]


def frame_at(x, tl=TL):
    """The frame at the widget x of the timeline, from two frames' positions (the mapping is affine)."""
    x0, x1 = x_of(0, tl), x_of(100, tl)
    return (x - x0) * 100.0 / (x1 - x0)


def range_of(v):
    return tuple(v.getFrameRange())


# the playback range follows the project frame range while the user didn't set it
frame_range.set(1, 50)
wait_idle()
check(range_of(viewer) == (1, 50), "the playback range is %r after the project range became 1-50" % (range_of(viewer),))
frame_range.set(5, 80)
wait_idle()
check(range_of(viewer) == (5, 80), "the playback range is %r after the project range became 5-80" % (range_of(viewer),))

# zoom and pan: they change neither the current frame nor the playback range
click(TL, 20, y)
wait_idle()
check(app.timelineGetTime() == 20, "the current frame is %d" % app.timelineGetTime())


def check_unchanged(what):
    check(app.timelineGetTime() == 20, "%s changed the current frame to %d" % (what, app.timelineGetTime()))
    check(range_of(viewer) == (5, 80), "%s changed the playback range to %r" % (what, range_of(viewer)))


# a right drag from 30 to 40: 30 is at the left of the timeline, 40 at its right
NatronGuiTest.drag(TL, 30, y, 40, y, steps=10, button="right")
wait_idle()
check(abs(x_of(30)) <= 2 and abs(x_of(40) - width) <= 2,
      "after a right drag from 30 to 40, 30 is at x %g and 40 at %g (width %d)" % (x_of(30), x_of(40), width))
check_unchanged("a right drag")
# a right click: the frame range of the project, without margins
click(TL, 35, y, button="right")
wait_idle()
check(abs(x_of(5)) <= 2 and abs(x_of(80) - width) <= 2,
      "after a right click, 5 is at x %g and 80 at %g (width %d)" % (x_of(5), x_of(80), width))
check_unchanged("a right click")
# the wheel zooms in around the pointer: the frame under it stays there, and fewer frames are shown
x50 = x_of(50)
span = frame_at(width) - frame_at(0)
NatronGuiTest.wheelEvent(TL, 50, y, 240)
wait_idle()
check(abs(x_of(50) - x50) <= 2, "the wheel zoom moved frame 50 from x %g to %g" % (x50, x_of(50)))
check(frame_at(width) - frame_at(0) < span * 0.9, "the wheel did not zoom in: %g frames shown, %g before"
      % (frame_at(width) - frame_at(0), span))
check_unchanged("the wheel")
# a middle drag pans: the frame under the pointer follows it
x40 = x_of(40)
dx = x_of(45) - x40
# one move: drag() would convert each of its steps from frames with the mapping panned by the steps before it
NatronGuiTest.penEvent(TL, "press", 40, y, "middle")
NatronGuiTest.penEvent(TL, "move", 45, y, "middle")
NatronGuiTest.penEvent(TL, "release", 45, y, "middle")
wait_idle()
check(abs(x_of(40) - (x40 + dx)) <= 2,
      "a middle drag of %g pixels moved frame 40 from x %g to %g" % (dx, x40, x_of(40)))
check_unchanged("a middle drag")

# a Ctrl+click sets the playback range: the project range no longer changes it
click(TL, 10, y, modifiers="Ctrl")
wait_idle()
check(range_of(viewer) == (10, 80), "a Ctrl+click at 10 made the playback range %r" % (range_of(viewer),))
frame_range.set(1, 100)
wait_idle()
check(range_of(viewer) == (10, 80), "the playback range set on the timeline followed the project range: %r"
      % (range_of(viewer),))

# saved and opened again: the playback range set by the user, which doesn't follow the project range either
root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-timeline-range-"))
try:
    path = os.path.join(root, "range.ntp")
    app.createNode(DOT)  # a project that isn't empty: it opens in a new window
    check(app.saveProjectAs(path), "saveProjectAs(%s) failed" % path)
    copy = os.path.join(root, "copy.ntp")  # a project that is open is not opened again
    shutil.copy(path, copy)
    instances = natron.getNumInstances()
    opened = app.loadProject(copy)
    wait_idle()
    check(opened is not None and natron.getNumInstances() == instances + 1, "the project did not open in a new window")
    v2 = natron.getGuiInstance(natron.getNumInstances() - 1).getViewer("Viewer1")
    check(v2 is not None, "the opened project has no Viewer1")
    check(range_of(v2) == (10, 80), "the opened project's playback range is %r" % (range_of(v2),))
    opened.getProjectParam("frameRange").set(1, 60)
    wait_idle()
    check(range_of(v2) == (10, 80), "in the opened project, the playback range followed the project range: %r"
          % (range_of(v2),))
finally:
    shutil.rmtree(root, ignore_errors=True)
