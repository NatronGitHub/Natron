# The undo steps of the edits of a track: each drag in the viewer (its centre, its offset, its pattern, its search
# area, the magnified view of the track), each press of a nudge key, also held down, and of a button that changes the
# track is one undo step of the Tracker. Ctrl+Z sets back exactly what the edit changed, not the action before it, and
# redo makes it again. A tracking makes no undo step, and the undo of an edit keeps the keyframes that a tracking added
# after it. More on the tracking, and the edits of several tracks: test_tracker_edits_undo_tracking.py.
# NatronGuiTest: timeout 300 (32 to 66 s on a 4-core Linux host under Xvfb, Debug -O1: 30 edits, undone and redone)
import NatronGuiTest
from natrontest import *

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
require_plugin(CHECKERBOARD, *TRACKER_PLUGINS)

PATTERN, SEARCH = 100.0, 200.0  # half sizes of the pattern and of the search area: their handles are well apart
CENTER = (1200.0, 400.0)
STEP = (30.0, 20.0)

app.getProjectParam("frameRange").set(1, 10)
viewer = viewer_node(app)
v = app.getViewer("Viewer1")
v.setFrameRange(1, 10)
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
tracker.getParam("magWindowSize").set(60)

# a track, made with the Add Track button (an undo step)
click_widget("addTrack")
wait_idle()
NatronGuiTest.penEvent("Viewer1", "move", CENTER[0], CENTER[1], "none")
click("Viewer1", *CENTER)
wait_idle()
click_widget("addTrack")
wait_idle()
check(len(context.getAllTracks()) == 1, "a click with Add Track on made %d tracks" % len(context.getAllTracks()))
track = context.getAllTracks()[0]
for param, x, y in (("patternBtmLeft", -PATTERN, -PATTERN), ("patternTopLeft", -PATTERN, PATTERN),
                    ("patternTopRight", PATTERN, PATTERN), ("patternBtmRight", PATTERN, -PATTERN),
                    ("searchWndBtmLeft", -SEARCH, -SEARCH), ("searchWndTopRight", SEARCH, SEARCH)):
    track.getParam(param).set(x, y)
wait_idle()
check([t.getScriptName() for t in context.getSelectedTracks()] == [track.getScriptName()], "the track isn't selected")


def state():
    """The state of the track (track_state())."""
    tracks = context.getAllTracks()
    return track_state(tracks[0]) if len(tracks) == 1 else "%d tracks" % len(tracks)


def value(param):
    p = track.getParam(param)
    return (p.getValue(0), p.getValue(1))


def changed(before, after):
    return sorted(set(k if isinstance(k, str) else k[0] for k in before if before[k] != after[k]))


def check_step(what, edit, expected):
    """edit() is one undo step, which changes the parameters expected."""
    before, index = state(), undo_index(name)
    edit()
    wait_idle()
    after = state()
    print("%s: changed %r" % (what, changed(before, after)))
    check(set(expected) <= set(changed(before, after)), "%s changed %r, not %r"
          % (what, changed(before, after), expected))
    check(undo_index(name) == index + 1, "%s made %d undo steps" % (what, undo_index(name) - index))
    check_undo_redo(state, before, after, what, "Viewer1", stack=name)


def drag(dx, dy, ctrl=False):
    """Drags the point of the viewer at (dx, dy) from the centre of the track, offset included, by STEP."""
    center, offset = value("centerPoint"), value("offset")
    x, y = center[0] + offset[0] + dx, center[1] + offset[1] + dy
    if ctrl:
        NatronGuiTest.keyEvent("Viewer1", "press", "Ctrl", "")
    NatronGuiTest.drag("Viewer1", x, y, x + STEP[0], y + STEP[1], steps=6, modifiers="Ctrl" if ctrl else "")
    if ctrl:
        NatronGuiTest.keyEvent("Viewer1", "release", "Ctrl", "")


def magnified():
    """A point of the viewer inside the magnified view of the track, in the top left corner of the viewer."""
    wx, wy, _, _ = NatronGuiTest.getWidgetPosition("Viewer1", 0, 0)
    sx, sy = (pixels_per_unit("Viewer1", 0, 0, axis) for axis in (0, 1))
    return (20 - wx) / sx, (20 - wy) / sy


def magnified_drag():
    x, y = magnified()
    NatronGuiTest.penEvent("Viewer1", "move", x, y, "none")
    NatronGuiTest.drag("Viewer1", x, y, x + STEP[0], y + STEP[1], steps=6)


def nudge(key):
    x, y = magnified()
    NatronGuiTest.penEvent("Viewer1", "move", x, y, "none")
    NatronGuiTest.sendKey("Viewer1", key)


PATTERN_CORNERS = ["patternBtmLeft", "patternBtmRight", "patternTopLeft", "patternTopRight"]
SEARCH_CORNERS = ["searchWndBtmLeft", "searchWndTopRight"]

# the drags at frame 1, which has a user keyframe since the creation of the track; the first one creates the keyframes
check_step("the drag of the centre", lambda: drag(0, 0), ["centerPoint"])
check_step("a second drag of the centre", lambda: drag(0, 0), ["centerPoint"])
check_step("the drag of a pattern corner", lambda: drag(PATTERN, PATTERN), PATTERN_CORNERS)
top, bottom = value("patternTopRight"), value("patternBtmRight")
check_step("the drag of a side of the pattern", lambda: drag((top[0] + bottom[0]) / 2, (top[1] + bottom[1]) / 2),
           PATTERN_CORNERS)
corner = value("patternTopRight")
check_step("the Ctrl drag of a pattern corner", lambda: drag(corner[0], corner[1], ctrl=True), ["patternTopRight"])
corner = value("searchWndTopRight")
check_step("the drag of a corner of the search area", lambda: drag(*corner), SEARCH_CORNERS)
for param in SEARCH_CORNERS:
    corner = value(param)
    check_step("the Ctrl drag of the corner %s" % param, lambda: drag(corner[0], corner[1], ctrl=True), [param])
check_step("the drag of the offset", lambda: drag(0, 0, ctrl=True), ["offset"])
check_step("the drag in the magnified view", magnified_drag, ["centerPoint"])

# the nudge keys, with the pen over the magnified view: a step each
for key, axis, sign in (("Right", 0, 1), ("Left", 0, -1), ("Up", 1, 1), ("Down", 1, -1)):
    start = value("centerPoint")
    check_step("the key %s" % key, lambda: nudge(key), ["centerPoint"])
    check_close(value("centerPoint")[axis], start[axis] + sign, 1e-6, "the centre after the key %s" % key)

# a nudge key held down is one step, which its undo sets back to the start; another press, another key, a drag and a
# script make their own
QtCore, QtGui, QtWidgets = qt_modules()
viewer_tabs = find_widgets(lambda w: w.metaObject().className().split("::")[-1] == "ViewerTab")
check(len(viewer_tabs) == 1, "%d ViewerTab widgets" % len(viewer_tabs))


def key_events(key, *actions):
    """Key events in the viewer: "down", "up", or a number of automatic repeats."""
    for action in actions:
        events = {"down": [(QtCore.QEvent.KeyPress, False)], "up": [(QtCore.QEvent.KeyRelease, False)]}.get(
            action) or [(QtCore.QEvent.KeyRelease, True), (QtCore.QEvent.KeyPress, True)] * action
        for event_type, repeat in events:
            QtWidgets.QApplication.sendEvent(viewer_tabs[0], QtGui.QKeyEvent(
                event_type, getattr(QtCore.Qt, "Key_" + key), QtCore.Qt.NoModifier, "", repeat))


def check_steps(what, edit, moves):
    """edit() makes an undo step for each (x, y) of moves, which moves the centre by it: each undo sets back one."""
    index, states = undo_index(name), [state()]
    centers = [value("centerPoint")]
    for dx, dy in moves:
        centers.append((centers[-1][0] + dx, centers[-1][1] + dy))
    edit()
    wait_idle()
    print("%s: %d steps, the centre from %r to %r" % (what, undo_index(name) - index, centers[0], value("centerPoint")))
    check(undo_index(name) == index + len(moves), "%s made %d undo steps, not %d"
          % (what, undo_index(name) - index, len(moves)))
    for i in range(len(moves), -1, -1):
        for axis in (0, 1):
            check_close(value("centerPoint")[axis], centers[i][axis], 1e-6, "%s, after %d undos: the centre"
                        % (what, len(moves) - i))
        if i > 0:
            undo("Viewer1")
    check(state() == states[0], "%s: the undos changed %r" % (what, changed(states[0], state())))


def nudge_by_script():
    for _ in range(2):
        tracker.getParam("nudgeRightAction").trigger()


NatronGuiTest.penEvent("Viewer1", "move", magnified()[0], magnified()[1], "none")
check_steps("Right held for 4 repeats", lambda: key_events("Right", "down", 4, "up"), [(5, 0)])
check_steps("two presses of Right", lambda: key_events("Right", "down", "up", "down", "up"), [(1, 0), (1, 0)])
check_steps("Right held twice", lambda: key_events("Right", "down", 2, "up", "down", 3, "up"), [(3, 0), (4, 0)])
check_steps("Right held, then Up before its release",
            lambda: (key_events("Right", "down", 2), key_events("Up", "down", 1), key_events("Right", "up"),
                     key_events("Up", 1, "up")), [(3, 0), (0, 3)])
check_steps("a script that nudges twice", nudge_by_script, [(1, 0), (1, 0)])
check_steps("Right held, then a script before its release",
            lambda: (key_events("Right", "down", 1), nudge_by_script(), key_events("Right", "up")),
            [(2, 0), (1, 0), (1, 0)])
# after a drag, and during one (the drag before and after it, and the key, are a step each)
states, index = [state()], undo_index(name)
magnified_drag()
states.append(state())
key_events("Right", "down", 2, "up")
states.append(state())
x, y = magnified()
NatronGuiTest.penEvent("Viewer1", "move", x, y, "none")
NatronGuiTest.penEvent("Viewer1", "press", x, y, "left")
for i in (1, 2):
    NatronGuiTest.penEvent("Viewer1", "move", x + 5 * i, y, "left")
states.append(state())
key_events("Right", "down", 2, "up")
states.append(state())
for i in (3, 4):
    NatronGuiTest.penEvent("Viewer1", "move", x + 5 * i, y, "left")
NatronGuiTest.penEvent("Viewer1", "release", x + 20, y, "left")
wait_idle()
print("a drag, Right held, a drag with Right held: %d steps" % (undo_index(name) - index))
check(undo_index(name) == index + 5, "a drag, Right held, a drag with Right held: %d undo steps, not 5"
      % (undo_index(name) - index))
for i, before in enumerate(reversed(states)):
    undo("Viewer1")
    check(state() == before, "a drag, Right held, a drag with Right held: undo %d changed %r"
          % (i + 1, changed(before, state())))

# a tracking is no undo step, and the undo of an edit made before it keeps its keyframes
v.seek(2)
wait_idle()
offset = value("offset")  # the centre is no longer where the pattern is
check_step("the drag of the centre at frame 2", lambda: drag(-offset[0], -offset[1]), ["centerPoint", "user keyframes"])
index, center = undo_index(name), track.getParam("centerPoint")
moved = center.getValueAtTime(2, 0)
NatronGuiTest.sendKey("Viewer1", "C")
done = wait_until(lambda: center.getKeyIndex(3, 0) >= 0 and not context.isTracking(), 60,
                  step=lambda: app.waitForRenders(1))
check(done, "Track Next (C) did not track frame 3")
wait_idle()
check(undo_index(name) == index, "the tracking made %d undo steps" % (undo_index(name) - index))
tracked = (center.getValueAtTime(3, 0), center.getValueAtTime(3, 1))
undo("Viewer1")
check(center.getValueAtTime(2, 0) != moved, "the undo of the drag left the centre at frame 2")
check((center.getValueAtTime(3, 0), center.getValueAtTime(3, 1)) == tracked and center.getKeyIndex(3, 0) >= 0,
      "the undo of the drag changed the tracked frame 3")
redo("Viewer1")
check(center.getValueAtTime(2, 0) == moved, "the redo of the drag")

# the buttons of the viewer (the animation is cleared but at the user keyframes)
check(track.getParam("searchWndBtmLeft").setExpression("-150.", False, 0), "no expression")  # Reset Track removes it
for frame, button, expected in ((3, "setPatternKey", ["user keyframes"]), (3, "removePatternKey", ["user keyframes"]),
                                (2, "clearAnimationFw", ["centerPoint"]), (2, "resetTrackOffset", ["offset"]),
                                (2, "removePatternKey", ["user keyframes"]), (2, "clearAnimation", ["centerPoint"]),
                                (2, "resetTrack", PATTERN_CORNERS)):
    v.seek(frame)
    wait_idle()
    check_step("the button %s" % button, lambda: click_widget(button), expected)

# the Enable box of the table of tracks: the parameter is linked to the one of the panel while the track is selected
panel = find_widget(name)
boxes = find_widgets(lambda w: w.metaObject().className() == "Natron::AnimatedCheckBox" and panel.isAncestorOf(w)
                     and w.parentWidget().metaObject().className() == "QWidget")
print("check boxes: %d" % len(boxes))
before = state()
for box in boxes:
    mouse_click(box)
    wait_idle()
    if state() != before:
        break
check(changed(before, state()) == ["enabled"], "no check box of the panel disables the track")
after = state()
check_undo_redo(state, before, after, "the Enable box", "Viewer1", stack=name, undo_again=True)
# the other cells of the table, and the buttons of the panel
table = [w for w in all_widgets() if w.metaObject().className() == "Natron::TableView" and panel.isAncestorOf(w)][0]
model = table.model()
DISPLAY = qt_modules()[0].Qt.DisplayRole
headers = [model.headerData(c, qt_modules()[0].Qt.Horizontal, DISPLAY) for c in range(model.columnCount())]
print("columns: %r" % headers)
cell = model.index(0, headers.index("Center X"))
check_step("the centre in the table", lambda: model.setData(cell, 321., DISPLAY), ["centerPoint"])
combo = [w for w in all_widgets() if w.metaObject().className() == "Natron::ComboBox" and table.isAncestorOf(w)][0]
combo.setObjectName("motionModelCell")
model_name = sorted(menu_items("motionModelCell"))[0]
print("motion model: %r" % model_name)
check_step("the motion model in the table", lambda: choose("motionModelCell", model_name), ["motionModel"])
for tooltip, expected in (("Add a keyframe to the pattern", ["user keyframes"]),
                          ("Remove keyframe on the pattern", ["user keyframes"]),
                          ("Add a keyframe to the pattern", ["user keyframes"]),
                          ("Remove all keyframes on the pattern", ["user keyframes"]),
                          ("Reset selected tracks", ["motionModel"])):
    buttons = [w for w in all_widgets() if panel.isAncestorOf(w) and tooltip in " ".join(w.toolTip().split())]
    check(len(buttons) == 1, "%d buttons of the panel have the tooltip %r" % (len(buttons), tooltip))
    check_step("the button of the panel %r" % tooltip, lambda: mouse_click(buttons[0]), expected)
check_no_traceback("the edits of the track")
