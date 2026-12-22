# Properties panel (#2316, https://github.com/NatronGitHub/Natron/issues/2316): the right-click menu of a
# parameter, as the user uses it: Set Key and Remove Key (and the key that typing a value adds to an animated
# parameter), Remove animation, Copy Link and Paste Link, Unlink, Remove Alias link, Set expression... in the
# expression dialog, Clear expression and Reset to default, each with its undo and redo in the panel. Typing in the
# expression dialog prints no Python traceback.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode("fr.inria.built-in.Group")
check(node is not None, "createNode(Group) failed")
panel = node.getScriptName()
anim = node.createDoubleParam("tAnim", "Animated")
src = node.createDoubleParam("tSrc", "Source")
dst = node.createDoubleParam("tDst", "Target")
expr = node.createDoubleParam("tExpr", "Expression")
reset = node.createDoubleParam("tReset", "Reset")
alias_master = node.createDoubleParam("tAliasMaster", "AliasMaster")
alias = node.createDoubleParam("tAlias", "Alias")
expr2 = node.createDouble2DParam("tExpr2", "Expression2D")
reset.setDefaultValue(0.5)
reset.restoreDefaultValue()
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")


def field(param_name):
    boxes = param_widgets(param_name, "SpinBox")
    check(len(boxes) == 1, "%s: %d spin boxes" % (param_name, len(boxes)))
    return boxes[0]


def menu(param_name, item):
    """Right-click the field of a parameter and choose item; fail if the menu has no such item."""
    NatronGuiTest.clearDialogLog()
    context_menu(field(param_name), item)
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["type"] == "menu" and log[0]["answer"] == item,
          "the menu of %s did not run %r: %r" % (param_name, item, log))


# Set Key at the current frame, then typing at another frame adds a key there (the parameter is animated)
app.timelineSetTime(1)
wait_idle()
set_field(field("tAnim"), "1")
menu("tAnim", "Set Key")
check(anim.getIsAnimated(0) and anim.getNumKeys(0) == 1, "Set Key: animated %r, %d keys" % (anim.getIsAnimated(0),
      anim.getNumKeys(0)))
check(undo_action_text() == "Undo Add keyframe", "the undo step of Set Key: %r" % undo_action_text())
undo(panel)
check(not anim.getIsAnimated(0), "undo of Set Key: %d keys" % anim.getNumKeys(0))
redo(panel)
check(anim.getNumKeys(0) == 1, "redo of Set Key: %d keys" % anim.getNumKeys(0))
app.timelineSetTime(11)
wait_idle()
set_field(field("tAnim"), "3")
check(anim.getNumKeys(0) == 2 and anim.getKeyIndex(11, 0) >= 0,
      "typing at frame 11 did not add a key: %d keys" % anim.getNumKeys(0))
check_close(anim.getValueAtTime(6), 2.0, 1e-6, "the interpolated value at frame 6")
# Remove Key at the current frame, then Remove animation
menu("tAnim", "Remove Key")
check(anim.getNumKeys(0) == 1 and anim.getKeyIndex(11, 0) < 0, "Remove Key at 11: %d keys" % anim.getNumKeys(0))
undo(panel)
check(anim.getNumKeys(0) == 2, "undo of Remove Key: %d keys" % anim.getNumKeys(0))
redo(panel)
check(anim.getNumKeys(0) == 1 and anim.getKeyIndex(11, 0) < 0, "redo of Remove Key: %d keys" % anim.getNumKeys(0))
undo(panel)
menu("tAnim", "Remove animation")
check(not anim.getIsAnimated(0), "Remove animation: %d keys" % anim.getNumKeys(0))
undo(panel)
check(anim.getNumKeys(0) == 2, "undo of Remove animation: %d keys" % anim.getNumKeys(0))
redo(panel)
check(not anim.getIsAnimated(0), "redo of Remove animation: %d keys" % anim.getNumKeys(0))
undo(panel)
app.timelineSetTime(1)
wait_idle()

# Copy Link on the source, Paste Link on the target: the target follows the source; Unlink stops it
set_field(field("tSrc"), "2")
set_field(field("tDst"), "7")
menu("tSrc", "Copy/Copy Link")
menu("tDst", "Paste Link")
check_close(dst.get(), 2.0, 1e-9, "the linked target")
set_field(field("tSrc"), "4")
check_close(dst.get(), 4.0, 1e-9, "the linked target after editing the source")
undo(panel)  # the edit of the source
undo(panel)  # the link: the target gets its value back (the source is 2 again)
check_close(dst.get(), 7.0, 1e-9, "undo of Paste Link: the target does not have its value before the link back")
redo(panel)  # the link again (a new edit would clear the redo stack)
check_close(dst.get(), 2.0, 1e-9, "redo of Paste Link")
set_field(field("tSrc"), "5")
check_close(dst.get(), 5.0, 1e-9, "redo of Paste Link: the target follows the source")
# Unlink, its undo and redo (the source is set from Python between them: an edit in the panel would clear the redo)
menu("tDst", "Unlink from %s.tSrc" % node.getScriptName())
src.set(6.0)
wait_idle()
check_close(dst.get(), 5.0, 1e-9, "Unlink: the target keeps the value it had from the source")
check(undo_action_text() == "Undo Unlink Target", "the undo step of Unlink: %r" % undo_action_text())
undo(panel)
check_close(dst.get(), 6.0, 1e-9, "undo of Unlink: the target follows the source again")
redo(panel)
src.set(6.5)
wait_idle()
check_close(dst.get(), 6.0, 1e-9, "redo of Unlink: the target keeps the value it had from the source")

# Remove Alias link (the same menu item, on an alias), its undo and redo
alias_master.set(3.0)
check(alias_master.setAsAlias(alias), "setAsAlias() failed")  # alias follows alias_master
wait_idle()
check_close(alias.get(), 3.0, 1e-9, "the alias")
menu("tAlias", "Remove Alias link from %s.tAliasMaster" % node.getScriptName())
check(undo_action_text() == "Undo Remove Alias link of Alias", "the undo step of Remove Alias link: %r"
      % undo_action_text())
alias_master.set(4.0)
wait_idle()
check_close(alias.get(), 3.0, 1e-9, "Remove Alias link: the parameter keeps the value it had from its master")
undo(panel)
check_close(alias.get(), 4.0, 1e-9, "undo of Remove Alias link: the alias follows again")
redo(panel)
alias_master.set(5.0)
wait_idle()
check_close(alias.get(), 4.0, 1e-9, "redo of Remove Alias link: the parameter keeps the value it had from its master")
# the same from the menu of the master ("Remove alias link"): an undo step of the master's panel (after another
# step, which an Undo would undo instead if it were none)
set_field(field("tReset"), "2")
check(alias_master.setAsAlias(alias), "setAsAlias() failed")
wait_idle()
check_close(alias.get(), 5.0, 1e-9, "the alias again")
menu("tAliasMaster", "Remove alias link")
check(undo_action_text() == "Undo Remove Alias link of Alias", "the undo step of Remove alias link of the master: %r"
      % undo_action_text())
alias_master.set(6.0)
wait_idle()
check_close(alias.get(), 5.0, 1e-9, "Remove alias link of the master: the alias keeps the value it had from it")
undo(panel)
check_close(alias.get(), 6.0, 1e-9, "undo of Remove alias link of the master: the alias follows again")
redo(panel)
alias_master.set(7.0)
wait_idle()
check_close(alias.get(), 6.0, 1e-9, "redo of Remove alias link of the master: the alias keeps the value it had")


# Set expression... opens the expression dialog: type the expression, OK
def expression_dialog():
    dialogs = find_widgets(lambda w: w.metaObject().className() == "Natron::EditExpressionDialog" and w.isVisible())
    check(len(dialogs) == 1, "expression dialogs: %d" % len(dialogs))
    return dialogs[0]


menu("tExpr", "Set expression...")
dialog = expression_dialog()
edits = [w for w in dialog.findChildren(QtWidgets.QWidget)
         if w.metaObject().className() == "Natron::InputScriptTextEdit"]
check(len(edits) == 1, "the expression field of the dialog: %r" % edits)
# a text that fails: the dialog shows its error, which is not printed (only what the dialog prints is checked below)
NatronGuiTest.clearStderrText()
type_text(edits[0], "natronTestNoSuch.get()")
results = [w for w in dialog.findChildren(QtWidgets.QWidget)
           if w.metaObject().className() == "Natron::OutputScriptTextEdit"]
check(len(results) == 1, "the result field of the dialog: %r" % results)
shown = results[0].toPlainText()
check("ERROR" in shown and "natronTestNoSuch" in shown, "the dialog shows %r for a text that fails" % shown)
edits[0].clear()
QtCore.QCoreApplication.processEvents()
type_text(edits[0], "thisNode.tSrc.get() * 10")
buttons = [b for b in dialog.findChildren(QtWidgets.QPushButton)
           if b.text().replace("&", "") in ("OK", "Ok")]
check(len(buttons) == 1,
      "the OK button of the expression dialog: %r" % [b.text() for b in dialog.findChildren(QtWidgets.QPushButton)])
buttons[0].click()
wait_idle()
check(expr.getExpression(0)[0] == "thisNode.tSrc.get() * 10",
      "the expression of tExpr: %r" % (expr.getExpression(0)[0],))
check_close(expr.get(), src.get() * 10, 1e-9, "the value of the expression")
# the dialog checks the text at each keystroke, and shows its error: "t", "th"... are not printed
check_no_traceback("typing the expression in the dialog")
undo(panel)
check(expr.getExpression(0)[0] == "", "undo of Set expression: %r" % (expr.getExpression(0)[0],))
redo(panel)
check(expr.getExpression(0)[0] != "", "redo of Set expression")
menu("tExpr", "Clear expression")
check(expr.getExpression(0)[0] == "", "Clear expression: %r" % (expr.getExpression(0)[0],))
undo(panel)
check(expr.getExpression(0)[0] != "", "undo of Clear expression")
redo(panel)
check(expr.getExpression(0)[0] == "", "redo of Clear expression: %r" % (expr.getExpression(0)[0],))

# Reset to default
set_field(field("tReset"), "9")
menu("tReset", "Reset to default")
check_close(reset.get(), 0.5, 1e-9, "Reset to default")
undo(panel)
check_close(reset.get(), 9.0, 1e-9, "undo of Reset to default")
redo(panel)
check_close(reset.get(), 0.5, 1e-9, "redo of Reset to default")
# Reset to default of a parameter with an expression: its undo gives the expression back, as in Natron 2.5 (the undo
# keeps a copy of the parameter, which has no holder and so no expression: the command records the expressions)
expr.setExpression("thisNode.tSrc.get() * 3", False)
wait_idle()
menu("tExpr", "Reset to default")
check(expr.getExpression(0)[0] == "", "Reset to default left the expression %r" % (expr.getExpression(0)[0],))
undo(panel)
check(expr.getExpression(0)[0] == "thisNode.tSrc.get() * 3",
      "undo of Reset to default: the expression is %r" % (expr.getExpression(0)[0],))
check_close(expr.get(), src.get() * 3, 1e-9, "the value of the expression after the undo of Reset to default")
redo(panel)
check(expr.getExpression(0)[0] == "", "redo of Reset to default: the expression is %r" % (expr.getExpression(0)[0],))
# a parameter with two dimensions, each with an expression, the second one using ret: Reset to default of the second
# dimension clears its expression only, and of all the dimensions both; each undo gives the cleared ones back, with
# their ret flag, and leaves the other one as it was
EXPR0 = ("thisNode.tSrc.get() + 1", False)
EXPR1 = ("ret = thisNode.tSrc.get() * 2", True)


def expressions2():
    """The expression of each dimension of tExpr2, with its ret flag (False without an expression: a cleared
    expression keeps its flag, which nothing reads)."""
    return [(e, r) if e else ("", False) for e, r in (expr2.getExpression(d) for d in range(2))]


for item, cleared in (("Reset to default", [EXPR0, ("", False)]),
                      ("Reset to default (all dimensions)", [("", False), ("", False)])):
    expr2.setExpression(EXPR0[0], EXPR0[1], 0)
    expr2.setExpression(EXPR1[0], EXPR1[1], 1)
    wait_idle()
    check(expressions2() == [EXPR0, EXPR1], "the expressions of tExpr2: %r" % (expressions2(),))
    NatronGuiTest.clearDialogLog()
    # the field itself, not param_field(), which renames it: the menu reads its dimension from its name ("dim-1")
    fields = param_widgets("tExpr2", "SpinBox")
    check(len(fields) == 2, "tExpr2: %d spin boxes" % len(fields))
    context_menu(fields[1], item)
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["answer"] == item, "the menu of tExpr2 did not run %r: %r" % (item, log))
    check(expressions2() == cleared, "%s: the expressions of tExpr2 are %r" % (item, expressions2()))
    undo(panel)
    check(expressions2() == [EXPR0, EXPR1], "undo of %s: the expressions of tExpr2 are %r" % (item, expressions2()))
    check_close(expr2.getValue(1), src.get() * 2, 1e-9, "the second dimension after the undo of " + item)
    redo(panel)
    check(expressions2() == cleared, "redo of %s: the expressions of tExpr2 are %r" % (item, expressions2()))
    for d in range(2):
        expr2.setExpression("", False, d)
