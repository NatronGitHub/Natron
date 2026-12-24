# File dialog (#3123, https://github.com/NatronGitHub/Natron/issues/3123): a project path defined through another one,
# such as [Shots] = [Project]/shots, is expanded. "Relative to [Shots]" on a file of the shots folder gives
# [Shots]/<file> (it gave a path relative to Natron's working directory, through [Shots]/../..), and the shots folder
# is a bookmark (it never was). In an unsaved project, "Relative to" doesn't offer [Project] or [Shots], which have no
# value until the project is saved, and a path defined through [Project] is not a bookmark (a path [Project]<folder>,
# which is <folder> until then, was).
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def relative_choice(dialog):
    """The "Relative to" menu of the file dialog."""
    combos = [w for w in dialog.findChildren(QtWidgets.QWidget)
              if w.metaObject().className() == "Natron::ComboBox" and "project paths" in w.toolTip()]
    check(len(combos) == 1, "%d \"Relative to\" menus" % len(combos))
    return combos[0]


def read_menu(items):
    """A menu answer that records the texts of the menu's items in items, and closes it."""
    def handler(title, text, class_name):
        menu = QtWidgets.QApplication.activePopupWidget()
        check(menu is not None, "no menu (%s)" % class_name)
        items.extend(a.text().replace("&", "") for a in menu.actions() if not a.isSeparator())
        menu.close()
        return None
    return handler


def in_dialog(choices=None, bookmarks=None, name=None):
    """A file dialog answer: records the "Relative to" items in choices and the bookmarks shown in bookmarks, then
    types name in the file name field and presses Return, or cancels."""
    def handler(title, text, class_name):
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "no modal file dialog (%s)" % class_name)
        if choices is not None:
            mouse_click(relative_choice(dialog))  # its menu, answered by read_menu()
        if bookmarks is not None:
            views = [w for w in dialog.findChildren(QtWidgets.QListView)
                     if w.metaObject().className() == "Natron::FavoriteView"]
            check(len(views) == 1, "%d bookmark lists" % len(views))
            model = views[0].model()
            bookmarks.extend(model.index(r, 0).data() for r in range(model.rowCount()))
        if name is not None:
            line_edit = dialog.findChild(QtWidgets.QLineEdit, "fileNameLineEdit")
            check(line_edit is not None, "no file name field in the %s" % class_name)
            line_edit.setText(name)
            for event_type in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
                QtWidgets.QApplication.sendEvent(line_edit, QtGui.QKeyEvent(event_type, QtCore.Qt.Key_Return,
                                                                           QtCore.Qt.NoModifier))
        if dialog.isVisible():
            dialog.reject()
        return None
    return handler


folder = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-nested-project-path-"))
try:
    shots = os.path.join(folder, "shots")
    os.makedirs(shots)
    shot = os.path.join(shots, "shot.png")
    open(shot, "wb").close()
    paths = app.getProjectParam("projectPaths")
    # [Project], empty until the project is saved (a new project has no such row: its save adds it), and [Unsaved],
    # the shots folder until then
    value = paths.getValue()
    if "<Name>Project</Name>" not in value:
        value += "<Name>Project</Name><Value></Value>"
    paths.setValue(value + "<Name>Shots</Name><Value>[Project]/shots</Value>"
                   + "<Name>Unsaved</Name><Value>[Project]%s</Value>" % shots)
    g = app.createNode("fr.inria.built-in.Group")
    check(g is not None, "createNode(Group) failed")
    param = g.createFileParam("natronTestIn", "In")
    g.refreshUserParamsGUI()
    open_settings_panel(g)

    # an unsaved project: neither [Project] nor [Shots] is offered, and [Unsaved] is not a bookmark
    choices, bookmarks = [], []
    NatronGuiTest.setDialogAnswers([in_dialog(choices=choices, bookmarks=bookmarks), read_menu(choices)])
    param.openFile()
    wait_idle()
    print("unsaved project, \"Relative to\": %r; bookmarks: %r" % (choices, bookmarks))
    check("Absolute" in choices, "\"Relative to\" has no Absolute: %r" % choices)
    check("[Project]" not in choices and "[Shots]" not in choices and "[Unsaved]" not in choices,
          "an unsaved project offers [Project], [Shots] or [Unsaved]: %r" % choices)
    check("[Unsaved]" not in bookmarks, "an unsaved project has a bookmark through [Project]: %r" % bookmarks)

    # saved: both are offered, the shots folder is a bookmark, and "Relative to [Shots]" (chosen by the dialog for a
    # value in [Shots]) gives [Shots]/shot.png
    check(app.saveProject(os.path.join(folder, "project.ntp")), "saveProject() failed")
    param.setValue("[Shots]/other.png")
    wait_idle()
    choices, bookmarks = [], []
    NatronGuiTest.setDialogAnswers([in_dialog(choices=choices, bookmarks=bookmarks, name=shot), read_menu(choices)])
    param.openFile()
    wait_idle()
    print("saved project, \"Relative to\": %r; bookmarks: %r" % (choices, bookmarks))
    check("[Project]" in choices and "[Shots]" in choices, "a saved project doesn't offer [Project] and [Shots]: %r"
          % choices)
    check("[Shots]" in bookmarks, "the shots folder is not a bookmark: %r" % bookmarks)
    check(param.getValue() == "[Shots]/shot.png", "\"Relative to [Shots]\" gave %r" % param.getValue())
finally:
    shutil.rmtree(folder, ignore_errors=True)
