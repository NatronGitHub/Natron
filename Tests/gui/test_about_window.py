# The About window (Help > About): "Copy version info" puts a Markdown list of the versions in the clipboard (Natron,
# the OS, Qt, Python, PySide, OpenGL, the OCIO configuration), without the user's home folder or name.
import getpass
import os
import traceback

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def main_window():
    windows = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui")
    check(len(windows) == 1, "main windows: %r" % windows)
    return windows[0]


def with_about_window(action):
    """Opens the About window (Gui::showAbout(), modal), runs action(window) in it, then closes it."""
    failures = []

    def handler(title, text, className):
        window = QtWidgets.QApplication.activeModalWidget()
        if window is None or window.metaObject().className() != "Natron::AboutWindow":
            failures.append("the modal window is %r, not the About window" % window)
            return "reject"

        def run():
            try:
                action(window)
            except Exception:
                failures.append(traceback.format_exc())
            finally:
                window.accept()

        QtCore.QTimer.singleShot(0, run)
        return None

    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([handler])
    check(QtCore.QMetaObject.invokeMethod(main_window(), "showAbout"), "showAbout() failed")
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    check(not failures, "\n".join(failures))
    log = list(NatronGuiTest.getDialogLog())
    check([entry["answer"] for entry in log] == ["handler"], "dialog log: %r" % log)


def button(window, text):
    buttons = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and w.text() == text
                           and window.isAncestorOf(w))
    check(len(buttons) == 1, "%d buttons %r in the About window" % (len(buttons), text))
    return buttons[0]


copied = []


def copy_version_info(window):
    clipboard = QtWidgets.QApplication.clipboard()
    clipboard.setText("not the version info")
    button(window, "Copy version info").click()
    copied.append(clipboard.text())


with_about_window(copy_version_info)
text = copied[0]
print(text)
lines = text.splitlines()
check(all(line.startswith("- ") for line in lines), "not a Markdown list: %r" % text)
check(lines[0].startswith("- Natron: %s " % natron.getNatronVersionString()), "the Natron line: %r" % lines[0])
check(lines[1].startswith("- OS: "), "the OS line: %r" % lines[1])
for label in ("Qt (compiled / runtime)", "Python", "PySide", "Boost", "OpenGL", "Plug-ins", "OCIO configuration"):
    check(any(line.startswith("- " + label) for line in lines), "no %r line in %r" % (label, text))
# an OpenGL line names a renderer, or says why none is usable (e.g. only software renderers, under Xvfb)
for line in lines:
    if line.startswith("- OpenGL: "):
        check(" from " in line or "usable" in line.lower(), "the OpenGL line: %r" % line)
# privacy: no path of the user's home folder (e.g. the OCIO configuration's), no user name
home = os.path.expanduser("~")
check(len(home) < 2 or home not in text, "the home folder %r is in the version info" % home)
user = getpass.getuser()
check(len(user) < 4 or user not in text, "the user name %r is in the version info" % user)
