# Project (#2316, https://github.com/NatronGitHub/Natron/issues/2316): Save (Ctrl+S) of a new project asks for a
# file, then saves to it without asking; Save As (Ctrl+Shift+S) saves to another file, which the project then
# uses; the saved files are in File > Open Recent, which opens them; Open (Ctrl+O) opens a file chosen in the
# dialog, in a new window when the current project is not empty; New (Ctrl+N) opens an empty project in a new
# window.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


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


def project_file(a):
    return os.path.join(a.getProjectParam("projectPath").get(), a.getProjectParam("projectName").get())


def files(directory):
    return sorted(f for f in os.listdir(directory) if not f.endswith(".lock") and "~" not in f)


def recent_menu_actions():
    """The items of File > Open Recent of the main window of app."""
    windows = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui" and w.isVisible())
    for window in windows:
        for top in window.menuBar().actions():
            if top.menu() is None:
                continue
            for a in top.menu().actions():
                if a.menu() is not None and "Recent" in a.text():
                    return [x for x in a.menu().actions() if x.isVisible() and x.text()]
    raise AssertionError("no File > Open Recent menu")


root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-project-file-"))
try:
    marker = app.createNode(DOT)
    marker.setScriptName("Marker")
    wait_idle()

    # Ctrl+S on a new project: the Save As dialog, then the file
    first = os.path.join(root, "first.ntp")
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([file_dialog_answer(first)])
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+S")
    wait_idle()
    check(len(NatronGuiTest.getDialogLog()) == 1, "Ctrl+S on a new project: dialogs %r" % NatronGuiTest.getDialogLog())
    check(os.path.isfile(first), "Ctrl+S did not save %s: %r" % (first, files(root)))
    check(project_file(app) == first, "the project file is %r, not %r" % (project_file(app), first))

    # Ctrl+S again: no dialog, the file is updated
    mtime = os.path.getmtime(first)
    size = os.path.getsize(first)
    for i in range(5):
        app.createNode(DOT)
    wait_idle()
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+S")
    wait_idle()
    check(NatronGuiTest.getDialogLog() == [], "Ctrl+S on a saved project asked: %r" % NatronGuiTest.getDialogLog())
    check(os.path.getsize(first) != size or os.path.getmtime(first) != mtime, "Ctrl+S did not write %s again" % first)

    # Ctrl+Shift+S: Save As another file, which the project now uses
    second = os.path.join(root, "second.ntp")
    NatronGuiTest.setDialogAnswers([file_dialog_answer(second)])
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+Shift+S")
    wait_idle()
    check(os.path.isfile(second), "Ctrl+Shift+S did not save %s: %r" % (second, files(root)))
    check(project_file(app) == second, "after Save As, the project file is %r" % project_file(app))

    # File > Open Recent lists the saved files, the last saved first
    recent = [a.text() for a in recent_menu_actions()]
    check(len(recent) >= 2 and "second.ntp" in recent[0] and "first.ntp" in recent[1],
          "File > Open Recent: %r" % recent)
    # opening a recent file: the current project has nodes, so it opens in a new window
    instances = natron.getNumInstances()
    recent_menu_actions()[1].trigger()
    wait_idle()
    check(natron.getNumInstances() == instances + 1, "Open Recent did not open first.ntp in a new window")
    opened = natron.getInstance(natron.getNumInstances() - 1)
    check(project_file(opened) == first and opened.getNode("Marker") is not None,
          "the opened project: %r" % project_file(opened))

    # Ctrl+O: the open dialog; a project that is already open is not opened again
    instances = natron.getNumInstances()
    NatronGuiTest.setDialogAnswers([file_dialog_answer(second)])
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+O")
    wait_idle()
    check(natron.getNumInstances() == instances, "Ctrl+O opened second.ntp, which is open, again")
    # a copy of the project, under another name, opens in a new window
    third = os.path.join(root, "third.ntp")
    shutil.copy(first, third)
    NatronGuiTest.setDialogAnswers([file_dialog_answer(third)])
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+O")
    wait_idle()
    check(natron.getNumInstances() == instances + 1, "Ctrl+O did not open third.ntp in a new window")
    check(natron.getInstance(natron.getNumInstances() - 1).getNode("Marker") is not None, "third.ntp has no Marker")

    # Ctrl+N: an empty project in a new window
    instances = natron.getNumInstances()
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+N")
    wait_idle()
    check(natron.getNumInstances() == instances + 1, "Ctrl+N did not open a new window")
    new = natron.getInstance(natron.getNumInstances() - 1)
    check([n for n in new.getChildren() if n.getPluginID() != "fr.inria.built-in.Viewer"] == [],
          "the new project is not empty: %r" % [n.getScriptName() for n in new.getChildren()])
finally:
    shutil.rmtree(root, ignore_errors=True)
