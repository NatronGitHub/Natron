# Functional test of the viewer timeline (#2316, https://github.com/NatronGitHub/Natron/issues/2316): a click
# on the timeline sets the current frame and a drag scrubs it; a Ctrl+click (Cmd+click on macOS) sets the
# nearest bound of the playback range, which a Ctrl+drag moves; Alt+I and Alt+O in the viewer set the
# playback in and out points at the current frame; the frames that the viewer rendered are drawn on the
# cached-frames line, which Cache > Clear Playback Cache empties. The timeline edits are not undoable.
import NatronGuiTest
from natrontest import *

TL = "TimeLine"  # the timeline of Viewer1: x is a frame, y a widget y

require_plugin(GENERATOR)
viewer_node(app)
viewer = app.getViewer("Viewer1")
_, _, _, height = NatronGuiTest.getWidgetPosition(TL, 0, 0)
y = height / 2.0
first, last = viewer.getFrameRange()
print("playback range %d-%d" % (first, last))
check(last - first >= 40, "the default playback range %d-%d is too short for this test" % (first, last))

# a click sets the current frame, a drag scrubs it
click(TL, first + 11, y)
wait_idle()
check(app.timelineGetTime() == first + 11, "a click at %d made the current frame %d" % (first + 11, app.timelineGetTime()))
check(viewer.getCurrentFrame() == first + 11, "the viewer is at frame %d" % viewer.getCurrentFrame())
NatronGuiTest.drag(TL, first + 11, y, first + 30, y, steps=19)
wait_idle()
check(app.timelineGetTime() == first + 30, "a drag to %d made the current frame %d" % (first + 30, app.timelineGetTime()))

# Ctrl+click moves the nearest bound of the playback range
click(TL, first + 10, y, modifiers="Ctrl")
wait_idle()
check(tuple(viewer.getFrameRange()) == (first + 10, last), "a Ctrl+click at %d made the playback range %r" % (first + 10, viewer.getFrameRange()))
click(TL, last - 10, y, modifiers="Ctrl")
wait_idle()
check(tuple(viewer.getFrameRange()) == (first + 10, last - 10), "a Ctrl+click at %d made the playback range %r" % (last - 10, viewer.getFrameRange()))
NatronGuiTest.drag(TL, last - 10, y, last - 20, y, steps=10, modifiers="Ctrl")
wait_idle()
check(tuple(viewer.getFrameRange()) == (first + 10, last - 20), "a Ctrl+drag of the out point made the playback range %r" % (viewer.getFrameRange(),))
check(app.timelineGetTime() == first + 30, "the Ctrl+clicks changed the current frame to %d" % app.timelineGetTime())

# Alt+I and Alt+O in the viewer: the in and out points at the current frame
click(TL, first + 15, y)
NatronGuiTest.sendKey("Viewer1", "Alt+I")
click(TL, first + 25, y)
NatronGuiTest.sendKey("Viewer1", "Alt+O")
wait_idle()
check(tuple(viewer.getFrameRange()) == (first + 15, first + 25), "Alt+I at %d and Alt+O at %d made the playback range %r"
      % (first + 15, first + 25, viewer.getFrameRange()))

# the cached-frames line: the frames that the viewer rendered
gen = app.createNode(GENERATOR)
app.getNode("Viewer1").connectInput(0, gen)
wait_idle()
for f in (first + 16, first + 17, first + 18):
    click(TL, f, y)
    wait_idle()
check(wait_until(lambda: set((first + 16, first + 17, first + 18)) <= set(NatronGuiTest.getTimelineCachedFrames()), 10),
      "the rendered frames are not on the cached-frames line: %r" % NatronGuiTest.getTimelineCachedFrames())

QtWidgets = qt_modules()[2]
windows = [w for w in QtWidgets.QApplication.topLevelWidgets() if isinstance(w, QtWidgets.QMainWindow)]
check(windows, "no main window")
menu_bar = windows[0].menuBar()


def find_action(actions, text):
    for a in actions:
        if a.text().replace("&", "") == text:
            return a
        if a.menu() is not None:
            found = find_action(a.menu().actions(), text)
            if found is not None:
                return found
    return None


clear = find_action(menu_bar.actions(), "Clear Playback Cache")
check(clear is not None, "no Clear Playback Cache in the menus")
clear.trigger()
check(wait_until(lambda: not NatronGuiTest.getTimelineCachedFrames(), 10),
      "Clear Playback Cache left frames on the cached-frames line: %r" % NatronGuiTest.getTimelineCachedFrames())
