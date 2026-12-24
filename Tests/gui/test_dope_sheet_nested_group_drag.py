# Regression test: a drag of the clip of a group in the Dope Sheet moves the keyframes of the nodes inside it, and
# those of the nodes of a group inside it, by the same time. The nodes of the inner group moved twice as far: the drag
# walked the group's nodes recursively, and also moved each inner group again (DSMoveKeysAndNodesCommand,
# moveGroupNode()). The undo, the redo and a second undo move them back, again and back once more.
# The redo moves the keyframes by the drag's whole distance at once (the drag moved them in small steps): a keyframe
# exactly that distance before another one replaced it, and the redo lost a keyframe. The keyframes move from the
# last one when they move later, from the first one when they move earlier.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

GROUP = "fr.inria.built-in.Group"
DS = "dopeSheetEditor"  # the keyframe view of the Dope Sheet: x is a time, y the row y (getTreeItemPosition)
DS_TREE = "DopeSheetHierarchy"

DT = 5

require_plugin(GENERATOR)


def animated_generator(group):
    """A generator in group, its parameter "par" animated: 1 at 1, 2 at 6 (DT later), 3 at 10."""
    node = app.createNode(GENERATOR, -1, group)
    check(node is not None, "createNode(%s) in %s failed" % (GENERATOR, group.getScriptName()))
    node.getParam("par").setValueAtTime(1.0, 1)
    node.getParam("par").setValueAtTime(2.0, 1 + DT)
    node.getParam("par").setValueAtTime(3.0, 10)
    return node


def times(node):
    return [t for t, _ in key_frames(node.getParam("par"))]


outer = app.createNode(GROUP)
check(outer is not None, "createNode(Group) failed")
inner = app.createNode(GROUP, -1, outer)
check(inner is not None, "createNode(Group) in the group failed")
gen_outer = animated_generator(outer)
gen_inner = animated_generator(inner)
open_settings_panel(outer)
open_panel_in_group(outer.getScriptName(), gen_outer)
open_panel_in_group(outer.getScriptName(), inner)
open_panel_in_group(outer.getScriptName() + "." + inner.getScriptName(), gen_inner)

show_tab("DopeSheetEditor")
NatronGuiTest.sendKey(DS, "Ctrl+A")
NatronGuiTest.sendKey(DS, "F")  # frame the keyframes
wait_idle()
clip = NatronGuiTest.getDopeSheetClip(outer.getScriptName())
check(clip is not None and clip[0] <= 1 and clip[1] >= 10, "the clip of the outer group is %r" % (clip,))
y = NatronGuiTest.getTreeItemPosition(DS_TREE, outer.getLabel())[1]
middle = (clip[0] + clip[1]) / 2.0
click(DS, clip[1] + 20, y)  # no selection
n = undo_index(DS)
NatronGuiTest.drag(DS, middle, y, middle + DT, y, steps=10)
wait_idle()
check(undo_index(DS) == n + 1, "the drag is not one undo command: %r" % (NatronGuiTest.getUndoStack(DS),))
moved = times(gen_outer)
check(moved == [1.0 + DT, 1.0 + 2 * DT, 10.0 + DT], "the drag moved the keyframes of the outer group's node to %r"
      % (moved,))
check(times(gen_inner) == moved, "the drag moved the keyframes of the inner group's node to %r, not %r as those of "
      "the outer group's node" % (times(gen_inner), moved))


def check_times(expected, what):
    for node in (gen_outer, gen_inner):
        check(times(node) == expected, "after %s of the drag, the keyframes of %s are at %r, not %r"
              % (what, node.getScriptName(), times(node), expected))


undo(DS)
check_times([1.0, 1.0 + DT, 10.0], "the undo")
redo(DS)
check_times(moved, "the redo")
undo(DS)
check_times([1.0, 1.0 + DT, 10.0], "the second undo")
