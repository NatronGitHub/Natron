# Regression test of the Dope Sheet undo commands on the keyframes of a Choice param whose option is missing: a keyframe
# keeps its option while the menu doesn't have it (KnobChoice), and gets it back when the options come back. The undo
# of a deletion (which sets the keyframe again) and the undo of a scale (which clones the old curve) lost the kept
# option, so that the keyframe kept its index and got the option at that index. The undo commands now record the kept
# options before the edit and restore them after it (ChoiceKeyframeOptionStates). The Curve Editor commands do the same;
# this test runs the Dope Sheet ones.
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
gen.refreshUserParamsGUI()
open_settings_panel(gen)
show_tab("DopeSheetEditor")
# the frame range of the timeline (the sync button), which shows the first frames
click("viewerTripleSync", 5, 5)
click("viewerTripleSync", 5, 5)
wait_idle()
row = "%s/%s" % (gen.getLabel(), choice.getLabel())
y = NatronGuiTest.getTreeItemPosition(TREE, row)[1]
KEYS = key_frames(choice)
check([t for t, _ in KEYS] == [10.0, 20.0, 30.0], "the keyframes are %r" % (KEYS,))

# a box selection around the keyframe at 20, Backspace, and its undo
n = undo_index(DS)
NatronGuiTest.drag(DS, 15, y - 4, 25, y + 4, steps=10)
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

# the options come back, in another order: each keyframe gets its option, c too
choice.setOptions([ALL[2], ALL[0], ALL[1]])
wait_idle()
got = [choice.getValueIDAtTime(t) for t in (10, 20, 30)]
check(got == ["a", "c", "b"], "after the undos, the keyframes have the options %r, not a, c, b" % (got,))
gen.destroy()
