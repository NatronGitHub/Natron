# The undo of the edits of tracks (test_tracker_edits_undo.py) with a tracking, which makes no undo step. The undo and
# the redo of an edit leave the frames that were tracked after it as they are, also those that the edit had changed:
# clear the animation of a track, track it again, and Ctrl+Z doesn't replace the new keyframes by the old ones, nor does
# the redo clear them, even if they are the same. An edit, an undo or a redo of a track that is being tracked stops the
# tracking, which writes the keyframes at the same time, also from a script; the edit of another track doesn't. Also
# here: an edit of several tracks is one undo step, an edit made before the deletion of its track can be undone after
# the undo of the deletion, and a button triggered by a script in an undo group is a part of the step of the group.
# NatronGuiTest: timeout 300 (30 s on a 4-core Linux host under Xvfb, Debug -O1)
import faulthandler

import NatronGuiTest
from natrontest import *

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
require_plugin(CHECKERBOARD, *TRACKER_PLUGINS)

CORNER = (256.0, 284.0)  # a corner of the squares of the checkerboard, which doesn't move
FRAMES = 3000  # more than a tracking has the time to track during this test
app.getProjectParam("frameRange").set(1, FRAMES)
viewer = viewer_node(app)
v = app.getViewer("Viewer1")
v.setFrameRange(1, FRAMES)
checker = app.createNode(CHECKERBOARD)
tracker = app.createNode("fr.inria.built-in.Tracker")
tracker.connectInput(0, checker)
viewer.connectInput(0, tracker)
v.seek(1)
open_settings_panel(tracker)
give_viewer_room()
fit_viewer()
name = tracker.getScriptName()
context = tracker.getTrackerContext()
track = context.createTrack()
center = track.getParam("centerPoint")
center.set(*CORNER)
wait_idle()


def state():
    """The states of the tracks, and the selection."""
    ret = {t.getScriptName(): track_state(t) for t in context.getAllTracks()}
    ret["selection"] = sorted(t.getScriptName() for t in context.getSelectedTracks())
    return ret


def select_all():
    tracker.getParam("selectAllMenuAction").trigger()
    wait_idle()


def frames(param=center):
    return [int(t) for t, _ in key_frames(param)]


def track_range(first, last, start=None):
    """Tracks from frame first to frame last, from the position start; not an undo step."""
    index = undo_index(name)
    v.seek(first)
    wait_idle()
    if start:
        center.setValueAtTime(start[0], first, 0)
        center.setValueAtTime(start[1], first, 1)
    context.startTracking([track], first, last, first <= last)
    check(wait_until(lambda: not context.isTracking(), 60, step=lambda: app.waitForRenders(1)),
          "the tracking did not end")
    wait_idle()
    check(undo_index(name) == index, "the tracking made an undo step")


def set_keys(expected, which):
    """Sets the keyframes of track at the frames which as in its state expected, as a tracking that gives the same
    positions does."""
    for p in track.getParams():
        for d in range(2):
            for t, x in expected.get((p.getScriptName(), d), [()])[0]:
                if int(t) in which:
                    p.setValueAtTime(x, t, d)
    wait_idle()


def check_kept(what, count=1):
    """The undo of the last count steps, and their redo, leave the tracks as they are."""
    before, index = state(), undo_index(name)
    for i in range(count):
        undo("Viewer1")
        check(undo_index(name) == index - i - 1, "no undo of %s" % what)
        check(state() == before, "the undo of %s changed the tracked frames: %r, not %r" % (what, state(), before))
    for i in range(count):
        redo("Viewer1")
        check(state() == before, "the redo of %s changed the tracked frames: %r, not %r" % (what, state(), before))


def check_step(what, edit):
    before, index = state(), undo_index(name)
    edit()
    wait_idle()
    after = state()
    check(after != before, "%s changed nothing" % what)
    check(undo_index(name) == index + 1, "%s made %d undo steps" % (what, undo_index(name) - index))
    check_undo_redo(state, before, after, what, "Viewer1", stack=name)


def drag_center():
    x, y = center.getValue(0), center.getValue(1)
    NatronGuiTest.drag("Viewer1", x, y, x + 30, y + 20, steps=4)


select_all()

# clear the animation, track the same frames again from the same position, undo, redo: the redo doesn't clear the new
# keyframes, which are those that the first tracking gave
track_range(1, 6)
same = state()[track.getScriptName()]
click_widget("clearAnimation")
wait_idle()
track_range(1, 6, CORNER)
set_keys(same, range(1, 7))  # whatever the precision of the tracking
check(state()[track.getScriptName()] == same, "the tracking from the same position")
check_kept("Clear Animation, tracked again from the same position")

# the same from another position
last = frames()[-1]
check(last >= 5, "the tracking stopped at frame %d" % last)
first_tracking = dict(key_frames(center))
check_step("Clear Animation", lambda: click_widget("clearAnimation"))
check(last not in frames(), "Clear Animation left the keyframes %r" % frames())
track_range(1, 6, (CORNER[0] + 3, CORNER[1] + 2))
check(all(first_tracking[t] != x for t, x in key_frames(center)), "the second tracking has the values of the first one")
check_kept("Clear Animation")

# only some of the frames are tracked again: the undo sets the others back, and the redo clears them again
second_tracking = dict(key_frames(center))
click_widget("clearAnimation")
wait_idle()
track_range(1, 3, CORNER)
tracked = state()
third_tracking = dict(key_frames(center))
check(len(third_tracking) < len(second_tracking), "the third tracking has as many frames as the second one")
undo("Viewer1")
expected = dict(second_tracking)
expected.update(third_tracking)
check(dict(key_frames(center)) == expected, "the undo of the second Clear Animation gave %r, not %r"
      % (key_frames(center), expected))
redo("Viewer1")
check(state() == tracked, "the redo of the second Clear Animation gave %r, not %r" % (state(), tracked))

# a drag at a frame that is then tracked again: the frame has no user keyframe, which the tracking would keep
v.seek(3)
click_widget("createKeyOnMove")
wait_idle()
check_step("the drag of the centre", drag_center)
dragged = dict(key_frames(center))[3]
track_range(1, 4)
check(abs(dict(key_frames(center))[3] - dragged) > 1, "frame 3 was not tracked again")
check_kept("the drag of the centre")

# the same, tracked back to where it was before the drag
v.seek(3)
wait_idle()
before = state()[track.getScriptName()]
drag_center()
wait_idle()
check(state()[track.getScriptName()] != before, "the drag changed nothing")
track_range(1, 4)
set_keys(before, [3])
check_kept("the drag of the centre, tracked back")
click_widget("createKeyOnMove")
wait_idle()

# with a user keyframe, the tracking keeps the position that the user gave, but for the rounding: the drag is undone
v.seek(3)
wait_idle()
before = dict(key_frames(center))[3]
drag_center()
wait_idle()
dragged = dict(key_frames(center))[3]
track_range(1, 4)
check_close(dict(key_frames(center))[3], dragged, 1e-3, "the centre at the user keyframe after the tracking")
undo("Viewer1")
check(dict(key_frames(center))[3] == before, "the undo of the drag at a user keyframe left the centre")
check(track.getUserKeyframes() == [1], "the undo of the drag left the user keyframes %r" % track.getUserKeyframes())
redo("Viewer1")
check(dict(key_frames(center))[3] == dragged, "the redo of the drag at a user keyframe")

# an undo and an edit during a tracking of the track stop it; the edit of another track doesn't
other = context.createTrack()
other.getParam("centerPoint").set(CORNER[0] + 128, CORNER[1])
wait_idle()
v.seek(1)
select_all()


def start_tracking():
    """Starts a tracking of track, until it has written some frames."""
    context.startTracking([track], 1, FRAMES, True)
    # let the thread start: if the track already has a keyframe at frame 10, the wait below ends at once
    app.waitForRenders(1)
    check(wait_until(lambda: 10 in frames(), 60, step=lambda: app.waitForRenders(1)), "nothing tracked")
    check(context.isTracking(), "the tracking of %d frames ended already" % FRAMES)


def check_stopped(what):
    check(not context.isTracking(), "%s did not stop the tracking" % what)
    wait_idle()
    check(frames()[-1] < FRAMES, "the tracking went to its end")


start_tracking()
NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
check_stopped("the undo")
start_tracking()
NatronGuiTest.sendKey("Viewer1", redo_shortcut())
check_stopped("the redo")
click_widget("clearAnimation")
wait_idle()
start_tracking()
index = undo_index(name)
click_widget("setPatternKey")
check_stopped("the button")
check(undo_index(name) == index + 1, "the button made %d undo steps" % (undo_index(name) - index))
tracked = frames()
undo("Viewer1")
check(frames() == tracked, "the undo of the button changed the tracked frames")
click_widget("clearAnimation")
wait_idle()
start_tracking()
other_center = other.getParam("centerPoint")
NatronGuiTest.drag("Viewer1", other_center.getValue(0), other_center.getValue(1), other_center.getValue(0) + 30,
                   other_center.getValue(1), steps=2)
check(context.isTracking(), "the edit of another track stopped the tracking")
context.stopTracking()
check(wait_until(lambda: not context.isTracking(), 60, step=lambda: app.waitForRenders(1)), "the tracking did not stop")
wait_idle()

# an edit made by a script, which holds the Python lock while it waits for the end of the tracking, which needs that
# lock for the expression of its input at each frame: no deadlock, which would end the test after a minute
check(checker.getParam("boxSize").setExpression("ret = 64. + 0. * len(str(frame))", True, 0), "no expression")
wait_idle()
for what, edit in (("trigger()", tracker.getParam("clearAnimation").trigger),
                   ("the undo", lambda: NatronGuiTest.sendKey("Viewer1", "Ctrl+Z"))):
    start_tracking()
    faulthandler.dump_traceback_later(60, exit=True)
    edit()
    faulthandler.cancel_dump_traceback_later()
    check_stopped(what)
checker.getParam("boxSize").setExpression("", False, 0)
wait_idle()

# two tracks with different motion models: one step, which gives back both, and the selection
v.seek(1)
select_all()
click_widget("clearAnimation")
wait_idle()
click("Viewer1", 1600, 800)
check(not context.getSelectedTracks(), "a click away from the tracks didn't unselect them")
track.getParam("motionModel").set(1)
other.getParam("motionModel").set(3)
for t, size in ((track, 20), (other, 35)):
    t.getParam("patternTopRight").set(size, size)
    t.getParam("offset").set(size, 0)
wait_idle()


def unselected_state():
    """The own values of the tracks: those selected together show the values of the panel, which are linked to them."""
    click("Viewer1", 1600, 800)
    return state()


for button in ("resetTrackOffset", "resetTrack"):
    before = unselected_state()
    models = [t.getParam("motionModel").getValue() for t in (track, other)]
    check(models == [1, 3], "the motion models of the two tracks: %r" % models)
    select_all()
    selection, index = state()["selection"], undo_index(name)
    check(len(selection) == 2, "two tracks aren't selected: %r" % selection)
    click_widget(button)
    wait_idle()
    check(undo_index(name) == index + 1, "%s of two tracks made %d undo steps" % (button, undo_index(name) - index))
    after = unselected_state()
    both = [t.getScriptName() for t in (track, other) if before[t.getScriptName()] != after[t.getScriptName()]]
    check(len(both) == 2, "%s changed only %r" % (button, both))
    for what, step, expected in (("undo", undo, before), ("redo", redo, after), ("second undo", undo, before)):
        select_all()
        step("Viewer1")
        check(state()["selection"] == selection, "the %s of %s selected %r" % (what, button, state()["selection"]))
        got = unselected_state()
        check(got == expected, "the %s of %s of two tracks gave %r, not %r" % (what, button, got, expected))

# an edit, then the deletion of the tracks: both are undone, then made again
before = unselected_state()
select_all()
click_widget("resetTrack")
wait_idle()
edited = unselected_state()
select_all()
NatronGuiTest.sendKey("Viewer1", "Backspace")
wait_idle()
deleted = state()
check(not context.getAllTracks(), "Backspace left %d tracks" % len(context.getAllTracks()))
for what, step, expected in (("undo of the deletion", undo, edited), ("undo of the edit", undo, before),
                             ("redo of the edit", redo, edited), ("redo of the deletion", redo, deleted),
                             ("second undo of the deletion", undo, edited)):
    step("Viewer1")
    got = unselected_state()
    check({k: got[k] for k in got if k != "selection"} == {k: expected[k] for k in expected if k != "selection"},
          "the %s gave %r, not %r" % (what, got, expected))

# a button triggered by a script in an undo group: the step of the group undoes it too, and the Tracker has no other one
track_range(1, 3)
before = unselected_state()
select_all()
index, steps = undo_index(name), app.getUndoIndex()
with app.undoGroup("Script"):
    tracker.getParam("clearAnimation").trigger()
    checker.getParam("boxSize").set(50, 50)
wait_idle()
after = unselected_state()
check(after != before, "the script changed nothing")
check(undo_index(name) == index, "the button made its own undo step in the undo group")
check(app.getUndoIndex() == steps + 1, "the undo group made %d steps" % (app.getUndoIndex() - steps))
check_undo_redo(unselected_state, before, after, "the undo group", (app.undo, app.redo), stack=None)
# with no track selected, the undo and the redo of the group link no track to the panel, which shows the track that is
# selected next
for step, expected in ((app.undo, before), (app.redo, after)):
    unselected_state()
    step()
    wait_idle()
    click("Viewer1", other.getParam("centerPoint").getValue(0), other.getParam("centerPoint").getValue(1))
    got = state()
    print("selected: %r" % got["selection"])
    check(got["selection"] == [other.getScriptName()], "the click selected %r" % got["selection"])
    own = [s[track.getScriptName()] for s in (got, expected)]
    check(own[0] == own[1], "the track follows the selected one: %r, not %r" % tuple(own))
check_no_traceback("the edits of the tracks")
