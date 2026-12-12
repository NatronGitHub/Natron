# Node Graph (#2316, https://github.com/NatronGitHub/Natron/issues/2316): selecting nodes (click, Shift+click,
# rubber band, Ctrl+A, upstream/downstream with the arrow keys), moving them with the mouse, renaming (N, then Return
# or a click elsewhere, which rename, or Escape, which cancels, also where the dialog's hide deactivates it: #2789,
# https://github.com/NatronGitHub/Natron/issues/2789),
# disabling (D), deleting (Backspace) and rearranging (L) them, with the undo and redo of each edit. A name erased, or
# refused (the script name of another node), renames nothing and adds no undo step.
import os

import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

QtCore, QtGui, QtWidgets = qt_modules()


# a -> b -> c, and d alone
a = dot("A", 0, 0)
b = dot("B", 0, 150)
c = dot("C", 0, 300)
d = dot("D", 300, 0)
b.connectInput(0, a)
c.connectInput(0, b)
app.clearSelection()
wait_idle()

# click, Shift+click (adds, and removes a selected node), click in an empty area (clears)
click("NodeGraph", *node_center(a))
check(selected_names() == ["A"], "click on A: %r" % selected_names())
click("NodeGraph", *node_center(b))
check(selected_names() == ["B"], "click on B: %r" % selected_names())
click("NodeGraph", *node_center(d), modifiers="Shift")
check(selected_names() == ["B", "D"], "Shift+click on D: %r" % selected_names())
click("NodeGraph", *node_center(b), modifiers="Shift")
check(selected_names() == ["D"], "Shift+click on the selected B: %r" % selected_names())
click("NodeGraph", 600, 600)
check(selected_names() == [], "click in an empty area: %r" % selected_names())

# a rubber band selects the nodes it touches
NatronGuiTest.drag("NodeGraph", -100, -50, 150, 200)
wait_idle()
check(selected_names() == ["A", "B"], "rubber band around A and B: %r" % selected_names())

# Ctrl+A selects all the nodes
NatronGuiTest.sendKey("NodeGraph", "Ctrl+A")
wait_idle()
check(set(["A", "B", "C", "D"]) <= set(selected_names()), "Ctrl+A: %r" % selected_names())

# Up / Down select the input / the output of the selected node
click("NodeGraph", 600, 600)  # a click on a selected node keeps the selection (to drag it)
click("NodeGraph", *node_center(b))
NatronGuiTest.sendKey("NodeGraph", "Up")
wait_idle()
check(selected_names() == ["A"], "Up from B: %r" % selected_names())
NatronGuiTest.sendKey("NodeGraph", "Down")
NatronGuiTest.sendKey("NodeGraph", "Down")
wait_idle()
check(selected_names() == ["C"], "Down, Down from A: %r" % selected_names())

# drag a node: it moves by the mouse motion, the others don't; undo / redo
pos_b, pos_a = b.getPosition(), a.getPosition()
x0, y0 = node_center(b)
NatronGuiTest.drag("NodeGraph", x0, y0, x0 + 120, y0 + 40)
wait_idle()
moved = b.getPosition()
check_close(moved[0] - pos_b[0], 120, 1, "B moved in x")
check_close(moved[1] - pos_b[1], 40, 1, "B moved in y")
check(a.getPosition() == pos_a, "A moved: %r" % (a.getPosition(),))
# the undo step is named from the start (it used to be named only once undone: "Undo" in the Edit menu)
check(app.getUndoHistory()[-1] == "Move node(s)", "the undo step of the move: %r" % app.getUndoHistory()[-1:])
undo()
check(b.getPosition() == pos_b, "undo did not move B back: %r" % (b.getPosition(),))
redo()
check(b.getPosition() == moved, "redo did not move B again: %r, expected %r" % (b.getPosition(), moved))
undo()

# dragging one of the selected nodes moves all of them
app.setSelection([a, d])
pos_d = d.getPosition()
x0, y0 = node_center(a)
NatronGuiTest.drag("NodeGraph", x0, y0, x0 - 50, y0 - 70)
wait_idle()
check_close(a.getPosition()[0] - pos_a[0], -50, 1, "A moved with the selection")
check_close(d.getPosition()[1] - pos_d[1], -70, 1, "D moved with the selection")
undo()
check(a.getPosition() == pos_a and d.getPosition() == pos_d, "undo did not move the selection back")

class HideDeactivates(QtCore.QObject):
    """An event filter that deactivates a dialog when it is hidden, at once, as some window managers do (openbox): the
    hide of an accepted rename dialog must not reject it (#2789, https://github.com/NatronGitHub/Natron/issues/2789).
    """

    def eventFilter(self, obj, event):
        if event.type() == QtCore.QEvent.Hide:
            QtWidgets.QApplication.sendEvent(obj, QtCore.QEvent(QtCore.QEvent.ActivationChange))
        return False


def rename_dialogs():
    """The rename dialogs shown (a closed one is deleted later)."""
    return [w for w in top_level_widgets()
            if w.metaObject().className() == "Natron::EditNodeNameDialog" and w.isVisible()]


def rename_dialog(node, label, hide_deactivates):
    """N with node selected (the node graph has the focus): the field of the rename dialog, showing label; the dialog
    deactivates itself when it is hidden if hide_deactivates (HideDeactivates)."""
    app.selectNode(node, True)
    NatronGuiTest.sendKey("NodeGraph", "N")
    wait_idle()
    dialogs = rename_dialogs()
    check(len(dialogs) == 1, "N did not open the rename dialog: %r" % dialogs)
    dialog = dialogs[0]
    # kept until the end: the dialog doesn't own the filter, and a top-level widget whose last Python reference goes
    # is deleted by PySide
    _kept.append(dialog)
    if hide_deactivates:
        _kept.append(HideDeactivates())
        dialog.installEventFilter(_kept[-1])
    # the dialog is accepted or rejected once: its handler runs once (the hide of a closed dialog doesn't close it
    # again)
    _finished[:] = []
    dialog.finished.connect(lambda result: _finished.append(result))
    field = dialog.findChild(QtWidgets.QLineEdit)
    check(field is not None and field.text() == label, "the rename field: %r" % (field and field.text()))
    check(field.selectedText() == label, "the rename field opens with %r selected, not its name" % field.selectedText())
    return field


def check_closed_once(what):
    """The rename dialog is closed, and was accepted or rejected once (QDialog.finished, the signal of its handler)."""
    check(not rename_dialogs(), "%s left the rename dialog open" % what)
    check(len(_finished) == 1, "%s closed the rename dialog %d times: %r" % (what, len(_finished), _finished))


_kept = []
_finished = []
NO_FOCUS = os.environ.get("NATRON_TEST_NO_FOCUS", "") not in ("", "0")

# N renames the selected node: type the new name in the dialog and Return, also where the dialog's hide deactivates it
label = "D"
for hide_deactivates in (False, True):
    what = " (the hide deactivates the dialog)" if hide_deactivates else ""
    field = rename_dialog(d, label, hide_deactivates)
    new_label = "Renamed" + ("2" if hide_deactivates else "")
    type_text(field, new_label)  # replaces the selected name
    check(field.text() == new_label, "typed name: %r" % field.text())
    index = undo_index("NodeGraph")
    press_key(field, "Return")  # the field ignores Return: the dialog gets it
    wait_idle()
    check_closed_once("Return" + what)
    check(undo_index("NodeGraph") == index + 1, "Return in the rename dialog%s: the undo index went from %d to %d"
          % (what, index, undo_index("NodeGraph")))
    check(d.getLabel() == new_label, "N did not rename %s%s: label %r" % (label, what, d.getLabel()))
    undo()
    check(d.getLabel() == label, "undo did not restore the name%s: %r" % (what, d.getLabel()))
    redo()
    check(d.getLabel() == new_label, "redo did not rename %s again%s: %r" % (label, what, d.getLabel()))
    label = new_label
# Escape cancels the rename: the name and the undo history stay
field = rename_dialog(d, label, True)
type_text(field, "Cancelled")  # replaces the selected name
index = undo_index("NodeGraph")
press_key(field, "Escape")
wait_idle()
check_closed_once("Escape")
check(d.getLabel() == label, "Escape in the rename dialog renamed D: %r" % d.getLabel())
check(undo_index("NodeGraph") == index, "Escape in the rename dialog: the undo index went from %d to %d"
      % (index, undo_index("NodeGraph")))


def click_elsewhere(dialog):
    """What a click in another window does to the rename dialog: it deactivates it."""
    if NO_FOCUS:
        # no window is active: send the activation change that the click makes
        QtWidgets.QApplication.sendEvent(dialog, QtCore.QEvent(QtCore.QEvent.ActivationChange))
    else:
        dialog.parentWidget().window().activateWindow()
    wait_until(lambda: not rename_dialogs(), 5.0)


# a click elsewhere, which deactivates the dialog, commits the typed name, with one undo step, as Return does
field = rename_dialog(d, label, True)
type_text(field, "Elsewhere")
index = undo_index("NodeGraph")
click_elsewhere(rename_dialogs()[0])
check_closed_once("a click elsewhere")
check(d.getLabel() == "Elsewhere", "a click elsewhere did not rename D: %r" % d.getLabel())
check(undo_index("NodeGraph") == index + 1, "a click elsewhere in the rename dialog: the undo index went from %d to %d"
      % (index, undo_index("NodeGraph")))
undo()
check(d.getLabel() == label, "undo of the rename by a click elsewhere: %r" % d.getLabel())
redo()
label = "Elsewhere"
# with nothing typed, a click elsewhere, or Return, adds no undo step
for close in ("click", "Return"):
    field = rename_dialog(d, label, True)
    index = undo_index("NodeGraph")
    if close == "click":
        click_elsewhere(rename_dialogs()[0])
    else:
        press_key(field, "Return")
        wait_idle()
    check_closed_once("%s with the name unchanged" % close)
    # the index, not the text of Edit > Undo: the last step is already a "Rename node"
    check(d.getLabel() == label and undo_index("NodeGraph") == index,
          "%s with the name unchanged: the label %r, the undo index went from %d to %d"
          % (close, d.getLabel(), index, undo_index("NodeGraph")))
# the name erased (Backspace on the selected name, or spaces typed over it): a click elsewhere, or Return, renames
# nothing and adds no undo step, without an error dialog
for close, typed in (("click", None), ("Return", None), ("click", "  ")):
    what = "%s with the name %s" % (close, "erased" if typed is None else "replaced by spaces")
    field = rename_dialog(d, label, True)
    if typed is None:
        press_key(field, "Backspace")
    else:
        type_text(field, typed)
    check(field.text().strip() == "", "%s: the field shows %r" % (what, field.text()))
    index = undo_index("NodeGraph")
    NatronGuiTest.clearDialogLog()
    if close == "click":
        click_elsewhere(rename_dialogs()[0])
    else:
        press_key(field, "Return")
        wait_idle()
    check_closed_once(what)
    check(d.getLabel() == label and d.getScriptName() == label, "%s renamed D: label %r, script name %r"
          % (what, d.getLabel(), d.getScriptName()))
    check(undo_index("NodeGraph") == index, "%s: the undo index went from %d to %d"
          % (what, index, undo_index("NodeGraph")))
    check(NatronGuiTest.getDialogLog() == [], "%s showed %r" % (what, NatronGuiTest.getDialogLog()))
# a name refused by Natron (the script name of another node) shows why, renames nothing and adds no undo step that
# renames nothing
field = rename_dialog(d, label, True)
type_text(field, b.getScriptName())
index = undo_index("NodeGraph")
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["ok"])
press_key(field, "Return")
wait_idle()
check_closed_once("Return with the name of B")
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["type"] == "dialog", "the name of B: the dialogs shown %r" % (log,))
check(d.getLabel() == label and d.getScriptName() == label, "the name of B renamed D: label %r, script name %r"
      % (d.getLabel(), d.getScriptName()))
check(undo_index("NodeGraph") == index, "the name of B, refused: the undo index went from %d to %d"
      % (index, undo_index("NodeGraph")))

# D disables the selected nodes; undo enables them again (Dots have no "disable" parameter)
g1 = app.createNode(GENERATOR)
g1.setPosition(600, 0)
g2 = app.createNode(GENERATOR)
g2.setPosition(800, 0)
wait_idle()
app.setSelection([g1, g2])
NatronGuiTest.sendKey("NodeGraph", "D")
wait_idle()
check(g1.getParam("disableNode").get() and g2.getParam("disableNode").get(), "D did not disable the generators")
undo()
check(not g1.getParam("disableNode").get() and not g2.getParam("disableNode").get(), "undo did not enable them")
redo()
check(g1.getParam("disableNode").get(), "redo did not disable them")
undo()

# Backspace deletes the selected node; undo restores it with its connections
app.selectNode(b, True)
NatronGuiTest.sendKey("NodeGraph", "Backspace")
wait_idle()
check(app.getNode("B") is None, "Backspace did not delete B")
undo()
b = app.getNode("B")
check(b is not None, "undo did not restore B")
check(input_name(b, 0) == "A" and input_name(c, 0) == "B", "undo did not restore the connections: B<-%r, C<-%r"
      % (input_name(b, 0), input_name(c, 0)))
redo()
check(app.getNode("B") is None, "redo did not delete B again")
undo()
b = app.getNode("B")

# L rearranges the selected nodes: positions change, undo restores them
a.setPosition(0, 0)
b.setPosition(400, 37)
c.setPosition(-300, 81)
wait_idle()
before = [n.getPosition() for n in (a, b, c)]
app.setSelection([a, b, c])
NatronGuiTest.sendKey("NodeGraph", "L")
wait_idle()
after = [n.getPosition() for n in (a, b, c)]
check(after != before, "L did not move the nodes: %r" % after)
# A -> B -> C are arranged from top to bottom
check(after[0][1] < after[1][1] < after[2][1], "L did not arrange A, B, C from top to bottom: %r" % after)
undo()
check([n.getPosition() for n in (a, b, c)] == before,
      "undo did not restore the positions: %r" % [n.getPosition() for n in (a, b, c)])
