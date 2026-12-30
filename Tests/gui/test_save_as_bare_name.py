# Save As to a bare file name from a script (App.saveProjectAs("comp.ntp"), as typed in the Script Editor; #3097): the
# project is saved in the working directory, and the GUI uses that directory, by its absolute path, for the last
# directory of the project save dialogs (the Script Editor's Save opens there) and the recent files. It used the empty
# directory of the bare name: save dialogs that opened in the home directory, and a relative "comp.ntp" in the recent
# files, which opened wherever the working directory was then. The lock file is checked too, but it is the Engine's
# (the project writes it through its own path, absolute since #3097): this check can't tell the GUI's old code from
# the new one, whose lock check read the same file through the empty directory.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum

# the settings of the default QSettings constructor, in which the GUI keeps the recent files (Gui::updateRecentFiles()),
# in the INI file of the run (AppManager, test mode): <directory of the run>/<organization>/Natron.ini, where the
# organization is NATRON_ORGANIZATION_NAME, but on macOS NATRON_ORGANIZATION_DOMAIN when it is set (QSettings)
settings = QtCore.QSettings()
check("NatronGuiTest-settings-" in settings.fileName(), "the settings of the run are %s" % settings.fileName())


def script_editor_save_button():
    """The Save button of the Script Editor."""
    found = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and "Save" in w.toolTip()
                         and w.parentWidget() is not None and w.parentWidget().parentWidget() is not None
                         and w.parentWidget().parentWidget().metaObject().className() == "Natron::ScriptEditor")
    check(len(found) == 1, "Script Editor Save buttons: %d" % len(found))
    return found[0]


def dialog_directory():
    """The directory that the Script Editor's Save dialog opens in, as its file name field shows it (the dialog is
    cancelled)."""
    shown = []

    def handler(title, text, class_name):
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "no modal Save dialog (%s)" % class_name)
        line_edit = dialog.findChild(QtWidgets.QLineEdit, "fileNameLineEdit")
        check(line_edit is not None, "no file name field in the Save dialog")
        shown.append(line_edit.text())
        dialog.reject()
        return None
    NatronGuiTest.setDialogAnswers([handler])
    script_editor_save_button().click()
    wait_idle()
    check(shown, "the Script Editor's Save opened no dialog")
    return shown[0]


root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-save-as-bare-"))
cwd = os.getcwd()
try:
    os.chdir(root)
    check(app.saveProjectAs("comp.ntp", FORMATS.eProjectFileFormatText), "Save As comp.ntp failed")
    wait_idle()
    check(os.path.isfile(os.path.join(root, "comp.ntp")), "comp.ntp is not in the working directory")
    # the lock of the open project, next to it (written by the Engine: the same without the GUI's fix)
    check(os.path.isfile(os.path.join(root, "comp.ntp.lock")), "no comp.ntp.lock in the working directory: %r"
          % sorted(os.listdir(root)))
    # first, the last directory of the project save dialogs, from another working directory
    os.chdir(cwd)
    shown = dialog_directory()
    check(shown.rstrip("/") == root, "the Script Editor's Save dialog opens in %r, not %r" % (shown, root))
    settings.sync()
    recent = settings.value("recentFileList") or []
    if not isinstance(recent, list):
        recent = [recent]
    check(recent and recent[0] == os.path.join(root, "comp.ntp"), "the first recent file is %r, not %r"
          % (recent[0] if recent else None, os.path.join(root, "comp.ntp")))
finally:
    os.chdir(cwd)
    shutil.rmtree(root, ignore_errors=True)
