# Properties panel: what leaving a numeric field commits. A value typed in a field is never lost when the focus
# leaves it, whatever keys came after it; a field that shows its parameter's expression while it has the focus
# (#2790, https://github.com/NatronGitHub/Natron/issues/2790) commits nothing and adds no undo step when that text
# was not edited, and shows the value again; an edit of that text sets the expression (#2793), and an invalid one
# leaves it; while the field has the focus, it shows the parameter's current expression (also after Ctrl+Z), and the
# arrow keys and the wheel don't set a value under it. Fields of plain, animated, two-dimensional, folded and linked
# parameters, and of a parameter with a Python expression that sets ret. A formula typed in one dimension's field
# doesn't change another dimension's expression. The arrow keys, the wheel or an Alt+drag, then the focus out, are
# one undo step; an Alt+drag in the field of a disabled or linked parameter changes nothing.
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
pair = node.createDouble2DParam("tPair", "Pair")
linked = node.createDoubleParam("tLinked", "Linked")
color = node.createColorParam("tColor", "Color", False)
for i in range(3):  # a display range makes its slider visible, and with it the button that folds the channels
    color.setDisplayMinimum(0.0, i)
    color.setDisplayMaximum(1.0, i)
src.setValue(2.0)
anim.setValueAtTime(1.0, 1)
anim.setValueAtTime(3.0, 11)
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")
EXPR = "thisNode.tSrc.get() * 10"
RET = "a = thisNode.tSrc.get()\nret = a + 1"


def keys(param_name, sequence, dimension=0):
    """Keys typed in the field of a parameter (see field_keys())."""
    field_keys(param_field(param_name, dimension=dimension), sequence)


def number(text):
    try:
        return float(text)
    except ValueError:
        return None


def check_shows(param_name, value, what, dimension=0):
    shown = param_field(param_name, dimension=dimension).text()
    check(number(shown) is not None and abs(number(shown) - value) < 1e-6,
          "%s: the field of %s shows %r, the value is %r" % (what, param_name, shown, value))


# A typed value is committed when the focus leaves the field, without Return, also after keys that don't change it
for i, after in enumerate(("", "Left", "Home", "End,Left,Right", "Shift+Home")):
    value = 4.0 + i
    click_param_field("tPlain")
    keys("tPlain", "Ctrl+A")
    keys("tPlain", str(int(value)))
    if after:
        keys("tPlain", after)
    click_param_field("tOther")
    check_close(plain.get(), value, 1e-9, "%s typed, then %r, then a click in another field" % (value, after))
    check(undo_action_text() == "Undo Set value of %s.Plain" % panel,
          "the undo step of the typed value: %r" % undo_action_text())
    check_shows("tPlain", value, "after the click elsewhere")
undo(panel)
check_close(plain.get(), 7.0, 1e-9, "undo of the last typed value")
redo(panel)
check_close(plain.get(), 8.0, 1e-9, "redo of the last typed value")

# A value typed, Return, then the focus out: one undo step, the value kept
click_param_field("tPlain")
keys("tPlain", "Ctrl+A,2,Return")
check_close(plain.get(), 2.0, 1e-9, "2 typed and Return")
click_param_field("tOther")
check_close(plain.get(), 2.0, 1e-9, "the focus out after Return")
undo(panel)
check_close(plain.get(), 8.0, 1e-9, "one undo after Return and the focus out")
redo(panel)

# The arrow keys or the wheel, then the focus out: their steps are one undo step, and the focus out adds none, with the
# increments at the cursor's digit (the default) and with the plug-in's increment. The focus out after the
# cursor's-digit increments committed the shown value again, as a step that changed nothing: the first Undo seemed to
# do nothing.
def increments(name, how):
    """Three increments of the field of the parameter name, which has the focus: Up keys, or wheel turns over it."""
    if how == "the arrow keys":
        keys(name, "Up,Up,Up")
    else:
        w = param_field(name)
        for _ in range(3):
            NatronGuiTest.wheelEvent(w.objectName(), w.width() / 2.0, w.height() / 2.0, 120)
        wait_idle()


cursor_increments = natron.getSettings().getParam("cursorPositionAwareFields")
saved_cursor_increments = cursor_increments.getValue()
try:
    for at_cursor in (True, False):
        cursor_increments.setValue(at_cursor)
        for how in ("the arrow keys", "the wheel"):
            before = plain.get()
            # the step on top of the stack is the typed value above (each case undoes its own step), not increments
            # of the field that the new ones would merge into: they add one step
            index0 = undo_index(panel)
            click_param_field("tPlain")
            increments("tPlain", how)
            click_param_field("tOther")
            what = "%s (at the cursor: %r), then the focus out" % (how, at_cursor)
            check(plain.get() > before, "%s: %r, it was %r" % (what, plain.get(), before))
            check(undo_index(panel) == index0 + 1, "%s: %d undo steps" % (what, undo_index(panel) - index0))
            undo(panel)
            check_close(plain.get(), before, 1e-9, "%s, one undo" % what)
            check_shows("tPlain", before, "%s, one undo" % what)
finally:
    cursor_increments.setValue(saved_cursor_increments)


def alt_drag(name):
    """A click in the field of the parameter name, which gives it the focus, an Alt+drag of 120 pixels to the right in
    it, then a click in another field."""
    w = click_param_field(name)
    x, y = 5.0, w.height() / 2.0
    NatronGuiTest.penEvent(w.objectName(), "press", x, y, button="left", modifiers="Alt")
    for _ in range(6):
        x += 20.0
        NatronGuiTest.penEvent(w.objectName(), "move", x, y, button="left", modifiers="Alt")
    NatronGuiTest.penEvent(w.objectName(), "release", x, y, button="left", modifiers="Alt")
    wait_idle()
    click_param_field("tOther")


def check_alt_drag_refused(name, param, what):
    """An Alt+drag in the read-only field of a disabled or linked parameter changes neither its value nor the undo
    stack, as the wheel and the arrow keys don't (an Alt+drag incremented the value)."""
    before = param.get()
    index0 = undo_index(panel)
    alt_drag(name)
    check_close(param.get(), before, 1e-9, "an Alt+drag in the field of %s" % what)
    check(undo_index(panel) == index0,
          "an Alt+drag in the field of %s: %d undo steps" % (what, undo_index(panel) - index0))


# Alt+drag in a field increments its value, as the wheel does: one undo step with the focus out (see the increments
# above), and nothing in the field of a disabled parameter
before = plain.get()
index0 = undo_index(panel)  # the typed value above on top (see the increments above)
alt_drag("tPlain")
check(plain.get() != before, "an Alt+drag in an editable field: %r, it was %r" % (plain.get(), before))
check(undo_index(panel) == index0 + 1, "an Alt+drag, then the focus out: %d undo steps" % (undo_index(panel) - index0))
undo(panel)
check_close(plain.get(), before, 1e-9, "an Alt+drag, one undo")
plain.setEnabled(False)
wait_idle()
check_alt_drag_refused("tPlain", plain, "a disabled parameter")
plain.setEnabled(True)
wait_idle()

# A field that shows its expression: a click in it, then elsewhere, commits nothing (#2790)
for param, text, has_ret, value in ((expr, EXPR, False, lambda: src.get() * 10),
                                    (ret_expr, RET, True, lambda: src.get() + 1)):
    name = param.getScriptName()
    check(param.setExpression(text, has_ret, 0), "setExpression(%r)" % text)
    wait_idle()
    check_close(param.get(), value(), 1e-9, "the value of the expression of %s" % name)
    before = undo_action_text()
    for after in ("", "Left", "End,X,Backspace", "Ctrl+A,Right"):
        w = click_param_field(name)
        check(w.text() == text, "%s: the field shows %r while it has the focus, not its expression" % (name, w.text()))
        if after:
            keys(name, after)
        click_param_field("tOther")
        check(undo_action_text() == before,
              "%s: a click in the field, %r, then elsewhere: Edit > Undo is %r, it was %r"
              % (name, after, undo_action_text(), before))
        check(param.getExpression(0)[0] == text, "%s: the expression became %r" % (name, param.getExpression(0)[0]))
        check_shows(name, value(), "%s: a click in the field, %r, then elsewhere" % (name, after))
    # the source changes while the field has the focus: the field shows the new value after the focus out
    click_param_field(name)
    src.setValue(3.0)
    wait_idle()
    check(param_field(name).text() == text, "%s: the source changed while the field had the focus: it shows %r"
          % (name, param_field(name).text()))
    click_param_field("tOther")
    check_shows(name, value(), "%s: the source changed while the field had the focus" % name)
    src.setValue(2.0)
    wait_idle()

# The focus of a wheel over a field that doesn't have it (Qt::MouseFocusReason with no button down) is refused, and
# the field keeps showing the value. The harness's wheel events are not spontaneous, so Qt gives them no focus: the
# focus is given as Qt does (NatronGuiTest.setFocus() with reason "mouse"); the real focus only when the window is
# active (with a real window manager), the synthetic one always.
w = param_field("tExpr")
if synthetic_focus() or w.window().isActiveWindow():
    # the field must not have the focus first: the focus is given to another field through the harness, which moves
    # the synthetic focus as well as the real one (QWidget.clearFocus() would clear only the real one), whatever the
    # steps above left
    NatronGuiTest.setFocus(param_field("tOther").objectName())
    wait_idle()
    check(not NatronGuiTest.hasFocus(w.objectName()), "the field has the focus before the wheel")
    NatronGuiTest.setFocus(w.objectName(), "mouse")
    wait_idle()
    check(not NatronGuiTest.hasFocus(w.objectName()), "the field kept the focus of a wheel")
    check(expr.getExpression(0)[0] == EXPR, "a wheel over the field: the expression %r" % (expr.getExpression(0)[0],))
    check_shows("tExpr", src.get() * 10, "a wheel over the field without the focus")
    print("the wheel focus case ran (the field refused the focus, shows %r)" % w.text())
else:
    print("the main window is not active: the wheel focus case is not run")

# Clear expression from the field's menu while it shows the expression, then the focus out: no "Set value" step,
# and the undo gives the expression back
click_param_field("tExpr")
NatronGuiTest.clearDialogLog()
index = undo_index(panel)
context_menu(param_field("tExpr"), "Clear expression")
check(expr.getExpression(0)[0] == "", "Clear expression: %r" % (expr.getExpression(0)[0],))
click_param_field("tOther")
check(expr.getExpression(0)[0] == "", "the focus out after Clear expression: %r" % (expr.getExpression(0)[0],))
check(undo_action_text() == "Undo Clear expression" and undo_index(panel) == index + 1,
      "the focus out after Clear expression added an undo step: Edit > Undo is %r, the undo index %d (was %d)"
      % (undo_action_text(), undo_index(panel), index))
undo(panel)
check(expr.getExpression(0)[0] == EXPR, "undo of Clear expression: %r" % (expr.getExpression(0)[0],))
check_shows("tExpr", src.get() * 10, "undo of Clear expression")

# The shown expression edited (#2793, https://github.com/NatronGitHub/Natron/issues/2793): Return, or the focus out,
# sets the edited expression, with one undo step; the '=' is implied, so a number becomes a constant expression.
# Ctrl+Z right after Return, the field still focused, undoes it.
SET_EXPR = "Undo Set expression"
CLEAR_EXPR = "Undo Clear expression"


def edit_expression(typed, commit="Return", param_name="tExpr", dimension=0):
    click_param_field(param_name, dimension=dimension)
    keys(param_name, "Ctrl+A", dimension)
    if typed:
        type_text(param_field(param_name, dimension=dimension), typed)
    else:
        keys(param_name, "Backspace", dimension)  # Ctrl+A only selects: the erase is the edit
    if commit == "Return":
        keys(param_name, "Return", dimension)
    else:
        click_param_field("tOther")


# unchanged text, with Return or a click elsewhere: nothing set, no undo step
index = undo_index(panel)
for after in ("Return", "End,X,Backspace,Return", "End,Space,Backspace"):
    click_param_field("tExpr")
    keys("tExpr", after)
    click_param_field("tOther")
    check(undo_index(panel) == index and expr.getExpression(0)[0] == EXPR,
          "the shown expression, %r, then a click elsewhere: the undo index %d (was %d), the expression %r"
          % (after, undo_index(panel), index, expr.getExpression(0)[0]))
    check_shows("tExpr", src.get() * 10, "the shown expression, %r, then a click elsewhere" % after)
for typed, expected, value in (("thisNode.tSrc.get() * 20", "thisNode.tSrc.get() * 20", 40.0),
                               ("=thisNode.tSrc.get() * 30", "thisNode.tSrc.get() * 30", 60.0),
                               ("5", "5", 5.0)):
    for commit in ("Return", "click"):
        index = undo_index(panel)
        edit_expression(typed, commit)
        check(expr.getExpression(0)[0] == expected, "%r and %s: the expression %r" % (typed, commit,
              expr.getExpression(0)[0]))
        check_close(expr.get(), value, 1e-9, "%r and %s: the value" % (typed, commit))
        check(undo_index(panel) == index + 1 and undo_action_text() == SET_EXPR,
              "%r and %s: the undo index %d (was %d), Edit > Undo %r" % (typed, commit, undo_index(panel), index,
                                                                        undo_action_text()))
        if commit == "Return":
            check(param_field("tExpr").text() == expected, "%r and Return: the focused field shows %r" % (typed,
                  param_field("tExpr").text()))
            # Ctrl+Z right after Return, the field still focused
            keys("tExpr", "Ctrl+Z")
        else:
            check_shows("tExpr", value, "%r and a click elsewhere" % typed)
            undo(panel)
        check(expr.getExpression(0)[0] == EXPR and undo_index(panel) == index,
              "Ctrl+Z after %r and %s: the expression %r, the undo index %d (was %d)"
              % (typed, commit, expr.getExpression(0)[0], undo_index(panel), index))
        check_close(expr.get(), src.get() * 10, 1e-9, "Ctrl+Z after %r and %s: the value" % (typed, commit))
        click_param_field("tOther")
        check_shows("tExpr", src.get() * 10, "the focus out after the undo of %r" % typed)

# Ctrl+Z after Return, the field still focused: the field shows the expression that the undo gave back, and an edit
# compares with it, not with the expression that was undone
E20 = "thisNode.tSrc.get() * 20"
index = undo_index(panel)
edit_expression(E20)
keys("tExpr", "Ctrl+Z")
check(param_field("tExpr").text() == EXPR,
      "Ctrl+Z after Return: the focused field shows %r" % param_field("tExpr").text())
keys("tExpr", "End,X,Backspace")
click_param_field("tOther")
check(expr.getExpression(0)[0] == EXPR and undo_index(panel) == index,
      "Ctrl+Z after Return, an unchanged edit, then a click elsewhere: the expression %r, the undo index %d (was %d)"
      % (expr.getExpression(0)[0], undo_index(panel), index))
check_shows("tExpr", src.get() * 10, "Ctrl+Z after Return, an unchanged edit, then a click elsewhere")
edit_expression(E20)
keys("tExpr", "Ctrl+Z")
keys("tExpr", "Ctrl+A")
type_text(param_field("tExpr"), E20)
keys("tExpr", "Return")
check(expr.getExpression(0)[0] == E20 and undo_index(panel) == index + 1,
      "Ctrl+Z after Return, then the same text again and Return: the expression %r, the undo index %d (was %d)"
      % (expr.getExpression(0)[0], undo_index(panel), index))
keys("tExpr", "Ctrl+Z")
click_param_field("tOther")
check(expr.getExpression(0)[0] == EXPR, "the undo of the text typed again: %r" % (expr.getExpression(0)[0],))

# Text typed in the shown expression and undone in the field (its own text undo), then Ctrl+Z, which is Edit > Undo:
# the field shows the expression that the undo gave back, and the focus out doesn't set the undone one again
index = undo_index(panel)
edit_expression(E20)
keys("tExpr", "End,X")
keys("tExpr", "Ctrl+Z")
check(param_field("tExpr").text() == E20,
      "X typed after Return, then Ctrl+Z: the field shows %r" % param_field("tExpr").text())
keys("tExpr", "Ctrl+Z")
check(expr.getExpression(0)[0] == EXPR and param_field("tExpr").text() == EXPR and undo_index(panel) == index,
      "X typed and undone, then Ctrl+Z: the expression %r, the field %r, the undo index %d (was %d)"
      % (expr.getExpression(0)[0], param_field("tExpr").text(), undo_index(panel), index))
click_param_field("tOther")
check(expr.getExpression(0)[0] == EXPR and undo_index(panel) == index,
      "the focus out after X typed and undone, then Ctrl+Z: the expression %r, the undo index %d (was %d)"
      % (expr.getExpression(0)[0], undo_index(panel), index))
redo(panel)
check(expr.getExpression(0)[0] == E20, "the redo after X typed and undone, then Ctrl+Z: %r" % (expr.getExpression(0)[0],))
undo(panel)

# Over a constant expression (a number typed over the expression), the arrow keys and the wheel set no value under it
index = undo_index(panel)
edit_expression("5")
for sequence in ("Up", "Down", "wheel"):
    if sequence == "wheel":
        w = param_field("tExpr")
        NatronGuiTest.wheelEvent(w.objectName(), w.width() / 2.0, w.height() / 2.0, 120)
        wait_idle()
    else:
        keys("tExpr", "End," + sequence)
    check(expr.getExpression(0)[0] == "5" and param_field("tExpr").text() == "5" and undo_index(panel) == index + 1,
          "%s over the constant expression 5: the expression %r, the field %r, the undo index %d (was %d)"
          % (sequence, expr.getExpression(0)[0], param_field("tExpr").text(), undo_index(panel), index + 1))
click_param_field("tOther")
check(undo_index(panel) == index + 1 and abs(expr.get() - 5.0) < 1e-9,
      "the focus out after the arrows over the constant expression: the undo index %d (was %d), the value %r"
      % (undo_index(panel), index + 1, expr.get()))
undo(panel)
check(expr.getExpression(0)[0] == EXPR and undo_index(panel) == index,
      "undo of the constant expression: %r, the undo index %d (was %d)" % (expr.getExpression(0)[0], undo_index(panel), index))

# An expression that sets ret: a one-line edit that sets ret stays such an expression; a number (or a formula) typed
# over it becomes an expression without ret; one undo step each
check(tuple(ret_expr.getExpression(0)) == (RET, True), "tRet: %r" % (tuple(ret_expr.getExpression(0)),))
for typed, expected, value in (("ret = thisNode.tSrc.get() + 5", ("ret = thisNode.tSrc.get() + 5", True), 7.0),
                               ("5", ("5", False), 5.0), ("thisNode.tSrc.get() * 3", ("thisNode.tSrc.get() * 3", False), 6.0)):
    index = undo_index(panel)
    edit_expression(typed, param_name="tRet")
    check(tuple(ret_expr.getExpression(0)) == expected and undo_index(panel) == index + 1,
          "%r typed over the ret expression: %r, the undo index %d (was %d)" % (typed, tuple(ret_expr.getExpression(0)),
                                                                                undo_index(panel), index))
    check_close(ret_expr.get(), value, 1e-9, "%r typed over the ret expression: the value" % typed)
    keys("tRet", "Ctrl+Z")
    click_param_field("tOther")
    check(tuple(ret_expr.getExpression(0)) == (RET, True) and undo_index(panel) == index,
          "the undo of %r typed over the ret expression: %r, the undo index %d (was %d)"
          % (typed, tuple(ret_expr.getExpression(0)), undo_index(panel), index))

# An invalid edited expression: the expression stays, the field shows it again, no undo step
for typed in ("=thisNode.noSuchParam.get()", "thisNode.noSuchParam.get()", "=1+", "1+"):
    index = undo_index(panel)
    edit_expression(typed)
    check(param_field("tExpr").text() == EXPR,
          "%r and Return: the field shows %r" % (typed, param_field("tExpr").text()))
    click_param_field("tOther")
    check(expr.getExpression(0)[0] == EXPR and undo_index(panel) == index,
          "%r and Return: the expression %r, the undo index %d (was %d)" % (typed, expr.getExpression(0)[0],
                                                                            undo_index(panel), index))
    check_shows("tExpr", src.get() * 10, "%r and Return" % typed)
    edit_expression(typed, "click")
    check(expr.getExpression(0)[0] == EXPR and undo_index(panel) == index,
          "%r and a click elsewhere: the expression %r, the undo index %d (was %d)"
          % (typed, expr.getExpression(0)[0], undo_index(panel), index))
    check_shows("tExpr", src.get() * 10, "%r and a click elsewhere" % typed)

# The shown expression erased, then Return: the expression is removed (one undo step); the value stays
edit_expression("")
check(expr.getExpression(0)[0] == "" and undo_action_text() == CLEAR_EXPR,
      "the expression erased: %r, Edit > Undo %r" % (expr.getExpression(0)[0], undo_action_text()))
click_param_field("tOther")
undo(panel)
check(expr.getExpression(0)[0] == EXPR, "undo of the erased expression: %r" % (expr.getExpression(0)[0],))

# A field without an expression: a number or a formula sets a value, '=' and an expression set the expression
index = undo_index(panel)
click_param_field("tPlain")
keys("tPlain", "Ctrl+A")
type_text(param_field("tPlain"), "1+2*3")
keys("tPlain", "Return")
check(plain.get() == 7.0 and plain.getExpression(0)[0] == "", "1+2*3 in a field without an expression: %r, %r"
      % (plain.get(), plain.getExpression(0)[0]))
keys("tPlain", "Ctrl+A")
type_text(param_field("tPlain"), "=thisNode.tSrc.get() + 1")
keys("tPlain", "Return")
check(plain.getExpression(0)[0] == "thisNode.tSrc.get() + 1" and abs(plain.get() - 3.0) < 1e-9,
      "=expression in a field without an expression: %r, %r" % (plain.getExpression(0)[0], plain.get()))
# the field keeps the focus and shows the expression it got, as at a focus in: a value typed in it then sets the
# expression, and the arrow keys set no value under it
check(param_field("tPlain").text() == "thisNode.tSrc.get() + 1",
      "=expression and Return: the focused field shows %r" % param_field("tPlain").text())
keys("tPlain", "Ctrl+A,7,Return")
check(plain.getExpression(0)[0] == "7" and abs(plain.get() - 7.0) < 1e-9 and undo_index(panel) == index + 3,
      "7 typed after =expression and Return: the expression %r, the value %r, the undo index %d (was %d)"
      % (plain.getExpression(0)[0], plain.get(), undo_index(panel), index))
keys("tPlain", "End,Up")
check(plain.getExpression(0)[0] == "7" and param_field("tPlain").text() == "7" and undo_index(panel) == index + 3,
      "Up over the expression 7: the expression %r, the field %r, the undo index %d (was %d)"
      % (plain.getExpression(0)[0], param_field("tPlain").text(), undo_index(panel), index))
click_param_field("tOther")
undo(panel)
check(plain.getExpression(0)[0] == "thisNode.tSrc.get() + 1",
      "undo of 7 typed over =expression: %r" % (plain.getExpression(0)[0],))
undo(panel)
check(plain.getExpression(0)[0] == "", "undo of =expression: %r" % (plain.getExpression(0)[0],))
undo(panel)
check(plain.get() == 2.0 and undo_index(panel) == index, "undo of 1+2*3: %r, the undo index %d (was %d)"
      % (plain.get(), undo_index(panel), index))

# A folded field (a color, all its channels in one field): the edited expression goes to every channel, in one step
for i in range(3):
    check(color.setExpression("0.5", False, i), "setExpression on the channel %d" % i)
wait_idle()
# a color whose channels have the same expression is folded automatically
check(len(param_widgets("tColor", "SpinBox")) == 1, "the color is not folded: %d fields"
      % len(param_widgets("tColor", "SpinBox")))
index = undo_index(panel)
w = click_param_field("tColor")
check(w.text() == "0.5", "the folded field shows %r" % w.text())
keys("tColor", "Ctrl+A")
type_text(w, "0.25")
keys("tColor", "Return")
check([color.getExpression(i)[0] for i in range(3)] == ["0.25"] * 3 and undo_index(panel) == index + 1,
      "0.25 in the folded field: the expressions %r, the undo index %d (was %d)"
      % ([color.getExpression(i)[0] for i in range(3)], undo_index(panel), index))
keys("tColor", "Ctrl+Z")
check([color.getExpression(i)[0] for i in range(3)] == ["0.5"] * 3,
      "Ctrl+Z after the folded edit: %r" % [color.getExpression(i)[0] for i in range(3)])
click_param_field("tOther")
check(undo_index(panel) == index, "the focus out of the folded field: the undo index %d (was %d)"
      % (undo_index(panel), index))

# Animated: a value typed at a frame between the keys adds a key there, also without Return
app.timelineSetTime(6)
wait_idle()
click_param_field("tAnim")
keys("tAnim", "Ctrl+A,9,Left")
click_param_field("tOther")
check(anim.getNumKeys(0) == 3 and abs(anim.getValueAtTime(6) - 9.0) < 1e-9,
      "animated: 9 typed at frame 6, Left, a click elsewhere: %d keys, value %r" % (anim.getNumKeys(0),
                                                                                anim.getValueAtTime(6)))
undo(panel)
check(anim.getNumKeys(0) == 2, "undo of the typed key: %d keys" % anim.getNumKeys(0))
click_param_field("tAnim")
click_param_field("tOther")
check(anim.getNumKeys(0) == 2, "a click in the animated field and elsewhere: %d keys" % anim.getNumKeys(0))
app.timelineSetTime(1)
wait_idle()

# Two dimensions: an expression on y, a value typed in x
check(two.setExpression(EXPR, False, 1), "setExpression on y")
wait_idle()
before = undo_action_text()
w = click_param_field("tTwo", dimension=1)
check(w.text() == EXPR, "the y field shows %r" % w.text())
click_param_field("tTwo", dimension=0)
check(undo_action_text() == before and two.getExpression(1)[0] == EXPR,
      "a click in the y field, then in the x field: Edit > Undo %r, the expression %r"
      % (undo_action_text(), two.getExpression(1)[0]))
check_shows("tTwo", src.get() * 10, "the y field after the focus out", 1)
# an edit of y's shown expression (the field not folded) sets the expression of y only
index = undo_index(panel)
edit_expression("thisNode.tSrc.get() * 4", param_name="tTwo", dimension=1)
check(two.getExpression(1)[0] == "thisNode.tSrc.get() * 4" and two.getExpression(0)[0] == "" and
      undo_index(panel) == index + 1, "y's shown expression edited: y %r, x %r, the undo index %d (was %d)"
      % (two.getExpression(1)[0], two.getExpression(0)[0], undo_index(panel), index))
keys("tTwo", "Ctrl+Z", 1)
check(two.getExpression(1)[0] == EXPR and two.getExpression(0)[0] == "", "Ctrl+Z after y's edit: y %r, x %r"
      % (two.getExpression(1)[0], two.getExpression(0)[0]))
click_param_field("tTwo", dimension=0)
keys("tTwo", "Ctrl+A,3", 0)
click_param_field("tTwo", dimension=1)
check_close(two.get()[0], 3.0, 1e-9, "x typed, then a click in the y field")
check_close(two.get()[1], src.get() * 10, 1e-9, "y after x typed")
click_param_field("tOther")
check(two.getExpression(1)[0] == EXPR and undo_action_text() == "Undo Set value of %s.Two" % panel,
      "y: %r, Edit > Undo %r" % (two.getExpression(1)[0], undo_action_text()))

# A formula typed in y's field, which has no expression, leaves x's expression alone: x goes on following its source
check(pair.setExpression(EXPR, False, 0), "setExpression on x of tPair")
wait_idle()
for typed, y_expression, y_value in (("1+2", "", 3.0), ("=4+5", "4+5", 9.0)):
    click_param_field("tPair", dimension=1)
    keys("tPair", "Ctrl+A", 1)
    type_text(param_field("tPair", dimension=1), typed)
    keys("tPair", "Return", 1)
    click_param_field("tOther")
    src.setValue(src.get() + 1.0)
    wait_idle()
    check(pair.getExpression(0)[0] == EXPR and pair.getExpression(1)[0] == y_expression,
          "%r typed in y: the expressions of x %r and y %r" % (typed, pair.getExpression(0)[0], pair.getExpression(1)[0]))
    check_close(pair.get()[0], src.get() * 10, 1e-9, "%r typed in y: x" % typed)
    check_close(pair.get()[1], y_value, 1e-9, "%r typed in y: y" % typed)
src.setValue(2.0)
wait_idle()

# Linked: a click in a linked field and elsewhere keeps the link and adds no undo step
check(linked.slaveTo(src, 0, 0), "slaveTo")
wait_idle()
before = undo_action_text()
click_param_field("tLinked")
click_param_field("tOther")
check(undo_action_text() == before, "a click in a linked field: Edit > Undo %r, it was %r" % (undo_action_text(), before))
src.setValue(6.0)
wait_idle()
check_close(linked.get(), 6.0, 1e-9, "the linked parameter follows its source")
check_shows("tLinked", 6.0, "the linked field")
check_alt_drag_refused("tLinked", linked, "a linked parameter")
