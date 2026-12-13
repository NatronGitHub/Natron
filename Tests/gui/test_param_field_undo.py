# Properties panel: Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y in a parameter's field. While a value is being typed (not yet
# committed by Return or the focus out), they undo and redo the typed text, in the field; once it is committed, they
# are Edit > Undo and Edit > Redo, on the panel's history, also in the field that keeps the focus after Return. A
# dialog's field (the rename dialog of the node graph) keeps its own text undo, and a multi-line text field (a
# QTextEdit) its own. On macOS, the Ctrl of these key sequences is Cmd, and the cursor moves to the start and the end
# of a field with Control+Left and Control+Right (standard_key()), not Home and End.
import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode("fr.inria.built-in.Group")
check(node is not None, "createNode(Group) failed")
panel = node.getScriptName()
plain = node.createDoubleParam("tPlain", "Plain")
other = node.createDoubleParam("tOther", "Other")
name = node.createStringParam("tName", "Name")
text = node.createStringParam("tText", "Text")
text.setType(NatronEngine.StringParam.TypeEnum.eStringTypeMultiLine)
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")
REDO_KEYS = [k for k in ("Ctrl+Shift+Z", "Ctrl+Y")
             if QtGui.QKeySequence(k) in QtGui.QKeySequence.keyBindings(QtGui.QKeySequence.Redo)]
check(REDO_KEYS, "no redo key sequence of this platform among Ctrl+Shift+Z and Ctrl+Y")
LINE_START = standard_key("MoveToStartOfLine")
LINE_END = standard_key("MoveToEndOfLine")


def field(param_name, class_name="SpinBox"):
    boxes = param_widgets(param_name, class_name)
    check(len(boxes) == 1, "%s: %d %s" % (param_name, len(boxes), class_name))
    boxes[0].setObjectName("f_" + param_name)
    return boxes[0]


def click_in(param_name, class_name="SpinBox"):
    w = field(param_name, class_name)
    click(w.objectName(), w.width() / 2.0, w.height() / 2.0)
    return w


def keys(w, sequence):
    NatronGuiTest.sendKey(w.objectName(), sequence)
    wait_idle()


# a committed value, with its undo step
click_in("tPlain")
keys(field("tPlain"), "Ctrl+A,2,Return")
check_close(plain.get(), 2.0, 1e-9, "2 typed and Return")
step = undo_action_text()
check(step == "Undo Set value of %s.Plain" % panel, "the undo step of 2 typed: %r" % step)
index = undo_index(panel)

# While typing: Ctrl+Z undoes the typed text in the field, the redo keys type it again; the panel's history stays
for redo_keys in REDO_KEYS:
    w = field("tPlain")
    keys(w, "Ctrl+A,7")
    check(w.text() == "7", "7 typed: %r" % w.text())
    keys(w, "Ctrl+Z")
    check(w.text() == "2" and plain.get() == 2.0 and undo_index(panel) == index,
          "Ctrl+Z while 7 is typed: the field shows %r, the value %r, the undo index %d (was %d)"
          % (w.text(), plain.get(), undo_index(panel), index))
    keys(w, redo_keys)
    check(w.text() == "7" and plain.get() == 2.0 and undo_index(panel) == index,
          "%s after Ctrl+Z while typing: the field shows %r, the value %r, the undo index %d (was %d)"
          % (redo_keys, w.text(), plain.get(), undo_index(panel), index))
    keys(w, "Ctrl+Z")
    check(w.text() == "2", "Ctrl+Z again: %r" % w.text())

# Several edits typed: Ctrl+Z undoes them one by one, never the committed value
w = field("tPlain")
keys(w, "%s,5,%s,1" % (LINE_END, LINE_START))
typed = w.text()
keys(w, "Ctrl+Z")
keys(w, "Ctrl+Z")
check(w.text() == "2" and plain.get() == 2.0 and undo_index(panel) == index,
      "two Ctrl+Z after %r typed: the field shows %r, the value %r, the undo index %d (was %d)"
      % (typed, w.text(), plain.get(), undo_index(panel), index))
# one Ctrl+Z more than the typed edits is Edit > Undo: it undoes the committed 2, never the text typed before Return
keys(w, "Ctrl+Z")
check(plain.get() == 0.0 and float(w.text()) == 0.0 and undo_index(panel) == index - 1,
      "a third Ctrl+Z: the value %r, the field shows %r, the undo index %d (was %d)"
      % (plain.get(), w.text(), undo_index(panel), index))
keys(w, REDO_KEYS[0])
check(plain.get() == 2.0 and float(w.text()) == 2.0 and undo_index(panel) == index,
      "redo after the third Ctrl+Z: the value %r, the field shows %r" % (plain.get(), w.text()))

# Right after Return, the field still has the focus: Ctrl+Z is Edit > Undo, which undoes the parameter change, and the
# redo keys are Edit > Redo
for redo_keys in REDO_KEYS:
    keys(w, "Ctrl+A,3,Return")
    check_close(plain.get(), 3.0, 1e-9, "3 typed and Return")
    keys(w, "Ctrl+Z")
    check_close(plain.get(), 2.0, 1e-9, "Ctrl+Z in the field after Return")
    check(float(w.text()) == 2.0, "the field after Ctrl+Z after Return: %r" % w.text())
    keys(w, redo_keys)
    check_close(plain.get(), 3.0, 1e-9, "%s in the field after Ctrl+Z after Return" % redo_keys)
    keys(w, "Ctrl+Z")
    check_close(plain.get(), 2.0, 1e-9, "Ctrl+Z again")
# Two values typed in a row in the field, each with Return: two undo steps, Ctrl+Z undoes only the second
keys(w, "Ctrl+A,4,Return")
keys(w, "Ctrl+A,5,Return")
check(undo_index(panel) == index + 2, "4 and 5 typed with Return: the undo index %d (was %d)" % (undo_index(panel), index))
keys(w, "Ctrl+Z")
check_close(plain.get(), 4.0, 1e-9, "Ctrl+Z after 4 and 5 typed with Return")
keys(w, "Ctrl+Z")
check_close(plain.get(), 2.0, 1e-9, "a second Ctrl+Z after 4 and 5 typed with Return")
# Ctrl+Z twice after Return: the first undoes the edit, the second the edit before it, in another parameter
click_in("tOther")
keys(field("tOther"), "Ctrl+A,6,Return")
click_in("tPlain")
keys(field("tPlain"), "Ctrl+A,8,Return")
keys(field("tPlain"), "Ctrl+Z")
keys(field("tPlain"), "Ctrl+Z")
check(plain.get() == 2.0 and other.get() == 0.0,
      "two Ctrl+Z after Return: Plain %r, Other %r" % (plain.get(), other.get()))
keys(field("tPlain"), REDO_KEYS[0])
keys(field("tPlain"), REDO_KEYS[0])
check(plain.get() == 8.0 and other.get() == 6.0,
      "two redo after Return: Plain %r, Other %r" % (plain.get(), other.get()))
# typing after Return makes Ctrl+Z the field's again
keys(field("tPlain"), "Ctrl+A,9")
keys(field("tPlain"), "Ctrl+Z")
check(plain.get() == 8.0 and float(field("tPlain").text()) == 8.0,
      "Ctrl+Z while typing after an undo: Plain %r, the field %r" % (plain.get(), field("tPlain").text()))
click_in("tOther")

# A string field (a LineEdit): the same
click_in("tName", "LineEdit")
w = field("tName", "LineEdit")
w.selectAll()
type_text(w, "first")
press_key(w, "Return")
wait_idle()
check(name.get() == "first", "first typed and Return: %r" % name.get())
type_text(w, "x")
keys(w, "Ctrl+Z")
check(w.text() == "first" and name.get() == "first", "Ctrl+Z while x is typed in the string field: %r, %r"
      % (w.text(), name.get()))
press_key(w, "Return")
wait_idle()
keys(w, "Ctrl+Z")
check(name.get() == "", "Ctrl+Z after Return in the string field: %r" % name.get())
keys(w, REDO_KEYS[0])
check(name.get() == "first", "redo after Return in the string field: %r" % name.get())

# A multi-line text field (a QTextEdit, committed at the focus out or Ctrl+Return): its own text undo while typing
click_in("tText", "AnimatingTextEdit")
w = field("tText", "AnimatingTextEdit")
type_text(w, "abc")
check(w.toPlainText() == "abc", "abc typed in the text field: %r" % w.toPlainText())
keys(w, "Ctrl+Z")
check(w.toPlainText() == "" and text.get() == "", "Ctrl+Z while abc is typed in the text field: %r, the value %r"
      % (w.toPlainText(), text.get()))
keys(w, REDO_KEYS[0])
check(w.toPlainText() == "abc" and text.get() == "", "redo in the text field: %r, the value %r"
      % (w.toPlainText(), text.get()))
click_in("tOther")
check(text.get() == "abc", "the text field committed at the focus out: %r" % text.get())

# A dialog's field keeps its own text undo: Ctrl+Z in the rename dialog undoes nothing in the main window
dot_node = dot("Renamed", 0, 0)
app.selectNode(dot_node, True)
NatronGuiTest.sendKey("NodeGraph", "N")
wait_idle()
dialogs = [d for d in top_level_widgets() if d.metaObject().className() == "Natron::EditNodeNameDialog" and d.isVisible()]
check(len(dialogs) == 1, "N did not open the rename dialog: %r" % dialogs)
dialog_field = dialogs[0].findChild(QtWidgets.QLineEdit)
dialog_field.setObjectName("f_rename")
step = undo_action_text()
keys(dialog_field, "Ctrl+Z")
check(dialog_field.text() == "Renamed" and dot_node.getLabel() == "Renamed" and undo_action_text() == step,
      "Ctrl+Z with nothing typed in the rename dialog: the field %r, the label %r, Edit > Undo %r (was %r)"
      % (dialog_field.text(), dot_node.getLabel(), undo_action_text(), step))
keys(dialog_field, LINE_END + ",X")
keys(dialog_field, "Ctrl+Z")
check(dialog_field.text() == "Renamed" and undo_action_text() == step,
      "Ctrl+Z after X typed in the rename dialog: the field %r, Edit > Undo %r" % (dialog_field.text(), undo_action_text()))
press_key(dialog_field, "Escape")
wait_idle()
check(dot_node.getLabel() == "Renamed", "Escape in the rename dialog: %r" % dot_node.getLabel())
