# Script Editor (#2316, https://github.com/NatronGitHub/Natron/issues/2316): typing a script and running it with
# Ctrl+Return or the Execute button, its output and its errors in the output area, running only the selected
# text, the history of the scripts (Ctrl+[ and Ctrl+]), clearing the output, and saving, loading and sourcing a
# script file through the file dialog, in UTF-8 whatever the encoding of the locale (#2269: with Qt 5, Latin-1 here,
# as the ANSI code page of Windows), without a leading byte order mark. It also guards a crash at exit once a script had run in the Script Editor
# (its history, deleted with it, called it back).
import os
import shutil
import sys
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def editor_widget(class_name):
    found = find_widgets(lambda w: w.metaObject().className() == "Natron::" + class_name)
    check(len(found) == 1, "%s widgets: %d" % (class_name, len(found)))
    return found[0]


def button(tooltip_part):
    """The button of the Script Editor whose tooltip has tooltip_part."""
    found = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and tooltip_part in w.toolTip()
                         and w.parentWidget() is not None and w.parentWidget().parentWidget() is not None
                         and w.parentWidget().parentWidget().metaObject().className() == "Natron::ScriptEditor")
    check(len(found) == 1, "Script Editor buttons with %r in the tooltip: %d" % (tooltip_part, len(found)))
    return found[0]


inp = editor_widget("InputScriptTextEdit")
out = editor_widget("OutputScriptTextEdit")


def set_script(text):
    inp.selectAll()
    type_text(inp, text)
    check(inp.toPlainText() == text, "typed script: %r" % inp.toPlainText())


class ScriptEditorOutput(object):
    """While the Script Editor runs a script: the Python output goes to the catchers that it reads.

    The test runner sends the output to the terminal (sys.__stdout__), which the Script Editor does not read.
    """

    def __enter__(self):
        import __main__
        self.saved = (sys.stdout, sys.stderr)
        sys.stdout, sys.stderr = __main__.catchOut, __main__.catchErr

    def __exit__(self, *args):
        sys.stdout, sys.stderr = self.saved


def run_with_keys():
    with ScriptEditorOutput():
        press_key(inp, "Return", QtCore.Qt.ControlModifier)  # not handled by the text area: the Script Editor runs it
        wait_idle()


def click(b):
    with ScriptEditorOutput():
        b.click()
        wait_idle()


# Ctrl+Return runs the script: the script and its output are appended to the output area
out.clear()
set_script("print(6 * 7)")
run_with_keys()
check("print(6 * 7)" in out.toPlainText() and "42" in out.toPlainText(),
      "output after Ctrl+Return: %r" % out.toPlainText())
check(inp.toPlainText() == "print(6 * 7)", "the input was changed: %r" % inp.toPlainText())

# the script runs in the application: it can create nodes
count = len(nodes_of(app, DOT))
set_script("app1.createNode('fr.inria.built-in.Dot')")
click(button("Execute the current script"))
check(len(nodes_of(app, DOT)) == count + 1, "the script did not create a Dot")

# an error is shown in the output area, with the exception
out.clear()
set_script("1 / 0")
run_with_keys()
check("ZeroDivisionError" in out.toPlainText(), "the error is not in the output: %r" % out.toPlainText())

# with a selection, only the selected text runs
out.clear()
set_script("print('first')\nprint('second')")
cursor = inp.textCursor()
cursor.movePosition(QtGui.QTextCursor.End)
cursor.movePosition(QtGui.QTextCursor.StartOfLine, QtGui.QTextCursor.KeepAnchor)
inp.setTextCursor(cursor)
run_with_keys()
check("second" in out.toPlainText() and "first" not in out.toPlainText(),
      "running the selection: %r" % out.toPlainText())

# the history: Ctrl+[ shows the scripts that ran, from the last one back, and Ctrl+] goes forward again (it used
# to show the script it had just left, one step behind)
set_script("print('last')")
run_with_keys()
set_script("x = 2")  # being typed
for expected in ("print('last')", "print('second')"):  # the selection that ran; the failed 1 / 0 is not kept
    press_key(inp, "BracketLeft", QtCore.Qt.ControlModifier)
    wait_idle()
    check(inp.toPlainText() == expected, "Ctrl+[ (previous script): %r, expected %r" % (inp.toPlainText(), expected))
press_key(inp, "BracketRight", QtCore.Qt.ControlModifier)
wait_idle()
check(inp.toPlainText() == "print('last')", "Ctrl+] (next script): %r" % inp.toPlainText())

# the Clear Output button
button("Clear the output area").click()
wait_idle()
check(out.toPlainText() == "", "the output was not cleared: %r" % out.toPlainText())


def file_dialog_answer(path):
    """A file dialog answer: type path in its file name field and press Return."""
    def handler(title, text, class_name):
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "no modal file dialog (%s)" % class_name)
        line_edit = dialog.findChild(QtWidgets.QLineEdit, "fileNameLineEdit")
        check(line_edit is not None, "no file name field in the file dialog")
        line_edit.setText(path)
        press_key(line_edit, "Return")  # the field ignores Return: the dialog gets it
        if dialog.isVisible():
            dialog.reject()
        return None
    return handler


root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-script-editor-"))
try:
    # Save: the input area goes to a file
    script = os.path.join(root, "saved.py")
    set_script("print('from the file')")
    NatronGuiTest.setDialogAnswers([file_dialog_answer(script)])
    button("Save the current script").click()
    wait_idle()
    check(os.path.isfile(script), "Save did not write %s: %r" % (script, os.listdir(root)))
    with open(script) as f:
        check(f.read() == "print('from the file')", "the saved script")
    # Open: loads the file in the input area without running it
    set_script("x = 1")
    out.clear()
    NatronGuiTest.setDialogAnswers([file_dialog_answer(script)])
    button("Open a script without executing it").click()
    wait_idle()
    check(inp.toPlainText() == "print('from the file')", "Open: the input is %r" % inp.toPlainText())
    check("from the file" not in out.toPlainText(), "Open ran the script: %r" % out.toPlainText())
    # Source: loads the file and runs it
    set_script("x = 1")
    NatronGuiTest.setDialogAnswers([file_dialog_answer(script)])
    click(button("Open and execute a script"))
    check(out.toPlainText().count("from the file") >= 2, "Source did not run the script: %r" % out.toPlainText())
    # Save and Open in UTF-8, with Qt 5 under a Latin-1 locale too (a QTextStream used the locale's encoding)
    if hasattr(QtCore, "QTextCodec"):  # Qt 5
        QtCore.QTextCodec.setCodecForLocale(QtCore.QTextCodec.codecForName(b"ISO-8859-1"))
    text = "# Vid\u00e9os \u00e0 traiter\nx = 1"
    utf8 = os.path.join(root, "utf8.py")
    inp.setPlainText(text)
    NatronGuiTest.setDialogAnswers([file_dialog_answer(utf8)])
    button("Save the current script").click()
    wait_idle()
    with open(utf8, "rb") as f:
        saved = f.read()
    check(saved.replace(b"\r\n", b"\n") == text.encode("utf-8"), "the script was not saved in UTF-8: %r" % saved)
    inp.setPlainText("x = 1")
    NatronGuiTest.setDialogAnswers([file_dialog_answer(utf8)])
    button("Open a script without executing it").click()
    wait_idle()
    check(inp.toPlainText() == text, "Open of a UTF-8 script: the input is %r" % inp.toPlainText())
    # A UTF-8 byte order mark (Windows Notepad writes one) is not part of the script: Python would refuse it
    bom = os.path.join(root, "bom.py")
    with open(bom, "wb") as f:
        f.write(b"\xef\xbb\xbf" + "print('from the BOM file \u00e9')".encode("utf-8"))
    inp.setPlainText("x = 1")
    NatronGuiTest.setDialogAnswers([file_dialog_answer(bom)])
    button("Open a script without executing it").click()
    wait_idle()
    check(inp.toPlainText() == "print('from the BOM file \u00e9')", "Open of a script with a BOM: %r" % inp.toPlainText())
    out.clear()
    NatronGuiTest.setDialogAnswers([file_dialog_answer(bom)])
    click(button("Open and execute a script"))
    check("from the BOM file \u00e9" in out.toPlainText(), "Source of a script with a BOM: %r" % out.toPlainText())
finally:
    shutil.rmtree(root, ignore_errors=True)
