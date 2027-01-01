# A saved project stays saved, run inside Natron by run_saved_project_test.py:
#   Natron --no-dialogs --setting autoSaveDelay=1 saved_project_script.py
# The folder of the projects is NATRON_TEST_OUTDIR. The script ends with natron.quit(status): 0 on success, 1 on failure.

import importlib
import os
import sys
import threading
import time
import traceback

from NatronGui import natron

# the PySide that NatronGui loaded (the one of Natron's Qt), as natrontest.qt_modules() does
_PYSIDE = "PySide6" if "PySide6.QtCore" in sys.modules else "PySide2"
QtCore, QtWidgets = (importlib.import_module(_PYSIDE + "." + m) for m in ("QtCore", "QtWidgets"))

OUT = os.environ["NATRON_TEST_OUTDIR"]
SETTLE = 3.  # seconds: the auto-save delay of this run is 1 s
# In the GUI, sys.stdout and sys.stderr go to the Script Editor: log to the real stderr
STDERR = sys.__stderr__ or sys.stderr
failures = []


def check(cond, msg):
    STDERR.write("[saved-project] %s: %s\n" % ("ok" if cond else "FAILED", msg))
    STDERR.flush()
    if not cond:
        failures.append(msg)


def wait(seconds, until=lambda: False):
    """Runs the event loop for seconds, or until until() is true."""
    end = time.monotonic() + seconds
    while time.monotonic() < end and not until():
        loop = QtCore.QEventLoop()
        QtCore.QTimer.singleShot(50, loop.quit)
        getattr(loop, "exec_" if hasattr(loop, "exec_") else "exec")()


def auto_saves():
    return sorted(f for _, _, files in os.walk(OUT) for f in files if f.endswith(".binautosave"))


def project(folder, name="comp.ntp"):
    path = os.path.join(OUT, folder)
    os.makedirs(path, exist_ok=True)
    return os.path.join(path, name)


def main():
    app = natron.getGuiInstance(0)
    window = [w for w in QtWidgets.QApplication.topLevelWidgets() if w.metaObject().className() == "Natron::Gui"][0]
    dot = app.createNode("fr.inria.built-in.Dot")
    value = dot.createDoubleParam("value", "Value")
    image = dot.createFileParam("image", "Image")
    # reads the folder of the project (on another node: a change of the image must not refresh it)
    folder = app.createNode("fr.inria.built-in.Dot").createStringParam("folder", "Folder")
    check(folder.setExpression("app.getProjectParam('projectPaths').get()", False), "the expression is set")

    def stays_saved(what, saved, name=None):
        check(saved, "%s: saved" % what)
        if name:
            check(os.path.join(OUT, name) in folder.get(), "%s: the expression reads the new folder: %s" % (what, folder.get()))
        wait(SETTLE, window.isWindowModified)
        check(not window.isWindowModified(), "%s: the project is not modified" % what)
        check(auto_saves() == [], "%s: no auto-save: %s" % (what, auto_saves()))

    def is_auto_saved(what):
        check(window.isWindowModified(), "%s: the project is modified" % what)
        wait(20., auto_saves)
        check(auto_saves() == ["comp.ntp.binautosave"], "%s: auto-saved: %s" % (what, auto_saves()))

    # the first save, and a Save As in another folder, change [Project]
    stays_saved("first save", app.saveProjectAs(project("first")), "first")
    image.set("[Project]/image.png")  # a Save As in another folder rewrites it
    stays_saved("save", app.saveProject(""), "first")
    stays_saved("Save As in another folder", app.saveProjectAs(project("second")), "second")
    check(image.get() == "[Project]/../first/image.png", "the file is the same: %s" % image.get())

    # a change is still auto-saved, and the next save removes the auto-save
    value.set(1.)
    is_auto_saved("a change")
    stays_saved("save after an auto-save", app.saveProject(""))

    # a failed save (to a folder) changes nothing, and keeps the auto-save of an earlier change scheduled
    os.makedirs(project("second", "folder.ntp"))
    os.makedirs(project("third", "folder.ntp"))
    image.set("[Project]/image.png")  # not the path through first/, which is the same from third/
    stays_saved("save", app.saveProject(""), "second")
    check(not app.saveProjectAs(project("third", "folder.ntp")), "a save to a folder fails")
    check(not window.isWindowModified(), "a failed Save As: the project is not modified")
    check(image.get() == "[Project]/image.png", "a failed Save As: the file is the same: %s" % image.get())
    value.set(2.)
    check(not app.saveProjectAs(project("second", "folder.ntp")), "a save to a folder fails")
    is_auto_saved("a change, then a failed save")

    # also if its delay ends during that save, which the auto-save doesn't wait for
    def slow_before_save(filename, app, autoSave):
        if not autoSave:
            wait(SETTLE)
        return filename
    sys.modules["__main__"].savedProjectSlowBeforeSave = slow_before_save
    app.getProjectParam("beforeProjectSave").set("savedProjectSlowBeforeSave")
    stays_saved("save", app.saveProject(""))
    value.set(2.5)
    check(not app.saveProjectAs(project("second", "folder.ntp")), "a save to a folder fails")
    check(auto_saves() == [], "no auto-save during the failed save: %s" % auto_saves())
    is_auto_saved("a change, then a slow failed save")
    app.getProjectParam("beforeProjectSave").set("")

    # a copy keeps it scheduled too
    stays_saved("save", app.saveProject(""))
    value.set(3.)
    check(app.saveProjectCopy(project("copy")), "a copy: saved")
    is_auto_saved("a change, then a copy")

    # from another thread, with the auto-save of a change scheduled
    stays_saved("save", app.saveProject(""))
    value.set(4.)
    saved = []
    thread = threading.Thread(target=lambda: saved.append(app.saveProjectAs(project("thread"))))
    thread.start()
    # the main thread updates the window after the save
    wait(60., lambda: not thread.is_alive() and not window.isWindowModified())
    stays_saved("Save As from another thread", saved == [True], "thread")
    check(image.get() == "[Project]/../second/image.png", "the file is the same: %s" % image.get())

    # a change that the beforeProjectSave callback makes is saved with the project
    def before_save(filename, app, autoSave):
        value.set(5.)
        return filename
    sys.modules["__main__"].savedProjectBeforeSave = before_save
    app.getProjectParam("beforeProjectSave").set("savedProjectBeforeSave")
    stays_saved("Save As with a callback that changes the project", app.saveProjectAs(project("callback")))
    check(value.get() == 5., "the callback ran")


def run():
    try:
        main()
    except Exception:
        failures.append(traceback.format_exc())
        STDERR.write(failures[-1])
    natron.quit(1 if failures else 0)


QtCore.QTimer.singleShot(200, run)
