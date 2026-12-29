# Saves from a Python thread (as from a render callback): App.saveProjectAs(), App.saveProject() and
# App.saveProjectCopy() ran the GUI's save code on that thread, which only the main thread may run: the kept edits of
# the fields, the wait cursor, the recent files menus (and the save dialog of a project without a file). They save as
# on the main thread, the file name gets the .ntp extension, and the recent files are updated on the main thread;
# a project without a file is not saved without a file name, and a Python project is not saved there at all.
import os
import shutil
import tempfile
import threading

import NatronEngine
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

require_plugin(GENERATOR)

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum

# the settings of the default QSettings constructor, in which the GUI keeps the recent files (Gui::updateRecentFiles()),
# in the INI file of the run (AppManager, test mode): <directory of the run>/<organization>/Natron.ini, where the
# organization is NATRON_ORGANIZATION_NAME, but on macOS NATRON_ORGANIZATION_DOMAIN when it is set (QSettings)
settings = QtCore.QSettings()
check("NatronGuiTest-settings-" in settings.fileName(), "the settings of the run are %s" % settings.fileName())


def first_recent_file():
    settings.sync()
    recent = settings.value("recentFileList") or []
    if not isinstance(recent, list):
        recent = [recent]
    return recent[0] if recent else None


def in_thread(call):
    """call() on a Python thread; its result."""
    results = []
    thread = threading.Thread(target=lambda: results.append(call()))
    thread.start()
    thread.join(60)
    check(not thread.is_alive(), "the save didn't return within 60 s")
    check(len(results) == 1, "the save raised")
    return results[0]


root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-save-off-main-thread-"))
try:
    app.createNode(GENERATOR)
    # a project without a file: no dialog outside the main thread, nothing saved
    check(not in_thread(lambda: app.saveProject("")), "App.saveProject(\"\") of a project without a file returned True")
    check(os.listdir(root) == [], "files saved: %r" % os.listdir(root))

    comp = os.path.join(root, "comp")
    check(in_thread(lambda: app.saveProjectAs(comp, FORMATS.eProjectFileFormatText)), "App.saveProjectAs() failed")
    check(os.path.isfile(comp + ".ntp"), "comp.ntp was not saved: %r" % sorted(os.listdir(root)))
    check(app.getProjectFormat() == FORMATS.eProjectFileFormatText, "the format of the project is %r"
          % app.getProjectFormat())
    wait_idle()  # the recent files, on the main thread
    check(first_recent_file() == comp + ".ntp", "the first recent file is %r" % first_recent_file())

    app.createNode(GENERATOR)
    with open(comp + ".ntp", "rb") as f:
        saved = f.read()
    check(in_thread(lambda: app.saveProject("")), "App.saveProject(\"\") failed")
    with open(comp + ".ntp", "rb") as f:
        check(f.read() != saved, "comp.ntp was not saved again (with the second node)")

    copy = os.path.join(root, "copy.ntp")
    check(in_thread(lambda: app.saveProjectCopy(copy, FORMATS.eProjectFileFormatBinary)), "App.saveProjectCopy() failed")
    check(os.path.isfile(copy), "copy.ntp was not saved")
    # a Python project only from the main thread
    script = os.path.join(root, "copy.py")
    check(not in_thread(lambda: app.saveProjectAsPython(script)), "App.saveProjectAsPython() returned True")
    check(not os.path.exists(script), "copy.py was saved")
    wait_idle()
finally:
    shutil.rmtree(root, ignore_errors=True)
