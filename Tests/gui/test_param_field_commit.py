# Properties panel: what leaving a numeric field commits. A value typed in a field is never lost when the focus
# leaves it, whatever keys came after it; a field that shows its parameter's expression while it has the focus
# (#2790, https://github.com/NatronGitHub/Natron/issues/2790) commits nothing and adds no undo step when that text
# was not edited, and shows the value again; an edited expression, a typed number or an invalid expression commit
# as before. Fields of plain, animated, two-dimensional and linked parameters, and of a parameter with a Python
# expression that sets ret.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode("fr.inria.built-in.Group")
check(node is not None, "createNode(Group) failed")
panel = node.getScriptName()
plain = node.createDoubleParam("tPlain", "Plain")
other = node.createDoubleParam("tOther", "Other")
src = node.createDoubleParam("tSrc", "Source")
expr = node.createDoubleParam("tExpr", "Expression")
ret_expr = node.createDoubleParam("tRet", "Ret expression")
anim = node.createDoubleParam("tAnim", "Animated")
two = node.createDouble2DParam("tTwo", "Two")
linked = node.createDoubleParam("tLinked", "Linked")
src.setValue(2.0)
anim.setValueAtTime(1.0, 1)
anim.setValueAtTime(3.0, 11)
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")
EXPR = "thisNode.tSrc.get() * 10"
RET = "a = thisNode.tSrc.get()\nret = a + 1"


def field(param_name, dimension=0):
    """The field of dimension of a parameter, named f_<param>_<dimension> for the harness."""
    boxes = param_widgets(param_name, "SpinBox")
    check(len(boxes) > dimension, "%s: %d spin boxes" % (param_name, len(boxes)))
    boxes[dimension].setObjectName("f_%s_%d" % (param_name, dimension))
    return boxes[dimension]


def click_in(param_name, dimension=0):
    """A click in the field, as the user does: it gets the focus."""
    w = field(param_name, dimension)
    click(w.objectName(), w.width() / 2.0, w.height() / 2.0)
    return w


def keys(param_name, sequence, dimension=0):
    """Keys typed in the field (a comma-separated QKeySequence, see NatronGuiTest.sendKey())."""
    NatronGuiTest.sendKey(field(param_name, dimension).objectName(), sequence)
    wait_idle()


def number(text):
    try:
        return float(text)
    except ValueError:
        return None


def check_shows(param_name, value, what, dimension=0):
    shown = field(param_name, dimension).text()
    check(number(shown) is not None and abs(number(shown) - value) < 1e-6,
          "%s: the field of %s shows %r, the value is %r" % (what, param_name, shown, value))


# A typed value is committed when the focus leaves the field, without Return, also after keys that don't change it
for i, after in enumerate(("", "Left", "Home", "End,Left,Right", "Shift+Home")):
    value = 4.0 + i
    click_in("tPlain")
    keys("tPlain", "Ctrl+A")
    keys("tPlain", str(int(value)))
    if after:
        keys("tPlain", after)
    click_in("tOther")
    check_close(plain.get(), value, 1e-9, "%s typed, then %r, then a click in another field" % (value, after))
    check(undo_action_text() == "Undo Set value of %s.Plain" % panel,
          "the undo step of the typed value: %r" % undo_action_text())
    check_shows("tPlain", value, "after the click elsewhere")
undo(panel)
check_close(plain.get(), 7.0, 1e-9, "undo of the last typed value")
redo(panel)
check_close(plain.get(), 8.0, 1e-9, "redo of the last typed value")

# A value typed, Return, then the focus out: one undo step, the value kept
click_in("tPlain")
keys("tPlain", "Ctrl+A,2,Return")
check_close(plain.get(), 2.0, 1e-9, "2 typed and Return")
click_in("tOther")
check_close(plain.get(), 2.0, 1e-9, "the focus out after Return")
undo(panel)
check_close(plain.get(), 8.0, 1e-9, "one undo after Return and the focus out")
redo(panel)

# A field that shows its expression: a click in it, then elsewhere, commits nothing (#2790)
for param, text, has_ret, value in ((expr, EXPR, False, lambda: src.get() * 10),
                                    (ret_expr, RET, True, lambda: src.get() + 1)):
    name = param.getScriptName()
    check(param.setExpression(text, has_ret, 0), "setExpression(%r)" % text)
    wait_idle()
    check_close(param.get(), value(), 1e-9, "the value of the expression of %s" % name)
    before = undo_action_text()
    for after in ("", "Left", "End,X,Backspace", "Ctrl+A,Right"):
        w = click_in(name)
        check(w.text() == text, "%s: the field shows %r while it has the focus, not its expression" % (name, w.text()))
        if after:
            keys(name, after)
        click_in("tOther")
        check(undo_action_text() == before,
              "%s: a click in the field, %r, then elsewhere: Edit > Undo is %r, it was %r"
              % (name, after, undo_action_text(), before))
        check(param.getExpression(0)[0] == text, "%s: the expression became %r" % (name, param.getExpression(0)[0]))
        check_shows(name, value(), "%s: a click in the field, %r, then elsewhere" % (name, after))
    # the source changes while the field has the focus: the field shows the new value after the focus out
    click_in(name)
    src.setValue(3.0)
    wait_idle()
    click_in("tOther")
    check_shows(name, value(), "%s: the source changed while the field had the focus" % name)
    src.setValue(2.0)
    wait_idle()

# Clear expression from the field's menu while it shows the expression, then the focus out: no "Set value" step,
# and the undo gives the expression back
click_in("tExpr")
NatronGuiTest.clearDialogLog()
index = undo_index(panel)
context_menu(field("tExpr"), "Clear expression")
check(expr.getExpression(0)[0] == "", "Clear expression: %r" % (expr.getExpression(0)[0],))
click_in("tOther")
check(expr.getExpression(0)[0] == "", "the focus out after Clear expression: %r" % (expr.getExpression(0)[0],))
check(undo_action_text() == "Undo Set expression" and undo_index(panel) == index + 1,
      "the focus out after Clear expression added an undo step: Edit > Undo is %r, the undo index %d (was %d)"
      % (undo_action_text(), undo_index(panel), index))
undo(panel)
check(expr.getExpression(0)[0] == EXPR, "undo of Clear expression: %r" % (expr.getExpression(0)[0],))
check_shows("tExpr", src.get() * 10, "undo of Clear expression")

# '=' and an expression, then Return: the field sets that expression, with one undo step
click_in("tExpr")
keys("tExpr", "Ctrl+A")
type_text(field("tExpr"), "=thisNode.tSrc.get() * 20")
keys("tExpr", "Return")
check(expr.getExpression(0)[0] == "thisNode.tSrc.get() * 20", "=expression and Return: %r"
      % (expr.getExpression(0)[0],))
check_close(expr.get(), 40.0, 1e-9, "the value of the new expression")
click_in("tOther")
check(expr.getExpression(0)[0] == "thisNode.tSrc.get() * 20", "the focus out after =expression and Return: %r"
      % (expr.getExpression(0)[0],))
undo(panel)
check(expr.getExpression(0)[0] == EXPR, "undo of the expression typed in the field: %r" % (expr.getExpression(0)[0],))

# An invalid expression and Return: the field shows the value again, the expression and the value stay, no undo step
before = undo_action_text()
for typed in ("=thisNode.noSuchParam.get()", "thisNode.noSuchParam.get()", "=1+"):
    click_in("tExpr")
    keys("tExpr", "Ctrl+A")
    type_text(field("tExpr"), typed)
    keys("tExpr", "Return")
    click_in("tOther")
    check(expr.getExpression(0)[0] == EXPR, "%r and Return: the expression became %r" % (typed, expr.getExpression(0)[0]))
    check_close(expr.get(), src.get() * 10, 1e-9, "%r and Return: the value" % typed)
    check(undo_action_text() == before, "%r and Return: Edit > Undo is %r, it was %r" % (typed, undo_action_text(), before))
    check_shows("tExpr", src.get() * 10, "%r and Return" % typed)
    # the same without Return: a click elsewhere
    click_in("tExpr")
    keys("tExpr", "Ctrl+A")
    type_text(field("tExpr"), typed)
    click_in("tOther")
    check(expr.getExpression(0)[0] == EXPR, "%r and a click elsewhere: the expression became %r"
          % (typed, expr.getExpression(0)[0]))
    check(undo_action_text() == before, "%r and a click elsewhere: Edit > Undo is %r" % (typed, undo_action_text()))
    check_shows("tExpr", src.get() * 10, "%r and a click elsewhere" % typed)

# A number typed over the shown expression, then Return: report what the parameter does (the expression stays and
# keeps its value, or is replaced); the undo restores the state before
click_in("tExpr")
keys("tExpr", "Ctrl+A,5,Return")
click_in("tOther")
print("a number over the expression: expression %r, value %r, the field shows %r, Edit > Undo %r"
      % (expr.getExpression(0)[0], expr.get(), field("tExpr").text(), undo_action_text()))
if undo_action_text() != before:
    undo(panel)
check(expr.getExpression(0)[0] == EXPR, "after the number over the expression and its undo: %r"
      % (expr.getExpression(0)[0],))
check_close(expr.get(), src.get() * 10, 1e-9, "the value after the number over the expression and its undo")

# Animated: a value typed at a frame between the keys adds a key there, also without Return
app.timelineSetTime(6)
wait_idle()
click_in("tAnim")
keys("tAnim", "Ctrl+A,9,Left")
click_in("tOther")
check(anim.getNumKeys(0) == 3 and abs(anim.getValueAtTime(6) - 9.0) < 1e-9,
      "animated: 9 typed at frame 6, Left, a click elsewhere: %d keys, value %r" % (anim.getNumKeys(0),
                                                                                anim.getValueAtTime(6)))
undo(panel)
check(anim.getNumKeys(0) == 2, "undo of the typed key: %d keys" % anim.getNumKeys(0))
click_in("tAnim")
click_in("tOther")
check(anim.getNumKeys(0) == 2, "a click in the animated field and elsewhere: %d keys" % anim.getNumKeys(0))
app.timelineSetTime(1)
wait_idle()

# Two dimensions: an expression on y, a value typed in x
check(two.setExpression(EXPR, False, 1), "setExpression on y")
wait_idle()
before = undo_action_text()
w = click_in("tTwo", 1)
check(w.text() == EXPR, "the y field shows %r" % w.text())
click_in("tTwo", 0)
check(undo_action_text() == before and two.getExpression(1)[0] == EXPR,
      "a click in the y field, then in the x field: Edit > Undo %r, the expression %r"
      % (undo_action_text(), two.getExpression(1)[0]))
check_shows("tTwo", src.get() * 10, "the y field after the focus out", 1)
keys("tTwo", "Ctrl+A,3", 0)
click_in("tTwo", 1)
check_close(two.get()[0], 3.0, 1e-9, "x typed, then a click in the y field")
check_close(two.get()[1], src.get() * 10, 1e-9, "y after x typed")
click_in("tOther")
check(two.getExpression(1)[0] == EXPR and undo_action_text() == "Undo Set value of %s.Two" % panel,
      "y: %r, Edit > Undo %r" % (two.getExpression(1)[0], undo_action_text()))

# Linked: a click in a linked field and elsewhere keeps the link and adds no undo step
check(linked.slaveTo(src, 0, 0), "slaveTo")
wait_idle()
before = undo_action_text()
click_in("tLinked")
click_in("tOther")
check(undo_action_text() == before, "a click in a linked field: Edit > Undo %r, it was %r" % (undo_action_text(), before))
src.setValue(6.0)
wait_idle()
check_close(linked.get(), 6.0, 1e-9, "the linked parameter follows its source")
check_shows("tLinked", 6.0, "the linked field")
