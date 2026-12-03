# Functional test of the curves shown by the Curve Editor (#2316, https://github.com/NatronGitHub/Natron/issues/2316):
# a click on a parameter row shows its curve, a click on the node row shows the curves of all its animated
# parameters, and a click near a shown curve selects it (its name is shown under the view); an expression
# is shown as a curve, and the expression field under the view edits it (undoable); Ctrl+C copies the
# selected keyframes and Ctrl+V pastes them to the selected curve (undoable); "F" frames the selected curve.
import NatronGuiTest
from natrontest import *

CE = "curveEditor"
TREE = "CurveEditorTree"

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
node = gen.getLabel()
name = gen.getScriptName()
par = gen.getParam("par")
fps = gen.getParam("fps")  # a positive fps is the output frame rate: keep it positive
for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
    par.setValueAtTime(v, t)
fps.setValueAtTime(5.0, 50)

open_settings_panel(gen)
show_tab("CurveEditor")
curve_name = find_widget("CurveEditorCurveName")
expression = find_widget("CurveEditorExpression")

# only par is shown: a click on the line of fps (constant 5) does not select it
click_tree_item(TREE, "%s/%s" % (node, par.getLabel()))
NatronGuiTest.sendKey(CE, "A")  # frame all: par and its keyframes
wait_idle()
check(is_visible_in(CE, 20, 3.0) and is_visible_in(CE, 28, par.getValueAtTime(28)), "Frame All does not show the curve of par")
check(curve_name.text() == "No curve selected", "before a click on a curve, the name is %r" % curve_name.text())
click(CE, 28, par.getValueAtTime(28))
check(curve_name.text() == name + ".par", "a click on the curve of par selected %r" % curve_name.text())
click(CE, 28, 5.0)  # where fps would be: it is not shown
check(curve_name.text() == name + ".par", "a click where the hidden curve of fps is selected %r" % curve_name.text())

# the node row shows all the curves of the node; "A" frames them all
click_tree_item(TREE, node)
NatronGuiTest.sendKey(CE, "A")
wait_idle()
for t, v in ((10, 1.0), (20, 3.0), (50, 5.0)):
    check(is_visible_in(CE, t, v), "after Frame All, (%g, %g) is not shown" % (t, v))
click(CE, 45, 5.0)
check(curve_name.text() == name + ".fps", "a click on the curve of fps selected %r" % curve_name.text())

# copy the keyframes of par at 10 and 20 (a box selection), paste them to the selected curve fps
NatronGuiTest.drag(CE, 5, 0.2, 22, 3.6, steps=10)
sel = NatronGuiTest.getCurveEditorSelection()
check(sorted((k["curve"], k["time"]) for k in sel) == [("par", 10.0), ("par", 20.0)],
      "the box selection is %r" % (sel,))
NatronGuiTest.sendKey(CE, "Ctrl+C")
click(CE, 45, 5.0)  # select fps (and no keyframe)
check(curve_name.text() == name + ".fps", "a click on the curve of fps selected %r" % curve_name.text())
n = undo_index(CE)
NatronGuiTest.sendKey(CE, "Ctrl+V")
wait_idle()
check(key_frames(fps) == [(10.0, 1.0), (20.0, 3.0), (50.0, 5.0)], "Ctrl+V pasted %r to fps" % key_frames(fps))
check(key_frames(par) == [(10.0, 1.0), (20.0, 3.0), (30.0, 1.0)], "Ctrl+V changed par: %r" % key_frames(par))
check(undo_index(CE) == n + 1, "the paste is one undo command")
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check(key_frames(fps) == [(50.0, 5.0)], "undoing the paste left %r" % key_frames(fps))
redo(CE)
check(key_frames(fps) == [(10.0, 1.0), (20.0, 3.0), (50.0, 5.0)], "redoing the paste left %r" % key_frames(fps))
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()

# the expression field edits the expression of the selected curve
click(CE, 40, 1.0)
check(curve_name.text() == name + ".par", "a click on the curve of par selected %r" % curve_name.text())
check(expression.text() == "", "par has no expression, but the field shows %r" % expression.text())
n = undo_index(CE)
expression.setText("frame / 10 + 1")
NatronGuiTest.sendKey("CurveEditorExpression", "Return")
wait_idle()
check(par.getExpression(0)[0] == "frame / 10 + 1", "the expression field set %r" % (par.getExpression(0),))
check(abs(par.getValueAtTime(35) - 4.5) < 1e-6, "with the expression, par at 35 is %r" % par.getValueAtTime(35))
check(undo_index(CE) == n + 1, "setting the expression is one undo command")
# the curve of the expression of par is drawn (with the curve of its keyframes): a click on it at 35 (4.5, away
# from the keyframes' curve, 1) selects it
click(CE, 45, 5.0)  # fps first
click(CE, 35, 4.5)
check(curve_name.text() == name + ".par", "a click on the expression curve of par at (35, 4.5) selected %r" % curve_name.text())
check(expression.text() == "frame / 10 + 1", "the expression field shows %r" % expression.text())
# (the clicks took the focus from the expression field, which emits editingFinished() again: no new command)
check(undo_index(CE) == n + 1, "the expression field made more than one undo command: %r" % NatronGuiTest.getUndoStack(CE))
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check(par.getExpression(0)[0] == "", "undoing the expression left %r" % (par.getExpression(0),))
check(key_frames(par) == [(10.0, 1.0), (20.0, 3.0), (30.0, 1.0)], "undoing the expression left %r" % key_frames(par))

# an expression on a parameter without keyframes gives it a row and a curve
fps.removeAnimation(0)
wait_idle()
try:
    NatronGuiTest.getTreeItemPosition(TREE, "%s/%s" % (node, fps.getLabel()))
    raise AssertionError("fps has no keyframe and no expression, but it has a row")
except ValueError:
    pass
fps.setExpression("frame + 2", False, 0)
wait_idle()
click_tree_item(TREE, "%s/%s" % (node, fps.getLabel()))
NatronGuiTest.sendKey(CE, "F")  # frame the selected curve
wait_idle()
check(is_visible_in(CE, 20, 22.0), "F did not frame the expression curve of fps")
click(CE, 20, 22.0)
check(curve_name.text() == name + ".fps", "a click on the expression curve of fps at (20, 22) selected %r" % curve_name.text())
check(expression.text() == "frame + 2", "the expression field shows %r" % expression.text())
