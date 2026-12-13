# Properties panel: a multi-line text field commits only a changed text. Keys that change nothing (the arrows, Ctrl+C)
# and then a click elsewhere add no undo step; Ctrl+Return commits the typed text with one undo step, and the focus
# out after it adds no second one. Plain and rich text fields, the rich one also with a value set from Python
# without the font tags that the field adds. The key that moves the cursor to the end of the text is that of this
# platform (standard_key()): Ctrl+End on Linux and Windows, Cmd+Down on macOS.
import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode("fr.inria.built-in.Group")
check(node is not None, "createNode(Group) failed")
panel = node.getScriptName()
other = node.createDoubleParam("tOther", "Other")
plain = node.createStringParam("tText", "Text")
plain.setType(NatronEngine.StringParam.TypeEnum.eStringTypeMultiLine)
plain.setValue("first line")
rich = node.createStringParam("tRich", "Rich")
rich.setType(NatronEngine.StringParam.TypeEnum.eStringTypeRichTextMultiLine)
rich_py = node.createStringParam("tRichPy", "Rich from Python")
rich_py.setType(NatronEngine.StringParam.TypeEnum.eStringTypeRichTextMultiLine)
rich_py.setValue("hello")
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")
TEXT_END = standard_key("MoveToEndOfDocument")


def field(param_name, class_name):
    widgets = param_widgets(param_name, class_name)
    check(len(widgets) == 1, "%s: %d %s" % (param_name, len(widgets), class_name))
    widgets[0].setObjectName("f_" + param_name)
    return widgets[0]


def click_in(param_name, class_name="AnimatingTextEdit"):
    w = field(param_name, class_name)
    click(w.objectName(), w.width() / 2.0, w.height() / 2.0)
    return w


def keys(w, sequence):
    NatronGuiTest.sendKey(w.objectName(), sequence)
    wait_idle()


for param in (plain, rich, rich_py):
    name = param.getScriptName()
    value = param.get()
    index = undo_index(panel)
    for sequence in ("", "Left", "Right,Up,Down", "Ctrl+A,Ctrl+C", "End,Home"):
        w = click_in(name)
        if sequence:
            keys(w, sequence)
        click_in("tOther", "SpinBox")
        check(undo_index(panel) == index and param.get() == value,
              "%s: %r in the text field, then a click elsewhere: the undo index %d (was %d), the value %r (was %r)"
              % (name, sequence, undo_index(panel), index, param.get(), value))

# Ctrl+Return commits the typed text, with one undo step; the focus out after it adds none
index = undo_index(panel)
w = click_in("tText")
keys(w, TEXT_END)
type_text(w, " more")
keys(w, "Ctrl+Return")
committed = plain.get()
check(committed == "first line more" and w.toPlainText() == committed,
      "Ctrl+Return committed %r, the field shows %r" % (committed, w.toPlainText()))
check(undo_index(panel) == index + 1, "Ctrl+Return: the undo index %d (was %d)" % (undo_index(panel), index))
click_in("tOther", "SpinBox")
check(undo_index(panel) == index + 1 and plain.get() == committed,
      "the click elsewhere after Ctrl+Return: the undo index %d (was %d), the value %r"
      % (undo_index(panel), index + 1, plain.get()))
undo(panel)
check(plain.get() == "first line", "undo of the text committed by Ctrl+Return: %r" % plain.get())
redo(panel)
check(plain.get() == committed, "redo: %r" % plain.get())
# typed text, then a click elsewhere: one undo step
index = undo_index(panel)
w = click_in("tText")
keys(w, TEXT_END)
type_text(w, "!")
click_in("tOther", "SpinBox")
check(plain.get() == committed + "!" and undo_index(panel) == index + 1,
      "! typed, then a click elsewhere: the value %r, the undo index %d (was %d)" % (plain.get(), undo_index(panel), index))
