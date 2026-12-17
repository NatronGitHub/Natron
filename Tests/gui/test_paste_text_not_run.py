"""Ctrl+V of text or of a Python script outside the Script Editor runs only once confirmed (#2784).

Regression test for https://github.com/NatronGitHub/Natron/issues/2784: Ctrl+V in a pane that doesn't paste text (the
Viewer, or the Node Graph when the clipboard holds no nodes) reaches Gui::keyPressEvent, which ran the clipboard text
as Python when it was not the name of an existing file. Text copied from anywhere could then run code without a
warning. It now runs as in Natron 2.5 only once the user has seen it in a dialog and pressed OK (or Return): Cancel
runs nothing. A copy of nodes is not Python: Ctrl+V of one in the Viewer shows no dialog.
The name of a .py script, or the script copied in a file manager (URLs), ran it in Natron 2.5, also a project saved as
a Python script in a .py: it runs the same way, once confirmed in the same dialog, which shows the script's path and
text (read once, as UTF-8 without a BOM: the text shown is the text that runs, also when the file changes while the
dialog is open). A Python project in a .ntp file (which opening runs as Python, and Natron 2.5 did not) only goes into
the Script Editor's input, after the text that the input has, for the user to run.
"""
import __main__
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

MARKER = "natronTest2784Pasted"


def script_input():
    found = find_widgets(lambda w: w.metaObject().className() == "Natron::InputScriptTextEdit")
    check(len(found) == 1, "Script Editor input widgets: %d" % len(found))
    return found[0]


def paste(target, set_clipboard, what, answers=(), ran=None):
    """Ctrl+V in target, with the dialog answers: what the paste set MARKER to (ran), the graph unchanged."""
    __main__.__dict__.pop(MARKER, None)
    known = sorted(n.getScriptName() for n in app.getChildren())
    set_clipboard()
    wait_idle()
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(list(answers))
    NatronGuiTest.sendKey(target, "Ctrl+V")
    wait_idle()
    log = NatronGuiTest.getDialogLog()
    check(len(log) == len(answers), "Ctrl+V of %s in %s: the dialogs are %r" % (what, target, log))
    check(__main__.__dict__.get(MARKER) == ran,
          "Ctrl+V of %s in %s: %s is %r, not %r" % (what, target, MARKER, __main__.__dict__.get(MARKER), ran))
    now = sorted(n.getScriptName() for n in app.getChildren())
    check(now == known, "Ctrl+V of %s in %s changed the graph: %r -> %r" % (what, target, known, now))


def confirmation(shown, button, path=None, rewrite=None):
    """A dialog answer: checks that the dialog shows the text shown, read-only and in a monospace font, and the path of
    the script if given, then (with rewrite) writes rewrite into that script, then presses button: "ok", "cancel", or
    "return" (the key, which presses the default button)."""
    def answer(title, dialog_text, class_name):
        del title, dialog_text, class_name  # unused
        dialog = QtWidgets.QApplication.activeModalWidget()
        if path is not None:
            labels = [w.text() for w in dialog.findChildren(QtWidgets.QLabel)]
            check(any(path in t for t in labels), "the dialog does not show the path %r: %r" % (path, labels))
        views = dialog.findChildren(QtWidgets.QPlainTextEdit)
        check(len(views) == 1 and views[0].toPlainText() == shown and views[0].isReadOnly(),
              "the dialog does not show the pasted text read-only: %r" % [v.toPlainText() for v in views])
        check(QtGui.QFontInfo(views[0].font()).fixedPitch(), "the pasted text is not in a monospace font")
        if rewrite is not None:
            with open(path, "w") as f:
                f.write(rewrite)
        if button != "return":
            return button
        target = dialog.focusWidget() or dialog
        for kind in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
            QtWidgets.QApplication.sendEvent(target, QtGui.QKeyEvent(kind, QtCore.Qt.Key_Return, QtCore.Qt.NoModifier))
        check(not dialog.isVisible(), "Return did not close the dialog")
        return None
    return answer


clipboard = QtWidgets.QApplication.clipboard()
for target in ("Viewer1", "NodeGraph"):
    # a script with a side effect, that is not a file name: it runs only once confirmed
    code = "%s = %r" % (MARKER, target)
    paste(target, lambda: clipboard.setText(code), "text, cancelled", [confirmation(code, "cancel")])
    paste(target, lambda: clipboard.setText(code), "text, confirmed", [confirmation(code, "ok")], ran=target)
    paste(target, lambda: clipboard.setText(code), "text, confirmed with Return", [confirmation(code, "return")],
          ran=target)

# a copy of nodes, pasted in the Viewer: no dialog, nothing runs
dot = app.createNode("fr.inria.built-in.Dot")
app.selectNode(dot, True)
app.copySelectedNodes()
dot.destroy()
wait_idle()
paste("Viewer1", lambda: None, "a copy of nodes")

tmp = tempfile.mkdtemp(prefix="natron-test-2784-")
try:
    script_path = os.path.join(tmp, "natron_test_2784.py")
    script = "%s = 'from the file'\n" % MARKER
    with open(script_path, "w") as f:
        f.write(script)
    # with a UTF-8 BOM, which the dialog does not show and which does not run (it is the text shown that runs)
    bom_path = os.path.join(tmp, "natron_test_2784_bom.py")
    bom_script = "%s = 'from the file with a BOM'\n" % MARKER
    with open(bom_path, "w", encoding="utf-8-sig") as f:
        f.write(bom_script)
    project_path = os.path.join(tmp, "natron_test_2784_project.py")
    project = "# -*- coding: utf-8 -*-\n# Natron Project\n%s = 'from the project'\n" % MARKER
    with open(project_path, "w") as f:
        f.write(project)
    ntp_path = os.path.join(tmp, "natron_test_2784_project.ntp")
    with open(ntp_path, "w") as f:
        f.write(project)

    def set_urls(path):
        data = QtCore.QMimeData()
        data.setUrls([QtCore.QUrl.fromLocalFile(path)])
        clipboard.setMimeData(data)

    # a .py, by its name or URL, a Python project in a .py included: it runs, as in Natron 2.5, only once confirmed
    for set_clipboard, what, path, content, ran in (
            (lambda: clipboard.setText(script_path), "the name of a script", script_path, script, "from the file"),
            (lambda: set_urls(script_path), "a script file", script_path, script, "from the file"),
            (lambda: clipboard.setText(bom_path), "the name of a script with a BOM", bom_path, bom_script,
             "from the file with a BOM"),
            (lambda: clipboard.setText(project_path), "the name of a Python project", project_path, project,
             "from the project"),
            (lambda: set_urls(project_path), "a Python project file", project_path, project, "from the project")):
        script_input().clear()
        paste("Viewer1", set_clipboard, what + ", cancelled", [confirmation(content, "cancel", path)])
        text = script_input().toPlainText()
        check(text == "", "Ctrl+V of %s, cancelled: the Script Editor's input is %r" % (what, text))
        paste("Viewer1", set_clipboard, what + ", confirmed", [confirmation(content, "ok", path)], ran=ran)
        paste("Viewer1", set_clipboard, what + ", confirmed with Return", [confirmation(content, "return", path)],
              ran=ran)
    # the file changes while the dialog is open: OK runs the text shown, not the file read again
    changed = "%s = 'changed while the dialog was open'\n" % MARKER
    paste("Viewer1", lambda: clipboard.setText(script_path), "the name of a script that changes",
          [confirmation(script, "ok", script_path, rewrite=changed)], ran="from the file")
    with open(script_path, "w") as f:
        f.write(script)
    # a Python project in a .ntp: only into the Script Editor's input, without a dialog
    for set_clipboard, what in ((lambda: clipboard.setText(ntp_path), "the name of a .ntp Python project"),
                                (lambda: set_urls(ntp_path), "a .ntp Python project file")):
        script_input().clear()
        paste("Viewer1", set_clipboard, what)
        text = script_input().toPlainText()
        check(text == project, "Ctrl+V of %s: the Script Editor's input is %r, not the project" % (what, text))
    # the text that the input had stays, before the pasted project
    script_input().setPlainText("typed = 1")
    paste("Viewer1", lambda: clipboard.setText(ntp_path), "a .ntp project name after typed text")
    text = script_input().toPlainText()
    check(text == "typed = 1\n" + project, "Ctrl+V after typed text: the Script Editor's input is %r" % text)
    script_input().clear()
finally:
    shutil.rmtree(tmp, ignore_errors=True)

clipboard.clear()
