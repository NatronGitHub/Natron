# Regression test for #1897: the font size, family and colour fields of a label editor follow the label after
# an undo or a Python setValue(), as Bold and Italic do (#1895). They kept the value of the last change in the
# editor, so the size field showed the undone size, and the next text edit wrote the label with it again.
# Each change is made as the user does (a typed size, a picked font, a typed font, a colour picked in the colour
# dialog), then undone with the panel's Undo button.
# The typed font is committed once, on Return, not at each keystroke (Qt 6's QFontComboBox emits currentFontChanged
# at each edit of its line edit), and rebuilding the font list, which selects the same font again, changes nothing.
import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

# the backdrop label isn't undoable (it doesn't evaluate on change), a rich-text user parameter is
bd = app.createNode("fr.inria.built-in.BackDrop")
check(bd is not None, "createNode(BackDrop) failed")
note = bd.createStringParam("note", "Note")
check(note is not None, "createStringParam() failed")
note.setType(NatronEngine.StringParam.TypeEnum.eStringTypeRichTextMultiLine)
bd.refreshUserParamsGUI()
wait_idle()
open_settings_panel(bd)

widgets = all_widgets()
editors = [w for w in widgets if w.objectName() == note.getScriptName()
           and any(isinstance(c, QtWidgets.QFontComboBox) and w.isAncestorOf(c) for c in widgets)]
check(len(editors) == 1, "%d label editors" % len(editors))
editor = editors[0]


def find(cls, tip):
    """The widget of class cls in the editor whose tooltip contains tip (any tooltip if tip is None)."""
    found = [w for w in widgets if isinstance(w, cls) and editor.isAncestorOf(w)
             and (tip is None or tip in w.toolTip())]
    check(len(found) == 1, "%d %s in the label editor" % (len(found), tip or cls.__name__))
    return found[0]


font_combo = find(QtWidgets.QFontComboBox, None)
color_button = find(QtWidgets.QPushButton, "Font color")
size_field = find(QtWidgets.QLineEdit, "Font size")
text_edit = find(QtWidgets.QTextEdit, None)
# the panel's Undo button: in its header, a child of the panel that holds the editor
undo_buttons = [w for w in widgets if isinstance(w, QtWidgets.QPushButton) and "Undo the last change" in w.toolTip()
                and w.parentWidget() is not None and w.parentWidget().parentWidget() is not None
                and w.parentWidget().parentWidget().isAncestorOf(editor)]
check(len(undo_buttons) == 1, "%d Undo buttons in the panel" % len(undo_buttons))
undo_button = undo_buttons[0]
# keep the Python object of the panel: when it is freed, PySide invalidates the one of its button
panel = undo_button.parentWidget().parentWidget()


def edit_text(text):
    """Types text in the label editor and leaves the field."""
    text_edit.setPlainText(text)
    check(QtCore.QMetaObject.invokeMethod(text_edit, "editingFinished"), "editingFinished() failed")
    wait_idle()


def start(value):
    """Undoes every edit of the panel, then sets the note from Python (not an undo step).

    Consecutive edits of a parameter are one undo step (KnobUndoCommand::mergeWith()): with an empty undo
    history, the next change is a step of its own, and its undo goes back to value.
    """
    for _ in range(100):
        if not undo_button.isEnabled():
            break
        undo_button.click()
        wait_idle()
    check(not undo_button.isEnabled(), "the undo history of the panel is not empty")
    note.setValue(value)
    wait_idle()


def undo():
    """Clicks the Undo button of the panel."""
    check(undo_button.isEnabled(), "nothing to undo")
    undo_button.click()
    wait_idle()


def tag(size, color, family):
    """The font tag that the editor writes."""
    return '<font size="%d" color="%s" face="%s">' % (size, color, family)


family = font_combo.currentFont().family()
other_families = [font_combo.itemText(i) for i in range(font_combo.count()) if font_combo.itemText(i) != family]
check(len(other_families) > 0, "only one font in the font field")
other_family = other_families[0]
plain = tag(6, "#000000", family) + "font note</font>"


def check_fields(size, family, what):
    """Checks the size and family fields of the editor."""
    check(size_field.text() == str(size), "%s: the size field shows %r, not %d" % (what, size_field.text(), size))
    shown = font_combo.currentFont().family()
    check(shown == family, "%s: the font field shows %r, not %r" % (what, shown, family))


def check_edit(expected_tag, what):
    """Edits the text and checks the font tag that the editor writes."""
    edit_text("edited note")
    value = note.getValue()
    check(value == expected_tag + "edited note</font>", "%s: the edited note is %r" % (what, value))


# size: type it in the field and press Return, then undo
start(plain)
check_fields(6, family, "the note at size 6")
size_field.setText("12")
check(QtCore.QMetaObject.invokeMethod(size_field, "returnPressed"), "returnPressed() failed")
wait_idle()
check(note.getValue() == tag(12, "#000000", family) + "font note</font>", "after the size change: %r" % note.getValue())
undo()
check(note.getValue() == plain, "after the size change and undo: the note is %r" % note.getValue())
check_fields(6, family, "after the size change and undo")
check_edit(tag(6, "#000000", family), "after the size change and undo")

# family: pick another one in the field, then undo
start(plain)
font_combo.setCurrentIndex(font_combo.findText(other_family))
wait_idle()
changed = note.getValue()
check(changed == tag(6, "#000000", font_combo.currentFont().family()) + "font note</font>" and changed != plain,
      "after the family change: %r" % changed)
undo()
check(note.getValue() == plain, "after the family change and undo: the note is %r" % note.getValue())
check_fields(6, family, "after the family change and undo")
check_edit(tag(6, "#000000", family), "after the family change and undo")

# family: type another one in the field's line edit, which changes nothing, then press Return and undo once
start(plain)
line_edit = font_combo.lineEdit()
line_edit.clear()
for character in other_family:
    line_edit.insert(character)
    wait_idle()
    check(note.getValue() == plain, "while typing %r: the note is %r" % (line_edit.text(), note.getValue()))
    check(not undo_button.isEnabled(), "while typing %r: an undo step" % line_edit.text())
for event_type in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
    QtWidgets.QApplication.sendEvent(line_edit, QtGui.QKeyEvent(event_type, QtCore.Qt.Key_Return, QtCore.Qt.NoModifier))
wait_idle()
changed = note.getValue()
check(changed == tag(6, "#000000", other_family) + "font note</font>", "after the typed family and Return: %r" % changed)
undo()
check(note.getValue() == plain, "after the typed family and undo: the note is %r" % note.getValue())
check(not undo_button.isEnabled(), "after the typed family and one undo: more undo steps")
check_fields(6, family, "after the typed family and undo")

# the font list rebuilt (as on a font database change): the same font is selected again, no change, no undo step
start(plain)
font_combo.setWritingSystem(QtGui.QFontDatabase.WritingSystem.Any)
wait_idle()
check(note.getValue() == plain, "after the font list is rebuilt: the note is %r" % note.getValue())
check(not undo_button.isEnabled(), "after the font list is rebuilt: an undo step")
check_fields(6, family, "after the font list is rebuilt")

# colour: pick red in the colour dialog, then undo
def pick_color(name):
    """A dialog answer that picks the colour name in the colour dialog and accepts it."""
    def handler(title, text, class_name):
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(isinstance(dialog, QtWidgets.QColorDialog), "no modal colour dialog (%s)" % class_name)
        dialog.setCurrentColor(QtGui.QColor(name))
        dialog.accept()
        return None
    return handler


def icon_color():
    """The colour of the colour button's icon."""
    return color_button.icon().pixmap(4, 4).toImage().pixelColor(1, 1).name()


start(plain)
NatronGuiTest.setDialogAnswers([pick_color("#ff0000")])
color_button.click()
wait_idle()
check(note.getValue() == tag(6, "#ff0000", family) + "font note</font>", "after the colour change: %r" % note.getValue())
check(icon_color() == "#ff0000", "after the colour change: the colour button shows %s" % icon_color())
undo()
check(note.getValue() == plain, "after the colour change and undo: the note is %r" % note.getValue())
check(icon_color() == "#000000", "after the colour change and undo: the colour button shows %s" % icon_color())
check_edit(tag(6, "#000000", family), "after the colour change and undo")

# setValue() from Python: the size, the family and the colour of the new label
start(tag(20, "#ff0000", other_family) + "python note</font>")
check_fields(20, other_family, "after setValue()")
check(icon_color() == "#ff0000", "after setValue(): the colour button shows %s" % icon_color())
check_edit(tag(20, "#ff0000", other_family), "after setValue()")
start(plain)
check_fields(6, family, "after setValue() back")
check_edit(tag(6, "#000000", family), "after setValue() back")
