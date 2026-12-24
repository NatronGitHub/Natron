# Regression test for https://github.com/NatronGitHub/Natron/issues/2823: the undo stacks of the Curve Editor and
# of the Dope Sheet outlived a project reset (New Project, Close Project, opening a project in the same window).
# Their commands hold the curves and keyframes of the closed project's nodes, so Edit > Undo in the new project
# acted on nodes that no longer exist. A keyframe edit in each editor adds a command to its stack; after
# app.resetProject() both stacks are empty, and Ctrl+Z in each editor changes nothing.
import NatronGuiTest
from natrontest import *

CE = "curveEditor"  # the curves, in curve coordinates (time, value)
DS = "dopeSheetEditor"  # the keyframes: x is a time, y the y of a row (getTreeItemPosition)

require_plugin(GENERATOR)

gen = app.createNode(GENERATOR)
name = gen.getScriptName()
par = gen.getParam("par")
for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
    par.setValueAtTime(v, t)
open_settings_panel(gen)

# the Curve Editor: a double click on the curve adds a keyframe (one command)
show_tab("CurveEditor")
click_tree_item("CurveEditorTree", "%s/%s" % (gen.getLabel(), par.getLabel()))
NatronGuiTest.sendKey(CE, "A")
wait_idle()
n = undo_index(CE)
double_click(CE, 15, par.getValueAtTime(15))
wait_idle()
check(undo_index(CE) == n + 1 and par.getNumKeys(0) == 4,
      "the double click did not add a keyframe: %r" % (NatronGuiTest.getUndoStack(CE),))

# the Dope Sheet: a drag of the keyframe at 20 to 25 (one command)
show_tab("DopeSheetEditor")
par_y = NatronGuiTest.getTreeItemPosition("DopeSheetHierarchy", "%s/%s" % (gen.getLabel(), par.getLabel()))[1]
NatronGuiTest.sendKey(DS, "Ctrl+A")
NatronGuiTest.sendKey(DS, "F")
wait_idle()
click(DS, 50, par_y)  # clears the selection
wait_idle()
n = undo_index(DS)
NatronGuiTest.drag(DS, 20, par_y, 25, par_y, steps=10)
wait_idle()
check(undo_index(DS) == n + 1, "the drag did not move the keyframe: %r" % (NatronGuiTest.getUndoStack(DS),))

NatronGuiTest.setDialogAnswers(["discard"])  # "Save changes?"
check(app.resetProject(), "resetProject() failed")
wait_idle()
check(app.getNode(name) is None, "the node is still in the project after resetProject()")
for editor in (CE, DS):
    stack = NatronGuiTest.getUndoStack(editor)
    check(stack["commands"] == [] and stack["index"] == 0,
          "the undo stack of %s outlived the project reset: %r" % (editor, stack))

# the new project: Ctrl+Z in each editor has nothing to undo (it acted on the closed project's keyframes)
gen = app.createNode(GENERATOR)
par = gen.getParam("par")
for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
    par.setValueAtTime(v, t)
keys = key_frames(par)
for tab, editor in (("CurveEditor", CE), ("DopeSheetEditor", DS)):
    show_tab(tab)
    NatronGuiTest.sendKey(editor, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == keys, "Ctrl+Z in %s changed the new project's keyframes: %r" % (editor, key_frames(par)))
