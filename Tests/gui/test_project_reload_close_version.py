# Functional test of the File menu commands that test_project_file.py doesn't cover (#2316,
# https://github.com/NatronGitHub/Natron/issues/2316):
# - Reload Project (Ctrl+Shift+R) asks whether to save the changes, and with Discard opens the saved file again in
#   the same window, without the unsaved changes; on a project that was never saved it only says so;
# - Close Project (Ctrl+W) with unsaved changes: Cancel keeps the project and its window, Discard closes the window
#   without saving (here a second window, so that Natron doesn't quit);
# - New Project Version (Ctrl+Alt+Shift+S, "save and increment version") saves comp.ntp as comp_001.ntp, then
#   comp_002.ntp, which the project then uses, and lists each one once in File > Open Recent, also a file that the
#   settings list twice, with two spellings of its path; on a project that was
#   never saved it asks for a file, as Save does (a regression test: it saved Untitled_001.ntp in the working directory);
#   from comp_001.ntp again, with comp_002.ntp and comp_0004.ntp, it saves the version after the newest, comp_005.ntp,
#   and leaves the others as they were (a regression test: it overwrote comp_002.ntp), and from shot_0009.ntp it
#   saves shot_0010.ntp, with as many digits; from shot[A]_001.ntp, with shot[A]_002.ntp, it saves shot[A]_003.ntp
#   (it overwrote shot[A]_002.ntp: the brackets were wildcards);
# - Open (Ctrl+O) in a window whose project is empty opens the file in that window;
# - Open Recent of a file deleted since the menu was made says that there is no such file and opens nothing.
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


def recent_files():
    """The files of File > Open Recent (the data of its items)."""
    menus = find_widgets(lambda w: isinstance(w, QtWidgets.QMenu) and w.title().replace("&", "") == "Open Recent")
    recent = [m for m in menus if alive(m) and _in_window(m)]
    check(len(recent) == 1, "File > Open Recent menus of the first window: %r" % recent)
    return [a for a in recent[0].actions() if a.isVisible() and a.text()]


def _in_window(w):
    while w is not None:
        if w is window:
            return True
        w = w.parentWidget()
    return False


def names(a):
    return sorted(n.getScriptName() for n in a.getChildren() if n.getPluginID() != "fr.inria.built-in.Viewer")


check(len(main_windows()) == 1, "main windows: %d" % len(main_windows()))
window = main_windows()[0]
root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-project-reload-"))
try:
    # Reload Project of a project that was never saved: an error, nothing else
    app.createNode(DOT).setScriptName("Marker")
    log = trigger(window, "Reload Project", ["ok"])
    check(len(log) == 1 and "not been saved" in log[0][0], "Reload Project of a new project: dialogs %r" % log)
    check(names(app) == ["Marker"], "Reload Project of a new project changed it: %r" % names(app))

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

    comp = os.path.join(root, "comp.ntp")
    check(app.saveProjectAs(comp), "saveProjectAs(%s) failed" % comp)
    wait_idle()

    # Reload Project with an unsaved change: Discard, then the saved file again, in this window
    app.createNode(DOT).setScriptName("Unsaved")
    wait_idle()
    instances = natron.getNumInstances()
    log = trigger(window, "Reload Project", ["discard"])
    check([a for _, a in log] == ["discard"], "Reload Project: dialogs %r" % log)
    check(natron.getNumInstances() == instances, "Reload Project opened another window")
    check(names(app) == ["Marker"], "after Reload Project, the nodes are %r" % names(app))
    check(project_file(app) == comp, "after Reload Project, the project file is %r" % project_file(app))

    # Close Project with an unsaved change: Cancel keeps it
    app.createNode(DOT).setScriptName("Unsaved")
    wait_idle()
    log = trigger(window, "Close Project", ["cancel"])
    check([a for _, a in log] == ["cancel"], "Close Project: dialogs %r" % log)
    check(window.isVisible() and natron.getNumInstances() == instances, "Close Project, Cancel: the window closed")
    check(names(app) == ["Marker", "Unsaved"], "Close Project, Cancel: the nodes are %r" % names(app))

    # New Project Version: comp_001.ntp, then comp_002.ntp
    with open(comp, "rb") as f:
        saved = f.read()
    for version in (1, 2):
        log = trigger(window, "New Project Version")
        check(log == [], "New Project Version asked: %r" % log)
        expected = os.path.join(root, "comp_%03d.ntp" % version)
        check(os.path.isfile(expected), "New Project Version did not save %s: %r" % (expected, os.listdir(root)))
        check(project_file(app) == expected, "after New Project Version, the project file is %r" % project_file(app))
    with open(comp, "rb") as f:
        check(f.read() == saved, "New Project Version changed comp.ntp")
    # a save of the incremented file doesn't add it to the recent files a second time
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+S")
    wait_idle()
    recent = [os.path.normpath(a.data()) for a in recent_files()]
    check(recent[:3] == [os.path.join(root, f) for f in ("comp_002.ntp", "comp_001.ntp", "comp.ntp")],
          "File > Open Recent: %r" % recent)
    check(len(set(a.text() for a in recent_files())) == len(recent_files()),
          "File > Open Recent lists a file twice: %r" % [a.text() for a in recent_files()])
    # an entry of comp.ntp spelled "dir//comp.ntp", which an earlier version saved next to "dir/comp.ntp": listed once
    settings = QtCore.QSettings()
    entries = settings.value("recentFileList")
    settings.setValue("recentFileList", [entries[0], root + "//comp.ntp"] + list(entries[1:]))
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+S")  # updates the menus
    wait_idle()
    listed = [os.path.normpath(a.data()) for a in recent_files()]
    check(listed.count(comp) == 1, "File > Open Recent lists comp.ntp %d times: %r" % (listed.count(comp), listed))

    # New Project Version from comp_001.ntp again, with comp_002.ntp and comp_0004.ntp: the version after the newest,
    # comp_005.ntp (it overwrote comp_002.ntp), and the other versions as they were
    v1, v2, v5 = (os.path.join(root, "comp_%03d.ntp" % v) for v in (1, 2, 5))
    v4 = os.path.join(root, "comp_0004.ntp")
    shutil.copyfile(v2, v4)
    with open(v2, "rb") as f:
        saved_v2 = f.read()
    app.createNode(DOT).setScriptName("Version1")
    check(app.saveProjectAs(v1), "saveProjectAs(%s) failed" % v1)
    wait_idle()
    log = trigger(window, "New Project Version")
    check(log == [], "New Project Version asked: %r" % log)
    for version in (v2, v4):
        with open(version, "rb") as f:
            check(f.read() == saved_v2, "New Project Version from comp_001.ntp overwrote %s" % version)
    check(os.path.isfile(v5) and project_file(app) == v5,
          "New Project Version from comp_001.ntp: the project file is %r, files %r" % (project_file(app), sorted(os.listdir(root))))
    os.remove(v4)
    os.remove(v5)
    # a version of four digits keeps them: shot_0009.ntp, then shot_0010.ntp
    v9 = os.path.join(root, "shot_0009.ntp")
    check(app.saveProjectAs(v9), "saveProjectAs(%s) failed" % v9)
    wait_idle()
    log = trigger(window, "New Project Version")
    check(log == [], "New Project Version asked: %r" % log)
    check(project_file(app) == os.path.join(root, "shot_0010.ntp"),
          "New Project Version from shot_0009.ntp: the project file is %r" % project_file(app))
    # a name with brackets (wildcards in a file name filter): from shot[A]_001.ntp, with shot[A]_002.ntp, it saves
    # shot[A]_003.ntp (it overwrote shot[A]_002.ntp)
    b1, b2, b3 = (os.path.join(root, "shot[A]_%03d.ntp" % v) for v in (1, 2, 3))
    shutil.copyfile(v2, b2)
    check(app.saveProjectAs(b1), "saveProjectAs(%s) failed" % b1)
    wait_idle()
    log = trigger(window, "New Project Version")
    check(log == [], "New Project Version asked: %r" % log)
    with open(b2, "rb") as f:
        check(f.read() == saved_v2, "New Project Version from shot[A]_001.ntp overwrote shot[A]_002.ntp")
    check(project_file(app) == b3, "New Project Version from shot[A]_001.ntp: the project file is %r, files %r"
          % (project_file(app), sorted(os.listdir(root))))
    # back to comp_002.ntp, without Version1, for the steps below
    app.getNode("Version1").destroy()
    check(app.saveProjectAs(v2), "saveProjectAs(%s) failed" % v2)
    wait_idle()

    # Ctrl+N, then Ctrl+O in the new window, whose project is empty: comp.ntp opens in that window
    before = main_windows()
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+N")
    wait_idle()
    new_windows = [w for w in main_windows() if w not in before]
    check(len(new_windows) == 1, "Ctrl+N: new windows %r" % new_windows)
    second = new_windows[0]
    instances = natron.getNumInstances()
    second_app = natron.getInstance(instances - 1)
    check(names(second_app) == [], "the new project has nodes: %r" % names(second_app))
    NatronGuiTest.setDialogAnswers([answer_file_dialog(comp)])
    menu_action(second, "Open Project...").trigger()
    wait_idle()
    check(natron.getNumInstances() == instances, "Open in an empty project opened another window")
    check(names(second_app) == ["Marker"] and project_file(second_app) == comp,
          "Open in the empty project: the project is %r with %r" % (project_file(second_app), names(second_app)))

    # Close Project with an unsaved change in the second window: Discard closes it without saving (the window
    # closes once this script returns, see test_exit_close_project_wait.py)
    with open(comp, "rb") as f:
        saved = f.read()
    second_app.createNode(DOT)
    wait_idle()
    log = trigger(second, "Close Project", ["discard"])
    check([a for _, a in log] == ["discard"], "Close Project of the second window: dialogs %r" % log)
    with open(comp, "rb") as f:
        check(f.read() == saved, "Close Project, Discard saved %s" % comp)
    check(window.isVisible(), "Close Project of the second window closed the first one")

    # Open Recent of a file deleted since the menu was made: an error, nothing opened
    items = recent_files()
    gone = [a for a in items if os.path.normpath(a.data()) == os.path.join(root, "comp_001.ntp")]
    check(len(gone) == 1, "comp_001.ntp is not in File > Open Recent: %r" % [a.data() for a in items])
    os.remove(os.path.join(root, "comp_001.ntp"))
    instances = natron.getNumInstances()
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["ok"])
    gone[0].trigger()
    wait_idle()
    log = [(d.get("text"), d.get("answer")) for d in NatronGuiTest.getDialogLog()]
    check(len(log) == 1 and "no such file" in log[0][0], "Open Recent of a deleted file: dialogs %r" % log)
    check(natron.getNumInstances() == instances and project_file(app) == os.path.join(root, "comp_002.ntp"),
          "Open Recent of a deleted file opened something")
finally:
    shutil.rmtree(root, ignore_errors=True)
