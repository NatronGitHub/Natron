# Functional test of the Predefined curves of the Curve Editor's right-click menu (#2316,
# https://github.com/NatronGitHub/Natron/issues/2316): Negate, Reverse and Loop give the selected curve an
# expression of its own animation (Loop asks for the frame range to repeat); each is one undo step.
import NatronGuiTest
from natrontest import *

CE = "curveEditor"
TREE = "CurveEditorTree"

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
name = gen.getScriptName()
fps = gen.getParam("fps")  # the output frame rate when positive: a negated fps is ignored
for t, v in ((10, 2.0), (20, 6.0), (30, 4.0)):
    fps.setValueAtTime(v, t)

open_settings_panel(gen)
show_tab("CurveEditor")
click_tree_item(TREE, "%s/%s" % (gen.getLabel(), fps.getLabel()))
NatronGuiTest.sendKey(CE, "A")
wait_idle()
click(CE, 25, fps.getValueAtTime(25))  # select the curve
check(find_widget("CurveEditorCurveName").text() == name + ".fps", "the click did not select the curve of fps")


def menu(item, answers=()):
    NatronGuiTest.setDialogAnswers([item] + list(answers))
    click(CE, 25, fps.getValueAtTime(25), button="right")
    wait_idle()


def check_expression(values, what):
    got = [fps.getValueAtTime(t) for t in (10, 15, 20, 35)]
    check(all(abs(g - e) < 1e-6 for g, e in zip(got, values)), "%s: fps at 10, 15, 20, 35 is %r, expected %r"
          % (what, got, values))


plain = [fps.getValueAtTime(t) for t in (10, 15, 20, 35)]
n = undo_index(CE)



def undo_redo(values, what):
    """One undo command: undone (no expression) and redone."""
    check(undo_index(CE) == n + 1, "%s is not one undo command: %r" % (what, NatronGuiTest.getUndoStack(CE)))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(fps.getExpression(0)[0] == "", "undoing %s left the expression %r" % (what, fps.getExpression(0)))
    check_expression(plain, "after undoing " + what)
    redo(CE)
    check_expression(values, "after redoing " + what)
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check_expression(plain, "after undoing %s again" % what)


menu("Predefined/Negate")
check_expression([-v for v in plain], "Negate")
undo_redo([-v for v in plain], "Negate")

menu("Predefined/Reverse")
# curve(-frame): frames before the first keyframe have its value
check_expression([2.0, 2.0, 2.0, 2.0], "Reverse")
undo_redo([2.0, 2.0, 2.0, 2.0], "Reverse")


def loop_range(title, text, className):
    """The Loop dialog: repeat the frames 10 to 19."""
    for param, value in (("firstFrame", "10"), ("lastFrame", "19")):
        QtWidgets = qt_modules()[2]
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "the Loop dialog is not modal")
        field = dialog.findChild(QtWidgets.QWidget, param)
        check(field is not None, "no field %s in the Loop dialog" % param)
        if not isinstance(field, QtWidgets.QLineEdit):  # the container of the parameter's widgets: its spin box
            field = field.findChild(QtWidgets.QLineEdit)
        field.setText(value)
        field.returnPressed.emit()  # as the Return key does: the spin box takes its text
    return "ok"


menu("Predefined/Loop", [loop_range])
# frame 35 is frame 10 + (35 - 10) % 10 = 15
check_expression([plain[0], plain[1], plain[0], plain[1]], "Loop of 10-19")
undo_redo([plain[0], plain[1], plain[0], plain[1]], "Loop")
