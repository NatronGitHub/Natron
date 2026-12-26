# Regression test for https://github.com/NatronGitHub/Natron/issues/2613 and
# https://github.com/NatronGitHub/Natron/issues/3156: two Roto shapes are selected together, A first (the Roto node's
# Opacity shows A's animation, with keyframes at 1 and 10) and B, which keeps its own Opacity (0.7, not animated).
# The issue's own steps, a drag of A's keyframe in the Curve Editor, edit A's parameter, not the node's: B keeps its
# own value through the drag, its undo and its redo. The node's Opacity shows A's moved keyframe at once
# (https://github.com/NatronGitHub/Natron/issues/3142: it kept the curve from before the drag).
# An expression set on the node's Opacity, from a script or with Set expression... in its menu (SetExpressionCommand),
# goes to the parameter of each selected shape, where it is evaluated with the shape, and each keeps it when it is
# deselected, with its own value under it, as in the reference host (#3156). The undos of Set expression... and Clear
# expression give each shape its own value and expression back: they left B with the node's former value, A's
# animation (#2613); the redo and a second undo change them the same way. (A drag of a group's clip in the Dope Sheet
# no longer edits the Roto node's parameters: test_dope_sheet_group_roto_keys.py.)
# The reads print no error: before https://github.com/NatronGitHub/Natron/issues/3141 the shapes got a copy of the
# node's expression that Python ran as a function call at each evaluation (Tests/CMakeLists.txt fails this test on its
# error message).
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

ROTO = "fr.inria.built-in.Roto"
CE = "curveEditor"  # the curves, in curve coordinates (time, value)
CE_TREE = "CurveEditorTree"
FRAMES = (1, 3, 5, 8, 10, 12, 15, 20)

require_plugin("net.sf.openfx.RotoPlugin")


def make_shapes(node):
    """Two shapes of the Roto node: A's opacity animated (0.3 at 1, 0.5 at 10), B's 0.7."""
    context = node.getRotoContext()
    a = context.createRectangle(100., 100., 50., 1)
    b = context.createRectangle(200., 100., 50., 1)
    check(a is not None and b is not None, "createRectangle() failed")
    a.getOpacityParam().setValueAtTime(0.3, 1)
    a.getOpacityParam().setValueAtTime(0.5, 10)
    b.getOpacityParam().set(0.7)
    return a, b


def values(shape):
    """The opacity of shape at each of FRAMES."""
    p = shape.getOpacityParam()
    return [p.getValueAtTime(t) for t in FRAMES]


def expressions(shapes):
    """The expressions of the opacities of the shapes."""
    return [shape.getOpacityParam().getExpression(0)[0] for shape in shapes]


def check_no_expression(shapes, what):
    """The parameters of the shapes have no expression."""
    check(expressions(shapes) == [""] * len(shapes),
          "after %s, the opacities of the shapes have the expressions %r" % (what, expressions(shapes)))


def check_values(a, b, a0, b0, what, exprs=("", "")):
    """After what, the opacities of the shapes A and B are a0 and b0, and their expressions exprs."""
    check(values(a) == a0, "after %s, A's opacity is %r, not %r" % (what, values(a), a0))
    check(values(b) == b0, "after %s, B's opacity is %r, not its own %r" % (what, values(b), b0))
    check(expressions((a, b)) == list(exprs),
          "after %s, the expressions of A and B are %r, not %r" % (what, expressions((a, b)), list(exprs)))


def check_undo_redo(a, b, a0, b0, exprs0, exprs1, undo_target, what):
    """After the edit what of the node's Opacity, A and B selected, which had the opacities a0 and b0 and the
    expressions exprs0: they have the expressions exprs1, and B a new value. The undo (on undo_target) gives each
    shape its value and expression back, the redo the edit's again, and a second undo gives them back again."""
    a1, b1 = values(a), values(b)
    check(b1 != b0, "%s left B's opacity %r" % (what, b1))
    check(expressions((a, b)) == list(exprs1),
          "after %s, the expressions of A and B are %r, not %r" % (what, expressions((a, b)), list(exprs1)))
    n = undo_index(undo_target)
    undo(undo_target)
    check(undo_index(undo_target) == n - 1, "the undo of %s undid no command" % what)
    check_values(a, b, a0, b0, "the undo of " + what, exprs0)
    redo(undo_target)
    check_values(a, b, a1, b1, "the redo of " + what, exprs1)
    undo(undo_target)
    check(undo_index(undo_target) == n - 1, "the second undo of %s undid no command" % what)
    check_values(a, b, a0, b0, "the second undo of " + what, exprs0)


def opacity_menu(item):
    """Choose item in the right-click menu of the Opacity field of the open Roto panel."""
    fields = param_widgets("opacity", "SpinBox")
    check(len(fields) == 1, "the Opacity fields of the open panels: %r" % fields)
    NatronGuiTest.clearDialogLog()
    context_menu(fields[0], item)
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["answer"] == item, "the menu of Opacity did not run %r: %r" % (item, log))


roto = app.createNode(ROTO)
check(roto is not None, "createNode(%s) failed" % ROTO)
a, b = make_shapes(roto)
opacity = roto.getParam("opacity")
panel = roto.getScriptName()
open_settings_panel(roto)
select_roto_shapes(roto, [a, b])
check(opacity.getNumKeys(0) == 2,
      "the node's Opacity does not show A's animation: %d keyframes" % opacity.getNumKeys(0))
a0, b0 = values(a), values(b)
check(b0 == [0.7] * len(FRAMES) and a0 != b0, "the opacities of A and B are %r and %r" % (a0, b0))

# the issue's steps: a drag of A's keyframe at 10 to 15 in the Curve Editor, A and B selected
show_tab("CurveEditor")
click_tree_item(CE_TREE, "%s/%s/%s" % (roto.getLabel(), a.getLabel(), a.getOpacityParam().getLabel()))
NatronGuiTest.sendKey(CE, "A")  # frame the curve
wait_idle()
n = undo_index(CE)
NatronGuiTest.drag(CE, 10, 0.5, 15, 0.5, steps=10)
wait_idle()
check(undo_index(CE) == n + 1, "the drag is not one undo command: %r" % (NatronGuiTest.getUndoStack(CE),))
moved = values(a)
times = [t for t, _ in key_frames(a.getOpacityParam())]
check(times == [1.0, 15.0], "the drag left A's keyframes at %r" % (times,))
check(values(b) == b0, "after the drag of A's keyframe, B's opacity is %r, not its own %r" % (values(b), b0))
# the node's Opacity, which A follows, has A's moved curve: at 10 it is between the keyframes at 1 and 15, not the
# 0.5 of the keyframe that was there (#3142)
for what, value in (("A's opacity", values(a)[FRAMES.index(10)]), ("the node's Opacity", opacity.getValueAtTime(10))):
    check(0.3 < value < 0.5, "after the drag of A's keyframe, %s at 10 is %r, not between 0.3 and 0.5" % (what, value))
check([opacity.getValueAtTime(t) for t in FRAMES] == moved,
      "after the drag of A's keyframe, the node's Opacity is %r, not A's %r"
      % ([opacity.getValueAtTime(t) for t in FRAMES], moved))
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check_values(a, b, a0, b0, "the undo of the drag of A's keyframe")
check([opacity.getValueAtTime(t) for t in FRAMES] == a0, "after the undo of the drag of A's keyframe, the node's "
      "Opacity is %r, not A's %r" % ([opacity.getValueAtTime(t) for t in FRAMES], a0))
redo(CE)
check_values(a, b, moved, b0, "the redo of the drag of A's keyframe")
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check_values(a, b, a0, b0, "the second undo of the drag of A's keyframe")
show_tab("nodeGraph")  # the main node graph again

# Set expression... on the node's Opacity, in the expression dialog
opacity_menu("Set expression...")
dialogs = find_widgets(lambda w: w.metaObject().className() == "Natron::EditExpressionDialog" and w.isVisible())
check(len(dialogs) == 1, "expression dialogs: %d" % len(dialogs))
edits = [w for w in dialogs[0].findChildren(QtWidgets.QWidget)
         if w.metaObject().className() == "Natron::InputScriptTextEdit"]
check(len(edits) == 1, "the expression field of the dialog: %r" % edits)
edits[0].setPlainText("0.25")
buttons = [w for w in dialogs[0].findChildren(QtWidgets.QPushButton) if w.text().replace("&", "") in ("OK", "Ok")]
check(len(buttons) == 1, "the OK button of the expression dialog: %r" % [w.text() for w in buttons])
buttons[0].click()
wait_idle()
check(opacity.getExpression(0)[0] == "0.25", "the expression of Opacity: %r" % (opacity.getExpression(0)[0],))
check(undo_action_text() == "Undo Set expression", "the undo step of Set expression: %r" % undo_action_text())
check(values(b) == [0.25] * len(FRAMES), "after Set expression, B's opacity is %r" % (values(b),))
check_undo_redo(a, b, a0, b0, ("", ""), ("0.25", "0.25"), panel, "Set expression")

# Clear expression: only A selected, a script sets an expression on the node's Opacity, which goes to A, and one on
# B's Opacity, 0.6; then B is selected too. Clear expression removes both, and its undo gives each its own back
select_roto_shapes(roto, [a])
opacity.setExpression("0.25", False)
check(b.getOpacityParam().setExpression("0.6", False), "the expression 0.6 on B")
wait_idle()
select_roto_shapes(roto, [a, b])
a0, b0 = values(a), values(b)
check(a0 == [0.25] * len(FRAMES) and b0 == [0.6] * len(FRAMES), "the opacities of A and B are %r and %r" % (a0, b0))
check(opacity.getExpression(0)[0] == "0.25", "the node's Opacity shows %r, not A's expression"
      % (opacity.getExpression(0)[0],))
opacity_menu("Clear expression")
check(opacity.getExpression(0)[0] == "", "Clear expression left %r" % (opacity.getExpression(0)[0],))
check(undo_action_text() == "Undo Clear expression", "the undo step of Clear expression: %r" % undo_action_text())
check_undo_redo(a, b, a0, b0, ("0.25", "0.6"), ("", ""), panel, "Clear expression")
close_settings_panel(roto)

# a script sets an expression on the Opacity of a Roto node with two shapes selected: each shape gets it, and keeps it
# when deselected, and its own value under it: A its keyframes, B its own 0.7, which the expression doesn't link to the
# node's Opacity (#3156); the node's Opacity then shows the expression of B selected alone
roto = app.createNode(ROTO)
check(roto is not None, "createNode(%s) failed" % ROTO)
a, b = make_shapes(roto)
opacity = roto.getParam("opacity")
open_settings_panel(roto)
select_roto_shapes(roto, [a, b])
a0 = values(a)
b0 = values(b)
opacity.setExpression("0.25", False)
wait_idle()
check([opacity.getValueAtTime(t) for t in FRAMES] == [0.25] * len(FRAMES),
      "the node's Opacity with the expression 0.25 is %r" % ([opacity.getValueAtTime(t) for t in FRAMES],))


def check_expression(shapes, what):
    """The opacity of each shape has its own expression 0.25, and its value."""
    for shape in shapes:
        expr = shape.getOpacityParam().getExpression(0)[0]
        check(expr == "0.25", "after %s, the opacity of %s has the expression %r" % (what, shape.getLabel(), expr))
        check(values(shape) == [0.25] * len(FRAMES),
              "after %s, the opacity of %s is %r" % (what, shape.getLabel(), values(shape)))


check_expression((a, b), "the expression set on the node's Opacity")
select_roto_shapes(roto, [])
check_expression((a, b), "the deselection of the shapes")
check(a.getOpacityParam().getNumKeys(0) == 2,
      "after the deselection, A has %d keyframes under its expression" % a.getOpacityParam().getNumKeys(0))
for shape, own in ((a, a0), (b, b0)):
    under = [shape.getOpacityParam().curve(t, 0) for t in FRAMES]
    check(under == own, "after the deselection, the curve of %s under its expression is %r, not its own %r"
          % (shape.getLabel(), under, own))
select_roto_shapes(roto, [b])
check(opacity.getExpression(0)[0] == "0.25",
      "B selected alone, the node's Opacity has the expression %r" % (opacity.getExpression(0)[0],))
# the expression removed from the node's Opacity, A and B selected: removed from both, which have their own values
select_roto_shapes(roto, [a, b])
opacity.setExpression("", False)
wait_idle()
select_roto_shapes(roto, [])
check_no_expression((a, b), "the removal of the node's expression")
for shape, own in ((a, a0), (b, b0)):
    check(values(shape) == own, "after the removal of the node's expression, the opacity of %s is %r, not %r"
          % (shape.getLabel(), values(shape), own))
close_settings_panel(roto)
