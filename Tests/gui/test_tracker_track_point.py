# Tracking a point with the Tracker (#2316): with the Add Track button of the Tracker's viewer toolbar on, a click
# in the viewer adds a track there (one undo step: Ctrl+Z removes it, redo adds it back), and the Track Next key (C)
# tracks the selected track to the next frame, where it follows the image. The image is a checkerboard that a
# Transform moves by (12, 7) pixels from frame 1 to frame 2, and the track is on a corner of its squares.
import NatronGuiTest
from natrontest import *

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
TRANSFORM = "net.sf.openfx.TransformPlugin"
require_plugin(CHECKERBOARD, *TRACKER_PLUGINS)  # TRANSFORM is one of TRACKER_PLUGINS

MOTION = (12.0, 7.0)
# a corner of the 64x64 squares, which are centred on the format (1920x1080): x = 960 - 11 * 64, y = 540 - 4 * 64
CORNER = (256.0, 284.0)
app.getProjectParam("frameRange").set(1, 10)
viewer = viewer_node(app)
v = app.getViewer("Viewer1")
v.setFrameRange(1, 10)
checker = app.createNode(CHECKERBOARD)
move = app.createNode(TRANSFORM)
move.connectInput(0, checker)
translate = move.getParam("translate")
for dim in range(2):
    translate.setValueAtTime(0.0, 1, dim)
    translate.setValueAtTime(MOTION[dim], 2, dim)
tracker = app.createNode("fr.inria.built-in.Tracker")
tracker.connectInput(0, move)
viewer.connectInput(0, tracker)
v.seek(1)
# the viewer toolbar of the Tracker is shown with its settings panel
open_settings_panel(tracker)
fit_viewer()
# the click is at a whole screen pixel: within two screen pixels of the corner, 2.5 / zoom canvas units (more on a
# smaller screen, e.g. xvfb on CI, where the fitted zoom is lower)
TOL = max(1.0, 2.5 / app.getViewer("Viewer1").getZoom())
context = tracker.getTrackerContext()


def tracks():
    return context.getAllTracks()


check(tracks() == [], "a new Tracker has %d tracks" % len(tracks()))

# without a track, and so without its magnified view, the keys that nudge the selected tracks do nothing (an assertion
# failed)
for key in ("Up", "Down", "Left", "Right"):
    NatronGuiTest.sendKey("Viewer1", key)
wait_idle()

# Add Track, then a click on the corner
click_widget("addTrack")
wait_idle()
NatronGuiTest.penEvent("Viewer1", "move", CORNER[0], CORNER[1], "none")
NatronGuiTest.penEvent("Viewer1", "press", CORNER[0], CORNER[1], "left")
NatronGuiTest.penEvent("Viewer1", "release", CORNER[0], CORNER[1], "left")
wait_idle()
check(len(tracks()) == 1, "a click with Add Track on made %d tracks" % len(tracks()))
track = tracks()[0]
centerParam = track.getParam("centerPoint")
check_close(centerParam.getValue(0), CORNER[0], TOL, "the new track's centre x")
check_close(centerParam.getValue(1), CORNER[1], TOL, "the new track's centre y")
start = (centerParam.getValue(0), centerParam.getValue(1))
click_widget("addTrack")  # off, so that the next clicks select instead of adding
wait_idle()

# the track is one undo step
undo("Viewer1")
check(len(tracks()) == 0, "undo of the new track left %d tracks" % len(tracks()))
redo("Viewer1")
check(len(tracks()) == 1, "redo of the new track made %d tracks" % len(tracks()))
track = tracks()[0]
centerParam = track.getParam("centerPoint")
name = track.getScriptName()

# select it (a click on its centre) and track the next frame with C
NatronGuiTest.penEvent("Viewer1", "press", CORNER[0], CORNER[1], "left")
NatronGuiTest.penEvent("Viewer1", "release", CORNER[0], CORNER[1], "left")
wait_idle()
selected = [t.getScriptName() for t in context.getSelectedTracks()]
check(selected == [name], "the click on the track selected %r" % selected)
NatronGuiTest.sendKey("Viewer1", "C")
done = wait_until(lambda: centerParam.getKeyIndex(2, 0) >= 0 and not context.isTracking(), 30,
                  step=lambda: app.waitForRenders(1))
check(done, "Track Next (C) did not track frame 2")
check(v.getCurrentFrame() == 2, "after Track Next, the viewer is at frame %d, not 2" % v.getCurrentFrame())
got = (centerParam.getValueAtTime(2, 0), centerParam.getValueAtTime(2, 1))
print("track at frame 2: %r" % (got,))
# the track follows the image: it moves by the motion of the image (within the precision of the tracker), from where
# the click put it
check_close(got[0] - start[0], MOTION[0], 1.0, "the tracked motion x at frame 2")
check_close(got[1] - start[1], MOTION[1], 1.0, "the tracked motion y at frame 2")
check_close(centerParam.getValueAtTime(1, 0), start[0], 1e-3, "the track's centre x at frame 1 after the tracking")
check_close(centerParam.getValueAtTime(1, 1), start[1], 1e-3, "the track's centre y at frame 1 after the tracking")
