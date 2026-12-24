# Properties panel: a multi-line text field commits only a changed text. Keys that change nothing (the arrows, Ctrl+C)
# and then a click elsewhere add no undo step; Ctrl+Return commits the typed text with one undo step, and the focus
# out after it adds no second one. Plain and rich text fields, the rich one also with a value set from Python
# without the font tags that the field adds.
import NatronEngine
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


for param in (plain, rich, rich_py):
    name = param.getScriptName()
    value = param.get()
    index = undo_index(panel)
    for sequence in ("", "Left", "Right,Up,Down", "Ctrl+A,Ctrl+C", "End,Home"):
        w = click_param_field(name, "AnimatingTextEdit", count=1)
        if sequence:
            field_keys(w, sequence)
        click_param_field("tOther", count=1)
        check(undo_index(panel) == index and param.get() == value,
              "%s: %r in the text field, then a click elsewhere: the undo index %d (was %d), the value %r (was %r)"
              % (name, sequence, undo_index(panel), index, param.get(), value))

# Ctrl+Return commits the typed text, with one undo step; the focus out after it adds none
index = undo_index(panel)
w = click_param_field("tText", "AnimatingTextEdit", count=1)
field_keys(w, document_end_key())
type_text(w, " more")
field_keys(w, "Ctrl+Return")
committed = plain.get()
check(committed == "first line more" and w.toPlainText() == committed,
      "Ctrl+Return committed %r, the field shows %r" % (committed, w.toPlainText()))
check(undo_index(panel) == index + 1, "Ctrl+Return: the undo index %d (was %d)" % (undo_index(panel), index))
click_param_field("tOther", count=1)
check(undo_index(panel) == index + 1 and plain.get() == committed,
      "the click elsewhere after Ctrl+Return: the undo index %d (was %d), the value %r"
      % (undo_index(panel), index + 1, plain.get()))
undo(panel)
check(plain.get() == "first line", "undo of the text committed by Ctrl+Return: %r" % plain.get())
redo(panel)
check(plain.get() == committed, "redo: %r" % plain.get())
# typed text, then a click elsewhere: one undo step
index = undo_index(panel)
w = click_param_field("tText", "AnimatingTextEdit", count=1)
field_keys(w, document_end_key())
type_text(w, "!")
click_param_field("tOther", count=1)
check(plain.get() == committed + "!" and undo_index(panel) == index + 1,
      "! typed, then a click elsewhere: the value %r, the undo index %d (was %d)" % (plain.get(), undo_index(panel), index))
