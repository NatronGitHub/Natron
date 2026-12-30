# Functional test of the Dope Sheet keyframes (#2316, https://github.com/NatronGitHub/Natron/issues/2316):
# a node whose settings panel is open has a row, and each animated parameter a row under it; a drag moves
# a keyframe (one undo step), a drag on the node row moves the keyframes of all its parameters at that
# time; a box selection and Backspace delete keyframes; a click on a parameter row selects its keyframes,
# the interpolation keys (L...) set their interpolation, and a drag of the right edge of the selection box
# scales them in time; Ctrl+C and Ctrl+V copy and paste keyframes at the current frame, to the selected row (the
# undo of a paste onto a keyframe gives that keyframe back);
# a Ctrl+double click on a row adds a keyframe; a click on the background moves the current frame. Each edit
# is undone and redone.
import NatronEngine
import NatronGuiTest
from natrontest import *

DS = "dopeSheetEditor"  # the keyframe view of the Dope Sheet: x is a time, y the row y (getTreeItemPosition)
TREE = "DopeSheetHierarchy"
K = NatronEngine.Natron.KeyframeTypeEnum

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
node = gen.getLabel()
par = gen.getParam("par")
fps = gen.getParam("fps")  # positive: it is the output frame rate
PAR = [(10.0, 1.0), (20.0, 3.0), (30.0, 1.0)]
FPS = [(10.0, 5.0), (40.0, 6.0)]
for t, v in PAR:
    par.setValueAtTime(v, t)
for t, v in FPS:
    fps.setValueAtTime(v, t)

open_settings_panel(gen)
show_tab("DopeSheetEditor")

node_y = NatronGuiTest.getTreeItemPosition(TREE, node)[1]
par_y = NatronGuiTest.getTreeItemPosition(TREE, "%s/%s" % (node, par.getLabel()))[1]
fps_y = NatronGuiTest.getTreeItemPosition(TREE, "%s/%s" % (node, fps.getLabel()))[1]
check(node_y < par_y < fps_y, "the rows are not node, par, fps from the top: %r" % ((node_y, par_y, fps_y),))
try:
    NatronGuiTest.getTreeItemPosition(TREE, "%s/%s" % (node, gen.getParam("fail").getLabel()))
    raise AssertionError("the parameter fail is not animated, but it has a row in the Dope Sheet")
except ValueError:
    pass

# frame the keyframes: select them all (Ctrl+A) and frame the selection (F)
NatronGuiTest.sendKey(DS, "Ctrl+A")
NatronGuiTest.sendKey(DS, "F")
wait_idle()
for t, y in ((10, par_y), (40, fps_y)):
    check(is_visible_in(DS, t, y), "after F, the keyframe at %g is not in the view" % t)

# a click on the background of a row clears the selection and moves the current frame there
# (outside the box of the selected keyframes, 10 to 40: a press in it drags them)
click(DS, 50, par_y)
wait_idle()
check(app.timelineGetTime() == 50, "a click in the Dope Sheet at 50 moved the current frame to %d" % app.timelineGetTime())


def check_keys(par_keys, fps_keys, what):
    check(key_frames(par) == par_keys and key_frames(fps) == fps_keys,
          "%s: the keyframes are par %r, fps %r; expected par %r, fps %r" % (what, key_frames(par), key_frames(fps),
                                                                          par_keys, fps_keys))


def undo_redo(before, after, what):
    n = undo_index(DS)
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(undo_index(DS) == n - 1, "%s: Ctrl+Z did not undo one command of the Dope Sheet" % what)
    check_keys(before[0], before[1], "after undoing " + what)
    redo(DS)
    check(undo_index(DS) == n, "%s: %s did not redo one command of the Dope Sheet" % (what, redo_shortcut()))
    check_keys(after[0], after[1], "after redoing " + what)
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check_keys(before[0], before[1], "after undoing " + what)


check_keys(PAR, FPS, "initial")

# drag the keyframe of par at 20 to 25
n = undo_index(DS)
NatronGuiTest.drag(DS, 20, par_y, 25, par_y, steps=10)
wait_idle()
moved = [(10.0, 1.0), (25.0, 3.0), (30.0, 1.0)]
check_keys(moved, FPS, "after dragging the keyframe of par at 20 to 25")
check(undo_index(DS) == n + 1, "a drag is one undo command: %r" % NatronGuiTest.getUndoStack(DS))
undo_redo((PAR, FPS), (moved, FPS), "the drag of a keyframe")

# the node row: its keyframe at 10 is the keyframes of par and fps at 10
NatronGuiTest.drag(DS, 10, node_y, 13, node_y, steps=6)
wait_idle()
after = ([(13.0, 1.0), (20.0, 3.0), (30.0, 1.0)], [(13.0, 5.0), (40.0, 6.0)])
check_keys(after[0], after[1], "after dragging the keyframe of the node row at 10 to 13")
undo_redo((PAR, FPS), after, "the drag on the node row")

# a box selection around the keyframes at 10 and 20 of par and fps, then Backspace
NatronGuiTest.drag(DS, 5, par_y - 4, 22, fps_y + 4, steps=10)
wait_idle()
check_keys(PAR, FPS, "after a box selection")
NatronGuiTest.sendKey(DS, "Backspace")
wait_idle()
after = ([(30.0, 1.0)], [(40.0, 6.0)])
check_keys(after[0], after[1], "after deleting the box selection")
undo_redo((PAR, FPS), after, "deleting the box selection")

# a click on the row of par in the tree selects its keyframes: L makes them linear
click_tree_item(TREE, "%s/%s" % (node, par.getLabel()))
NatronGuiTest.sendKey(DS, "L")
wait_idle()
interps = [par.getInterpolationAtTime(t) for t, _ in PAR]
check(interps == [K.eKeyframeTypeLinear] * 3, "L made the keyframes of par %r" % interps)
check(fps.getInterpolationAtTime(10) == K.eKeyframeTypeSmooth, "L changed the keyframes of fps")
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()
interps = [par.getInterpolationAtTime(t) for t, _ in PAR]
check(interps == [K.eKeyframeTypeSmooth] * 3, "undoing L left %r" % interps)
redo(DS)
interps = [par.getInterpolationAtTime(t) for t, _ in PAR]
check(interps == [K.eKeyframeTypeLinear] * 3, "redoing L left %r" % interps)
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()

# scale the selected keyframes of par (10, 20, 30) in time: drag the right edge of the selection box (the times are
# not rounded to frames)
edge = 30 + (DOPE_SHEET_KEYFRAME_HALF_WIDTH + DOPE_SHEET_HANDLE_WIDTH / 2.0) * frames_per_pixel(DS, par_y)
n = undo_index(DS)
NatronGuiTest.drag(DS, edge, par_y, edge + 10, par_y, steps=10)
wait_idle()
scaled = key_frames(par)
times = [t for t, _ in scaled]
check(len(times) == 3 and times[2] > 35 and times[0] < times[1] < times[2],
      "the drag of the right edge of the selection did not scale the keyframes: %r" % times)
# (decided for #2326: a scaled keyframe keeps its fractional time)
check(any(t != round(t) for t in times), "the scaled keyframes were rounded to frames: %r" % times)
check(key_frames(fps) == FPS, "scaling the keyframes of par changed fps: %r" % key_frames(fps))
check(undo_index(DS) == n + 1, "the scale is not one undo command: %r" % NatronGuiTest.getUndoStack(DS))
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()
check_keys(PAR, FPS, "after undoing the scale")
redo(DS)
check_keys(scaled, FPS, "after redoing the scale")
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()

# copy the keyframe of par at 20, paste it at frame 50 to fps (first clear the selection: a press in the box
# of the selected keyframes would drag them)
click(DS, 50, par_y)
click(DS, 20, par_y)
NatronGuiTest.sendKey(DS, "Ctrl+C")
click(DS, 50, fps_y)  # the current frame
check(app.timelineGetTime() == 50, "the current frame is %d" % app.timelineGetTime())
click_tree_item(TREE, "%s/%s" % (node, fps.getLabel()))  # the destination
n = undo_index(DS)
NatronGuiTest.sendKey(DS, "Ctrl+V")
wait_idle()
after = (PAR, [(10.0, 5.0), (40.0, 6.0), (50.0, 3.0)])
check_keys(after[0], after[1], "after pasting the keyframe of par at 20 to fps at 50")
check(undo_index(DS) == n + 1, "the paste is one undo command")
undo_redo((PAR, FPS), after, "the paste")

# paste it again at frame 40 to fps, onto its keyframe there, made Catmull-Rom: the undo gives that keyframe back
fps.setInterpolationAtTime(40, K.eKeyframeTypeCatmullRom)
app.timelineSetTime(40)
wait_idle()
click_tree_item(TREE, "%s/%s" % (node, fps.getLabel()))  # the destination
n = undo_index(DS)
NatronGuiTest.sendKey(DS, "Ctrl+V")
wait_idle()
after = (PAR, [(10.0, 5.0), (40.0, 3.0)])
check_keys(after[0], after[1], "after pasting the keyframe of par at 20 onto the keyframe of fps at 40")
check(undo_index(DS) == n + 1, "the paste is one undo command")
undo_redo((PAR, FPS), after, "the paste onto a keyframe")
got = fps.getInterpolationAtTime(40)
check(got == K.eKeyframeTypeCatmullRom, "after the undo of the paste, the keyframe of fps at 40 is %r" % (got,))

# Ctrl+double click on the row of par, at 45, adds a keyframe there
click(DS, 50, par_y)  # no selection
v45 = par.getValueAtTime(45)
double_click(DS, 45, par_y, modifiers="Ctrl")
wait_idle()
after = (PAR + [(45.0, v45)], FPS)
check_keys(after[0], after[1], "after a Ctrl+double click on the row of par at 45")
undo_redo((PAR, FPS), after, "the keyframe added by a Ctrl+double click")
