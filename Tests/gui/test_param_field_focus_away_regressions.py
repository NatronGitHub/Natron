# Regression tests of https://github.com/NatronGitHub/Natron/issues/2842: the field's right-click menu or a window
# switch while an expression is typed in a numeric field of a settings panel committed the half-typed expression or
# lost its text. Editing now continues when the focus comes back: the text stays and nothing is committed (no undo
# step), whether the half-typed expression is valid yet or not; the field's own text undo still undoes it; Return or
# a real focus out then commits it. '=' and an expression typed in a field without one stays too, also over a
# refresh (the menu's Set Key); a number or a formula of numbers is committed as before, and so is everything at
# another popup (a menu of the menu bar). While the window is inactive, the mouse over another panel, the field's
# own panel or another field doesn't take the focus that the field gets back. The edit is kept only while no window
# of Natron is active (or a modal dialog is open): a click in another window of Natron, Save or Close Project commit
# it. The functional tests of what leaving a field commits are test_param_field_commit.py.
#
# The menus are real (the field's own one, opened by context_menu(), or a menu of the test). With the real focus
# (NATRON_TEST_NO_FOCUS=0), Qt sends the focus widget the FocusOut and FocusIn of Qt::PopupFocusReason when a popup
# opens and closes; the harness's synthetic focus gets no real focus events, so with it the test sends them in Qt's
# order: the FocusOut while the menu is open, the FocusIn before the menu's item is triggered. A window switch is
# setWindowActive(), which needs the synthetic focus: with the real focus, those cases are not run. It takes about
# 50 s in a RelWithDebInfo build on a loaded 4-core Linux host.
import os
import shutil
import sys
import tempfile

import NatronEngine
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
src.setValue(2.0)
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")
EXPR = "thisNode.tSrc.get() * 10"
check(expr.setExpression(EXPR, False), "setExpression")
wait_idle()
SET_EXPR = "Undo Set expression"


def keys(param_name, sequence):
    """Keys typed in the field of a parameter (see field_keys())."""
    field_keys(param_field(param_name), sequence)


def number(text):
    try:
        return float(text)
    except ValueError:
        return None


def check_shows(param_name, value, what):
    shown = param_field(param_name).text()
    check(number(shown) is not None and abs(number(shown) - value) < 1e-6,
          "%s: the field of %s shows %r, the value is %r" % (what, param_name, shown, value))


def type_in_expression(added):
    """A click in the field of tExpr, which shows its expression, and added typed at its end."""
    w = click_param_field("tExpr")
    keys("tExpr", line_end_key())
    type_text(param_field("tExpr"), added)
    return w


def captured_stderr(action):
    """What action() writes to the standard error, which Natron's C++ code and Python's tracebacks of a failed
    expression share (file descriptor 2); it is written there again afterwards, for the log."""
    sys.stderr.flush()
    saved = os.dup(2)
    with tempfile.TemporaryFile() as f:
        os.dup2(f.fileno(), 2)
        try:
            action()
        finally:
            sys.stderr.flush()
            os.dup2(saved, 2)
            os.close(saved)
        f.seek(0)
        out = f.read().decode("utf-8", "replace")
    sys.stderr.write(out)
    sys.stderr.flush()
    return out


def send_focus(w, event_type):
    QtWidgets.QApplication.sendEvent(w, QtGui.QFocusEvent(event_type, QtCore.Qt.PopupFocusReason))


def menu_round_trip(param_name, open_menu, answer=None):
    """A popup opened by open_menu(handler) over the field: the popup's FocusOut, then the menu closed, or the
    FocusIn and answer (a menu item), as Qt gives the focus back before it triggers the item. With the synthetic focus
    the test sends the two focus events; with the real one Qt does (sending them too would give the field a second
    FocusIn, which starts a new edit)."""
    w = param_field(param_name)
    synthetic = synthetic_focus()

    def handler(title, text, class_name):
        if synthetic:
            send_focus(w, QtCore.QEvent.FocusOut)
        if answer is not None:
            if synthetic:
                send_focus(w, QtCore.QEvent.FocusIn)
            return answer
        popup = QtWidgets.QApplication.activePopupWidget()
        check(popup is not None, "no popup is open")
        popup.close()
        if synthetic:
            send_focus(w, QtCore.QEvent.FocusIn)
        return None

    open_menu(handler)
    wait_idle()


def popup_round_trip(param_name, answer=None):
    """The field's own right-click menu, with answer (an item) or closed."""
    menu_round_trip(param_name, lambda handler: context_menu(param_field(param_name), handler), answer)


def other_popup_round_trip(param_name):
    """Another popup, as a menu of the menu bar, opened and closed while the field has the focus."""
    def open_menu(handler):
        menu = QtWidgets.QMenu(param_field(param_name).window())
        menu.addAction("Other")
        NatronGuiTest.setDialogAnswers([handler])
        (getattr(menu, "exec_", None) or menu.exec)(QtCore.QPoint(10, 10))
        wait_idle()
        NatronGuiTest.setDialogAnswers([])
    menu_round_trip(param_name, open_menu)


def hover_node_graph():
    """The mouse from the field of tExpr to the node graph."""
    w = param_field("tExpr")
    NatronGuiTest.penEvent(w.objectName(), "move", w.width() / 2.0, w.height() / 2.0, "none")
    wait_idle()
    for x in (100, 110):
        NatronGuiTest.penEvent("NodeGraph", "move", x, 100, "none")
        wait_idle()


def window_round_trip(param_name, while_away=None):
    """The window of the field deactivated, as when the user switches to another application, then activated."""
    name = param_field(param_name).objectName()
    NatronGuiTest.setWindowActive(name, False)
    wait_idle()
    if while_away is not None:
        while_away()
    NatronGuiTest.setWindowActive(name, True)
    wait_idle()


round_trips = [("the field's right-click menu", popup_round_trip)]
if synthetic_focus():
    round_trips.append(("a window switch", window_round_trip))
else:
    print("the real focus (NATRON_TEST_NO_FOCUS=0): the window switch cases are not run (setWindowActive() needs "
          "the synthetic focus)")
for what, round_trip in round_trips:
    for added, complete in ((" *", " 2"), (" + 1", "")):
        typed = EXPR + added + complete
        index = undo_index(panel)
        click_param_field("tExpr")
        keys("tExpr", line_end_key())
        type_text(param_field("tExpr"), added)
        round_trip("tExpr")
        check(param_field("tExpr").text() == EXPR + added and expr.getExpression(0)[0] == EXPR and
              undo_index(panel) == index,
              "%r typed, then %s: the field shows %r, the expression %r, the undo index %d (was %d)"
              % (added, what, param_field("tExpr").text(), expr.getExpression(0)[0], undo_index(panel), index))
        if complete:
            type_text(param_field("tExpr"), complete)
            keys("tExpr", "Return")
        else:
            click_param_field("tOther")
        check(expr.getExpression(0)[0] == typed and undo_index(panel) == index + 1 and undo_action_text() == SET_EXPR,
              "%r typed, %s, then %s: the expression %r, the undo index %d (was %d), Edit > Undo %r"
              % (added, what, "the rest and Return" if complete else "a click elsewhere", expr.getExpression(0)[0],
                 undo_index(panel), index, undo_action_text()))
        click_param_field("tOther")
        undo(panel)
        check(expr.getExpression(0)[0] == EXPR, "the undo of %r: %r" % (typed, expr.getExpression(0)[0]))
    # the field's own text undo still undoes the typed text
    index = undo_index(panel)
    click_param_field("tExpr")
    keys("tExpr", line_end_key())
    type_text(param_field("tExpr"), " *")
    round_trip("tExpr")
    keys("tExpr", "Ctrl+Z")
    check(param_field("tExpr").text() != EXPR + " *" and expr.getExpression(0)[0] == EXPR and
          undo_index(panel) == index,
          "' *' typed, %s, then Ctrl+Z: the field shows %r, the expression %r, the undo index %d (was %d)"
          % (what, param_field("tExpr").text(), expr.getExpression(0)[0], undo_index(panel), index))
    click_param_field("tOther")
    check(expr.getExpression(0)[0] == EXPR and undo_index(panel) == index,
          "' *' typed, %s, Ctrl+Z, then a click elsewhere: the expression %r, the undo index %d (was %d)"
          % (what, expr.getExpression(0)[0], undo_index(panel), index))
    # '=' and a half-typed expression in a field without one: the text stays too
    plain.setValue(4.0)
    wait_idle()
    index = undo_index(panel)
    click_param_field("tPlain")
    keys("tPlain", "Ctrl+A")
    type_text(param_field("tPlain"), "=thisNode.tSrc.get() *")
    round_trip("tPlain")
    check(param_field("tPlain").text() == "=thisNode.tSrc.get() *" and plain.getExpression(0)[0] == "" and
          plain.get() == 4.0 and undo_index(panel) == index,
          "'=' and a half-typed expression, then %s: the field shows %r, the expression %r, the value %r, the undo "
          "index %d (was %d)" % (what, param_field("tPlain").text(), plain.getExpression(0)[0], plain.get(),
                                 undo_index(panel), index))
    type_text(param_field("tPlain"), " 3")
    keys("tPlain", "Return")
    check(plain.getExpression(0)[0] == "thisNode.tSrc.get() * 3" and undo_index(panel) == index + 1,
          "'=' and an expression finished after %s: the expression %r, the undo index %d (was %d)"
          % (what, plain.getExpression(0)[0], undo_index(panel), index))
    click_param_field("tOther")
    undo(panel)
    check(plain.getExpression(0)[0] == "" and plain.get() == 4.0,
          "the undo of '=' and an expression: %r, %r" % (plain.getExpression(0)[0], plain.get()))
    # a number, or a formula of numbers, typed in a field is committed, as before: one undo step each
    for typed, value in (("7", 7.0), ("2*3", 6.0)):
        index = undo_index(panel)
        click_param_field("tPlain")
        keys("tPlain", "Ctrl+A")
        type_text(param_field("tPlain"), typed)
        round_trip("tPlain")
        check(plain.get() == value and undo_index(panel) == index + 1,
              "%r typed, then %s: the value %r, the undo index %d (was %d)" % (typed, what, plain.get(),
                                                                             undo_index(panel), index))
        click_param_field("tOther")
        check(undo_index(panel) == index + 1, "%r typed, %s, then a click elsewhere: the undo index %d (was %d)"
              % (typed, what, undo_index(panel), index))
        undo(panel)
        check(plain.get() == 4.0, "the undo of %r typed: %r" % (typed, plain.get()))

# Another popup (a menu of the menu bar, whose action may need the edit) commits the edit, as before
index = undo_index(panel)
click_param_field("tExpr")
keys("tExpr", line_end_key())
type_text(param_field("tExpr"), " + 1")
other_popup_round_trip("tExpr")
check(expr.getExpression(0)[0] == EXPR + " + 1" and undo_index(panel) == index + 1,
      "' + 1' typed, then another popup: the expression %r, the undo index %d (was %d)"
      % (expr.getExpression(0)[0], undo_index(panel), index))
click_param_field("tOther")
undo(panel)
check(expr.getExpression(0)[0] == EXPR, "the undo after another popup: %r" % (expr.getExpression(0)[0],))

# Set Key from the field's menu while '=' and a half-typed expression are typed in it: the refresh of the value
# keeps the text
index = undo_index(panel)
click_param_field("tPlain")
keys("tPlain", "Ctrl+A")
type_text(param_field("tPlain"), "=thisNode.tSrc.get() *")
popup_round_trip("tPlain", "Set Key")
check(plain.getNumKeys(0) == 1 and param_field("tPlain").text() == "=thisNode.tSrc.get() *",
      "Set Key with '=' and a half-typed expression: %d keys, the field shows %r"
      % (plain.getNumKeys(0), param_field("tPlain").text()))
type_text(param_field("tPlain"), " 3")
keys("tPlain", "Return")
check(plain.getExpression(0)[0] == "thisNode.tSrc.get() * 3",
      "the expression finished after Set Key: %r" % (plain.getExpression(0)[0],))
click_param_field("tOther")
check(undo_index(panel) == index + 2, "Set Key and the expression: the undo index %d (was %d)"
      % (undo_index(panel), index))
undo(panel)  # the expression
undo(panel)  # the key
check(plain.getExpression(0)[0] == "" and plain.getNumKeys(0) == 0 and undo_index(panel) == index,
      "the undo of Set Key and the expression: %r, %d keys, the undo index %d (was %d)"
      % (plain.getExpression(0)[0], plain.getNumKeys(0), undo_index(panel), index))

if synthetic_focus():
    # the expression changed while the window is inactive (a Python script): the typed text goes, the field shows
    # the new expression
    E30 = "thisNode.tSrc.get() * 30"
    click_param_field("tExpr")
    keys("tExpr", line_end_key())
    type_text(param_field("tExpr"), " + 1")
    window_round_trip("tExpr", lambda: (check(expr.setExpression(E30, False), "setExpression"), wait_idle()))
    check(param_field("tExpr").text() == E30, "the expression changed during a window switch: the field shows %r"
          % param_field("tExpr").text())
    index = undo_index(panel)
    click_param_field("tOther")
    check(expr.getExpression(0)[0] == E30 and undo_index(panel) == index,
          "the expression changed during a window switch, then a click elsewhere: %r, the undo index %d (was %d)"
          % (expr.getExpression(0)[0], undo_index(panel), index))
    check(expr.setExpression(EXPR, False), "setExpression")
    wait_idle()

    # the mouse over the node graph while the window is inactive doesn't take the focus that the field gets back
    # when the window is activated; a click in the field after that continues the edit
    index = undo_index(panel)
    w = click_param_field("tExpr")
    keys("tExpr", line_end_key())
    type_text(param_field("tExpr"), " + 1")

    window_round_trip("tExpr", hover_node_graph)
    check(NatronGuiTest.hasFocus(w.objectName()) and param_field("tExpr").text() == EXPR + " + 1",
          "' + 1' typed, the mouse over the node graph during a window switch: the field has the focus %r, shows %r"
          % (NatronGuiTest.hasFocus(w.objectName()), param_field("tExpr").text()))
    click_param_field("tExpr")
    check(param_field("tExpr").text() == EXPR + " + 1" and undo_index(panel) == index,
          "then a click in the field: it shows %r, the undo index %d (was %d)"
          % (param_field("tExpr").text(), undo_index(panel), index))
    keys("tExpr", "Return")
    check(expr.getExpression(0)[0] == EXPR + " + 1" and undo_index(panel) == index + 1,
          "then Return: the expression %r, the undo index %d (was %d)" % (expr.getExpression(0)[0],
                                                                         undo_index(panel), index))
    click_param_field("tOther")
    undo(panel)
    check(expr.getExpression(0)[0] == EXPR, "the undo after the hover: %r" % (expr.getExpression(0)[0],))

    # the mouse over the node graph, then back over the panel, to another field, while the window is inactive:
    # the panel (its page, which gets the Enter first) doesn't take the focus that the field gets back either, and
    # neither does the other field
    index = undo_index(panel)
    w = type_in_expression(" + 1")
    o = param_field("tOther")

    def hover_node_graph_and_back():
        hover_node_graph()
        NatronGuiTest.penEvent(o.objectName(), "move", o.width() / 2.0, o.height() / 2.0, "none")
        wait_idle()
    window_round_trip("tExpr", hover_node_graph_and_back)
    check(NatronGuiTest.hasFocus(w.objectName()) and param_field("tExpr").text() == EXPR + " + 1" and
          undo_index(panel) == index,
          "' + 1' typed, the mouse over the node graph and back over the panel during a window switch: the field has "
          "the focus %r, shows %r, the undo index %d (was %d)"
          % (NatronGuiTest.hasFocus(w.objectName()), param_field("tExpr").text(), undo_index(panel), index))
    click_param_field("tOther")
    check(expr.getExpression(0)[0] == EXPR + " + 1" and undo_index(panel) == index + 1,
          "then a click elsewhere: the expression %r, the undo index %d (was %d)" % (expr.getExpression(0)[0],
                                                                                    undo_index(panel), index))
    undo(panel)
    check(expr.getExpression(0)[0] == EXPR, "the undo after the hover back: %r" % (expr.getExpression(0)[0],))

    # the panel closed while the window is inactive with an edit kept: the edit ends as at a real focus out (the
    # expression is set), and the field shows the value when the panel is opened again
    index = undo_index(panel)
    click_param_field("tExpr")
    keys("tExpr", line_end_key())
    type_text(param_field("tExpr"), " + 1")
    window_round_trip("tExpr", lambda: close_settings_panel(node))
    check(expr.getExpression(0)[0] == EXPR + " + 1" and undo_index(panel) == index + 1,
          "the panel closed during a window switch: the expression %r, the undo index %d (was %d)"
          % (expr.getExpression(0)[0], undo_index(panel), index))
    open_settings_panel(node)
    click_page(node, "User")
    check_shows("tExpr", expr.get(), "the panel opened again after it was closed during a window switch")
    undo(panel)
    check(expr.getExpression(0)[0] == EXPR, "the undo after the panel was closed: %r" % (expr.getExpression(0)[0],))

# Clear expression from the field's menu while text typed in the shown expression is pending: the typed text goes
# with the expression, the field shows the value, and the focus out sets nothing (the one undo step is the menu's)
index = undo_index(panel)
click_param_field("tExpr")
keys("tExpr", line_end_key())
type_text(param_field("tExpr"), " + 1")
popup_round_trip("tExpr", "Clear expression")
check(expr.getExpression(0)[0] == "", "Clear expression with an edit pending: %r" % (expr.getExpression(0)[0],))
check_shows("tExpr", expr.get(), "Clear expression with an edit pending, the field focused")
click_param_field("tOther")
check(expr.getExpression(0)[0] == "" and undo_index(panel) == index + 1,
      "the focus out after Clear expression with an edit pending: the expression %r, the undo index %d (was %d)"
      % (expr.getExpression(0)[0], undo_index(panel), index))
check_shows("tExpr", expr.get(), "the focus out after Clear expression with an edit pending")
undo(panel)
check(expr.getExpression(0)[0] == EXPR, "undo of Clear expression with an edit pending: %r" % (expr.getExpression(0)[0],))

if synthetic_focus():
    # The settings panel floating, in its own window: a switch to another application from it keeps the edit, but
    # once the user works in Natron again, in the main window, or saves the project, the edit is committed as at a
    # real focus out
    panels = [p for p in all_widgets() if p.metaObject().className().endswith("NodeSettingsPanel")
              and p.objectName() == panel and p.isVisible()]
    check(len(panels) == 1, "%d visible settings panels named %s" % (len(panels), panel))
    check(QtCore.QMetaObject.invokeMethod(panels[0], "floatPanel"), "floatPanel() failed")
    wait_idle()

    # a click in the main window
    index = undo_index(panel)
    w = type_in_expression(" + 1")
    NatronGuiTest.setWindowActive(w.objectName(), False)
    wait_idle()
    check(expr.getExpression(0)[0] == EXPR and param_field("tExpr").text() == EXPR + " + 1",
          "' + 1' typed in a floating panel, a window switch: the expression %r, the field shows %r"
          % (expr.getExpression(0)[0], param_field("tExpr").text()))
    NatronGuiTest.penEvent("NodeGraph", "press", 100, 100, button="left")
    NatronGuiTest.penEvent("NodeGraph", "release", 100, 100, button="left")
    wait_idle()
    check(expr.getExpression(0)[0] == EXPR + " + 1" and undo_index(panel) == index + 1,
          "then a click in the main window: the expression %r, the undo index %d (was %d)"
          % (expr.getExpression(0)[0], undo_index(panel), index))
    check_shows("tExpr", expr.get(), "then a click in the main window")
    NatronGuiTest.setWindowActive(w.objectName(), True)
    wait_idle()
    undo(panel)
    check(expr.getExpression(0)[0] == EXPR, "the undo after the click in the main window: %r"
          % (expr.getExpression(0)[0],))

    # Save
    tmp = tempfile.mkdtemp(prefix="natron-field-focus-away-")
    try:
        index = undo_index(panel)
        w = type_in_expression(" + 2")
        NatronGuiTest.setWindowActive(w.objectName(), False)
        wait_idle()
        path = os.path.join(tmp, "kept.ntp")
        check(app.saveProject(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText),
              "saveProject(%s) failed" % path)
        check(expr.getExpression(0)[0] == EXPR + " + 2" and undo_index(panel) == index + 1,
              "' + 2' typed in a floating panel, a window switch, then Save: the expression %r, the undo index %d "
              "(was %d)" % (expr.getExpression(0)[0], undo_index(panel), index))
        with open(path) as f:
            check((EXPR + " + 2") in f.read(), "the saved project lacks the expression %r" % (EXPR + " + 2",))
        NatronGuiTest.setWindowActive(w.objectName(), True)
        wait_idle()
        undo(panel)
        check(expr.getExpression(0)[0] == EXPR, "the undo after Save: %r" % (expr.getExpression(0)[0],))

        # a copy saved by a script (app.saveProjectCopy()), as Save
        index = undo_index(panel)
        w = type_in_expression(" + 4")
        NatronGuiTest.setWindowActive(w.objectName(), False)
        wait_idle()
        path = os.path.join(tmp, "copy.ntp")
        check(app.saveProjectCopy(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText),
              "saveProjectCopy(%s) failed" % path)
        check(expr.getExpression(0)[0] == EXPR + " + 4" and undo_index(panel) == index + 1,
              "' + 4' typed in a floating panel, a window switch, then saveProjectCopy(): the expression %r, the undo "
              "index %d (was %d)" % (expr.getExpression(0)[0], undo_index(panel), index))
        with open(path) as f:
            check((EXPR + " + 4") in f.read(), "the saved copy lacks the expression %r" % (EXPR + " + 4",))
        NatronGuiTest.setWindowActive(w.objectName(), True)
        wait_idle()
        undo(panel)
        check(expr.getExpression(0)[0] == EXPR, "the undo after saveProjectCopy(): %r" % (expr.getExpression(0)[0],))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    # The node deleted from the main window while the panel's window is inactive with an edit kept: the Delete
    # commits the edit first, then the panel closes; the deletion undone, redone and undone again gives the node
    # back with that expression
    w = type_in_expression(" + 1")
    NatronGuiTest.setWindowActive(w.objectName(), False)
    wait_idle()
    app.clearSelection()
    app.selectNode(node, True)
    # the mouse over the node graph (which makes its undo stack the active one), then Delete there, in the main
    # window, which the floating panel's isn't
    for x in (100, 110):
        NatronGuiTest.penEvent("NodeGraph", "move", x, 100, "none")
        wait_idle()
    NatronGuiTest.sendKey("NodeGraph", "Delete")
    wait_idle()
    check(app.getNode(panel) is None, "the node deleted with an edit kept in its floating panel: still there")
    undo("NodeGraph")
    restored = app.getNode(panel)
    check(restored is not None, "the undo of the deletion: no node %s" % panel)
    check(restored.getParam("tExpr").getExpression(0)[0] == EXPR + " + 1",
          "the undo of the deletion: the expression %r" % (restored.getParam("tExpr").getExpression(0)[0],))
    redo("NodeGraph")
    check(app.getNode(panel) is None, "the redo of the deletion: the node is still there")
    undo("NodeGraph")
    restored = app.getNode(panel)
    check(restored is not None and restored.getParam("tExpr").getExpression(0)[0] == EXPR + " + 1",
          "the second undo of the deletion: %r" % (restored.getParam("tExpr").getExpression(0)[0] if restored else None,))
    check_close(restored.getParam("tExpr").get(), restored.getParam("tSrc").get() * 10 + 1, 1e-9,
                "the second undo of the deletion: the value")

    # The capture of the standard error sees an expression error (one that is valid when set, and fails when tSrc
    # is 2), so that the cases below can check that there is none
    bad = restored.getParam("tPlain")
    bad_src = restored.getParam("tSrc")
    bad_src.setValue(3.0)
    check(bad.setExpression("1.0 / (thisNode.tSrc.get() - 2)", False), "setExpression")
    out = captured_stderr(lambda: (bad_src.setValue(2.0), bad.get(), wait_idle()))
    check("ZeroDivisionError" in out, "an expression error is not seen on the standard error: %r" % (out,))
    bad.setExpression("", False)
    wait_idle()

    # The node removed by the node graph (kept for its undo) with no focus change, as a script can do, while no
    # window of Natron is active and an edit is kept: the panel is hidden, the node deactivated after it, and the
    # edit is dropped without an expression error; the removal undone gives the node back with its expression, and
    # its panel shows the value again, not the typed text, also when that value is 0 (the field's refresh with a
    # value equal to what its text reads as a number changes nothing)
    graphs = [g for g in all_widgets()
              if g.objectName() == "nodeGraph" and g.metaObject().className().endswith("NodeGraph")]
    check(len(graphs) == 1, "%d node graphs named nodeGraph" % len(graphs))
    check(restored.getParam("tExpr").setExpression(EXPR, False), "setExpression")
    restored.getParam("tSrc").setValue(0.0)
    wait_idle()
    check(restored.getParam("tExpr").get() == 0.0, "tExpr is %r, not 0" % (restored.getParam("tExpr").get(),))
    before = restored.getParam("tExpr").getExpression(0)[0]
    open_settings_panel(restored)
    click_page(restored, "User")
    w = type_in_expression(" + 5")
    NatronGuiTest.setWindowActive(w.objectName(), False)
    wait_idle()
    app.clearSelection()
    app.selectNode(restored, True)
    out = captured_stderr(lambda: (check(QtCore.QMetaObject.invokeMethod(graphs[0], "deleteSelection"),
                                         "deleteSelection() failed"), wait_idle()))
    check(app.getNode(panel) is None, "the node removed with an edit kept: still there")
    check("Error" not in out and "Traceback" not in out,
          "the node removed with an edit kept: an error %r" % (out,))
    NatronGuiTest.setWindowActive("NodeGraph", True)
    wait_idle()
    undo("NodeGraph")
    restored = app.getNode(panel)
    check(restored is not None and restored.getParam("tExpr").getExpression(0)[0] == before,
          "the undo of the removal with an edit kept: %r (was %r)"
          % (restored.getParam("tExpr").getExpression(0)[0] if restored else None, before))
    open_settings_panel(restored)
    click_page(restored, "User")
    check_shows("tExpr", restored.getParam("tExpr").get(), "the panel after the undo of the removal with an edit kept")

    # The node destroyed by a script while no window of Natron is active and an edit is kept: the panel is deleted
    # with the edit, and the node goes without an expression error
    open_settings_panel(restored)
    click_page(restored, "User")
    w = type_in_expression(" + 3")
    NatronGuiTest.setWindowActive(w.objectName(), False)
    wait_idle()
    out = captured_stderr(lambda: (restored.destroy(), wait_idle()))
    check("Error" not in out and "Traceback" not in out,
          "the node destroyed by a script with an edit kept: an error %r" % (out,))
    check(app.getNode(panel) is None, "the node destroyed by a script with an edit kept: still there")
    NatronGuiTest.setWindowActive("NodeGraph", True)
    wait_idle()
