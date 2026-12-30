# Regression test of the Dope Sheet undo commands on the keyframes of a Choice param whose option is missing: a keyframe
# keeps its option while the menu doesn't have it (KnobChoice), and gets it back when the options come back. The undo
# of a deletion (which sets the keyframe again) and the undo of a scale (which clones the old curve) lost the kept
# option, so that the keyframe kept its index and got the option at that index. The undo commands now record the kept
# options before the edit and restore them after it (ChoiceKeyframeOptionStates). The Curve Editor commands do the same;
# this test runs the Dope Sheet ones.
# Keyframes copied and pasted onto another Choice param, in the Dope Sheet and in the Curve Editor, get their options
# by ID, the kept one too (KnobChoice::copyKeyframeOptions(), pasteKeyframeOptions()): before, they got the options at
# their indices in the other menu. The undo of a paste onto a keyframe gives that keyframe back, with its kept option.
import NatronGuiTest
from natrontest import *

DS = "dopeSheetEditor"  # the keyframes: x is a time, y the y of a row (getTreeItemPosition)
TREE = "DopeSheetHierarchy"
ALL = [("a", ""), ("b", ""), ("c", "")]

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
choice = gen.createChoiceParam("keptOption", "Kept option")
choice.setOptions(ALL)
for t, v in ((10, 0), (20, 2), (30, 1)):  # a, c, b
    choice.setValueAtTime(v, t)
choice.setOptions(ALL[:2])  # c is missing: the keyframe at 20 keeps it
# the param that the keyframes are pasted to: other options, in another order (two keyframes, so that it has a row and
# a curve that Frame All shows)
other = gen.createChoiceParam("pasteTo", "Paste to")
other.setOptions([ALL[2], ALL[1], ALL[0]])  # c, b, a
OTHER_KEYS = ((100, 2), (110, 0))  # a, c
for t, v in OTHER_KEYS:
    other.setValueAtTime(v, t)
gen.refreshUserParamsGUI()
open_settings_panel(gen)
show_tab("DopeSheetEditor")
# room for the keyframes on a small screen: with the sync on, the tree of the Dope Sheet is as wide as that of the
# Curve Editor, and a narrow view shows 10 frames in a few pixels, where the box selection takes them all
give_room(find_widget("DopeSheetView"), width_share=0.8)
# the frame range of the timeline (the sync button), which shows the first frames
click("viewerTripleSync", 5, 5)
click("viewerTripleSync", 5, 5)
wait_idle()
row = "%s/%s" % (gen.getLabel(), choice.getLabel())
y = NatronGuiTest.getTreeItemPosition(TREE, row)[1]
KEYS = key_frames(choice)
check([t for t, _ in KEYS] == [10.0, 20.0, 30.0], "the keyframes are %r" % (KEYS,))

# a box selection around the keyframe at 20, Backspace, and its undo: the box is 6 pixels wide on each side, as a
# keyframe that the box touches (DOPE_SHEET_KEYFRAME_HALF_WIDTH) is selected, and its neighbours are a few pixels away
# in a narrow view
n = undo_index(DS)
half = 6 * frames_per_pixel(DS, y)
check(10 > half + (DOPE_SHEET_KEYFRAME_HALF_WIDTH + 1) * frames_per_pixel(DS, y),
      "the keyframes 10 frames apart are too close in the Dope Sheet to select one: %g frames per pixel"
      % frames_per_pixel(DS, y))
NatronGuiTest.drag(DS, 20 - half, y - 4, 20 + half, y + 4, steps=10)
wait_idle()
NatronGuiTest.sendKey(DS, "Backspace")
wait_idle()
check([t for t, _ in key_frames(choice)] == [10.0, 30.0], "Backspace left the keyframes %r" % (key_frames(choice),))
check(undo_index(DS) == n + 1, "the deletion is not one undo command: %r" % NatronGuiTest.getUndoStack(DS))
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()
check(key_frames(choice) == KEYS, "the undo of the deletion left %r, not %r" % (key_frames(choice), KEYS))

# a scale of the keyframes of the row about the keyframe at 10 (the right edge of the selection box dragged by 4
# frames): the keyframe at 20 moves, with its option; its undo clones the old curve
click_tree_item(TREE, row)  # selects its keyframes
n = undo_index(DS)
edge = 30 + (DOPE_SHEET_KEYFRAME_HALF_WIDTH + DOPE_SHEET_HANDLE_WIDTH / 2.0) * frames_per_pixel(DS, y)
NatronGuiTest.drag(DS, edge, y, edge + 4, y, steps=8)
wait_idle()
check(key_frames(choice) != KEYS, "the drag did not scale the keyframes: %r" % (key_frames(choice),))
check(undo_index(DS) == n + 1, "the scale is not one undo command: %r" % NatronGuiTest.getUndoStack(DS))
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()
check(key_frames(choice) == KEYS, "the undo of the scale left %r, not %r" % (key_frames(choice), KEYS))

# copy the keyframes of the row (c is kept by the keyframe at 20), paste them at their times (Ctrl+Shift+V) to the
# row of the other param: each one gets its option there, by ID
OTHER = key_frames(other)
other_row = "%s/%s" % (gen.getLabel(), other.getLabel())
click_tree_item(TREE, row)  # selects its keyframes
NatronGuiTest.sendKey(DS, "Ctrl+C")
click_tree_item(TREE, other_row)  # the destination
n = undo_index(DS)
NatronGuiTest.sendKey(DS, "Ctrl+Shift+V")
wait_idle()
got = [other.getValueIDAtTime(t) for t in (10, 20, 30)]
check(got == ["a", "c", "b"], "the Dope Sheet pasted the options %r, not a, c, b" % (got,))
check(undo_index(DS) == n + 1, "the paste is one undo command: %r" % NatronGuiTest.getUndoStack(DS))
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()
check(key_frames(other) == OTHER, "the undo of the paste left %r, not %r" % (key_frames(other), OTHER))

# the same in the Curve Editor: a box selection of the keyframes on the curve of the param, Ctrl+C, a click on the
# curve of the other param, Ctrl+V (the keyframes at their times)
CE = "curveEditor"
CE_TREE = "CurveEditorTree"
show_tab("CurveEditor")
click_tree_item(CE_TREE, row)
NatronGuiTest.sendKey(CE, "A")  # frame all
wait_idle()
NatronGuiTest.drag(CE, 5, -0.5, 35, 2.5, steps=10)
sel = NatronGuiTest.getCurveEditorSelection()
check(sorted(k["time"] for k in sel) == [10.0, 20.0, 30.0], "the box selection is %r" % (sel,))
NatronGuiTest.sendKey(CE, "Ctrl+C")
click_tree_item(CE_TREE, other_row)
NatronGuiTest.sendKey(CE, "A")
wait_idle()
click(CE, 105, 2.0)  # selects the curve of the other param (constant: a, index 2, from 100 to 110)
n = undo_index(CE)
NatronGuiTest.sendKey(CE, "Ctrl+V")
wait_idle()
got = [other.getValueIDAtTime(t) for t in (10, 20, 30)]
check(got == ["a", "c", "b"], "the Curve Editor pasted the options %r, not a, c, b" % (got,))
check(undo_index(CE) == n + 1, "the paste is one undo command")
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check(key_frames(other) == OTHER, "the undo of the paste left %r, not %r" % (key_frames(other), OTHER))


def check_kept_option(what):
    """The keyframe at 20 still keeps c: it gets it when the options come back; then c goes again."""
    choice.setOptions([ALL[2], ALL[0], ALL[1]])
    wait_idle()
    got = [choice.getValueIDAtTime(t) for t in (10, 20, 30)]
    check(got == ["a", "c", "b"], "%s: when the options come back, the keyframes have %r, not a, c, b" % (what, got))
    choice.setOptions(ALL[:2])
    wait_idle()
    check(key_frames(choice) == KEYS,
          "%s: without c again, the keyframes are %r, not %r" % (what, key_frames(choice), KEYS))


# the keyframes (the one at 20 keeps c) copied and pasted onto themselves, in the Curve Editor and then in the Dope
# Sheet: the undo gives back the keyframes that were there, with the option that the one at 20 keeps (it removed the
# keyframes, then the one at 20 lost the option)
click_tree_item(CE_TREE, row)
NatronGuiTest.sendKey(CE, "A")
wait_idle()
NatronGuiTest.drag(CE, 5, -0.5, 35, 2.5, steps=10)
sel = NatronGuiTest.getCurveEditorSelection()
check(sorted(k["time"] for k in sel) == [10.0, 20.0, 30.0], "the box selection is %r" % (sel,))
NatronGuiTest.sendKey(CE, "Ctrl+C")
# a click on the background clears the keyframe selection (a press near the text of a selected keyframe, or near the
# handles of the selection box, does nothing else); then one on the curve of the param (constant after 30) selects it
# (35 is in the view: the box selection above ends there)
click(CE, 35, 2.4)
check(not NatronGuiTest.getCurveEditorSelection(), "the click on the background left the keyframes selected")
click(CE, 35, 1.0)
n = undo_index(CE)
NatronGuiTest.sendKey(CE, "Ctrl+V")
wait_idle()
check(undo_index(CE) == n + 1, "the paste onto the keyframes is one undo command")
check(key_frames(other) == OTHER, "the keyframes were pasted to the other param: %r" % (key_frames(other),))
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check(key_frames(choice) == KEYS,
      "the undo of the paste onto the keyframes left %r, not %r" % (key_frames(choice), KEYS))
check_kept_option("the undo of the paste in the Curve Editor")

show_tab("DopeSheetEditor")
click_tree_item(TREE, row)  # selects its keyframes
NatronGuiTest.sendKey(DS, "Ctrl+C")
click_tree_item(TREE, row)  # the destination
n = undo_index(DS)
NatronGuiTest.sendKey(DS, "Ctrl+Shift+V")
wait_idle()
check(undo_index(DS) == n + 1, "the paste onto the keyframes is one undo command: %r" % NatronGuiTest.getUndoStack(DS))
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()
check(key_frames(choice) == KEYS,
      "the undo of the paste onto the keyframes left %r, not %r" % (key_frames(choice), KEYS))
check_kept_option("the undo of the paste in the Dope Sheet")

# the options come back, in another order: each keyframe gets its option, c too
choice.setOptions([ALL[2], ALL[0], ALL[1]])
wait_idle()
got = [choice.getValueIDAtTime(t) for t in (10, 20, 30)]
check(got == ["a", "c", "b"], "after the undos, the keyframes have the options %r, not a, c, b" % (got,))
gen.destroy()
