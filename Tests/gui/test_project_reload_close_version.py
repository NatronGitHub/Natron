# Functional test of the File menu commands that test_project_file.py doesn't cover (#2316,
# https://github.com/NatronGitHub/Natron/issues/2316):
# - New Project Version (Ctrl+Alt+Shift+S, "save and increment version") on a project that was never saved asks for
#   a file, as Save does (a regression test: it saved Untitled_001.ntp in the working directory).
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def project_file(a):
    return os.path.normpath(os.path.join(a.getProjectParam("projectPath").get(), a.getProjectParam("projectName").get()))


def main_windows():
    return [w for w in find_widgets(lambda w: w.metaObject().className() == "Natron::Gui") if w.isVisible()]


def menu_action(window, text):
    """The action of the menu bar of window whose text (without "&") is text."""
    def find(actions):
        for a in actions:
            if a.text().replace("&", "") == text:
                return a
            if a.menu() is not None:
                found = find(a.menu().actions())
                if found is not None:
                    return found
        return None
    action = find(window.menuBar().actions())
    check(action is not None, "no %r in the menus" % text)
    return action


def trigger(window, text, answers=()):
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(list(answers))
    menu_action(window, text).trigger()
    wait_idle()
    return [(d.get("text"), d.get("answer")) for d in NatronGuiTest.getDialogLog()]


check(len(main_windows()) == 1, "main windows: %d" % len(main_windows()))
window = main_windows()[0]
root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-project-reload-"))
try:
    # New Project Version of a project that was never saved: there is no version to increment, it asks for a file
    # as Save does (it saved Untitled_001.ntp in Natron's working directory)
    first = os.path.join(root, "first.ntp")
    cwd = os.getcwd()
    os.chdir(root)
    try:
        log = trigger(window, "New Project Version", [answer_file_dialog(first)])
    finally:
        os.chdir(cwd)
    check([a for _, a in log] == ["handler"], "New Project Version of a new project: dialogs %r" % log)
    check(sorted(f for f in os.listdir(root) if not f.endswith(".lock")) == ["first.ntp"],
          "New Project Version of a new project saved %r" % os.listdir(root))
    check(project_file(app) == first, "after New Project Version of a new project, the project file is %r" % project_file(app))
finally:
    shutil.rmtree(root, ignore_errors=True)
