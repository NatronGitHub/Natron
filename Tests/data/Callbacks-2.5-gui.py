# Creates Callbacks-2.5.nps, the presets of a Group saved by Natron 2.5.0 ("Export presets" in the settings panel),
# and Callbacks-2.5-clipboard.xml, the node clipboard of Natron 2.5.0 (Ctrl+C) with that Group and a Tracker. The
# Group's callbacks are expressions that give a function (handlers['...']), which Natron 2.5 ran, and the Tracker has
# a track named with a Python keyword, which Natron 2.5 allowed: Tests/gui/test_callbacks_natron25_copies.py loads
# them (built-in nodes only). Run it with the GUI of the official Natron 2.5.0 release, from this directory, with
# Callbacks-2.5-gui/initGui.py, which answers the question of the first launch:
#   NATRON_PLUGIN_PATH=$PWD/Callbacks-2.5-gui xvfb-run -a Natron --no-settings Callbacks-2.5-gui.py
# (on EL9, the release also needs libcrypt.so.1, from libxcrypt-compat). It logs to Callbacks-2.5-gui.log.
import os
import sys

try:
    from PySide2 import QtCore, QtWidgets
except ImportError:  # the Linux release of Natron 2.5.0 has PySide 1, for Qt 4
    from PySide import QtCore
    from PySide import QtGui as QtWidgets

a = app1
here = os.getcwd()
g = None


def setup_group():
    """The Group, which the node creation dialog made (Natron 2.5 opened its settings panel then)."""
    global g
    g = [n for n in a.getChildren() if n.getPluginID() == 'fr.inria.built-in.Group'][0]
    g.setScriptName('CallbackGroup')
    g.createIntParam('myInt', 'My int')
    g.refreshUserParamsGUI()
    # the callbacks last: handlers is not defined here
    g.getParam('afterNodeCreated').setValue("handlers['groupAfterNodeCreated']")
    g.getParam('onParamChanged').setValue("handlers['onParamChanged']")


def log(*args):
    """Writes to Callbacks-2.5-gui.log: the GUI prints into its Script Editor."""
    with open(os.path.join(here, 'Callbacks-2.5-gui.log'), 'a') as f:
        f.write(" ".join(str(x) for x in args) + "\n")


def answer_save_dialog():
    """Answers the file dialog of Export presets, as a user who types the file name and presses Save."""
    dialog = QtWidgets.QApplication.activeModalWidget()
    edit = dialog.focusWidget()
    log("dialog:", dialog.metaObject().className(), "focus:", edit.metaObject().className())
    edit.setText(os.path.join(here, 'Callbacks-2.5.nps'))
    QtCore.QMetaObject.invokeMethod(dialog, "openSelectedFiles")


def create_group():
    """Creates the Group as a user does (Tab, the name, Return), which opens its settings panel: Natron 2.5 has no
    Python call for it."""
    graph = [w for w in QtWidgets.QApplication.allWidgets() if w.metaObject().className().endswith("NodeGraph")][0]
    QtCore.QMetaObject.invokeMethod(graph, "popCreateNodeDialog")
    QtCore.QTimer.singleShot(1000, logged(choose_group))


def choose_group():
    dialog = [w for w in QtWidgets.QApplication.topLevelWidgets()
              if w.metaObject().className().endswith("NodeCreationDialog") and w.isVisible()][0]
    dialog.findChild(QtWidgets.QLineEdit).setText('Group  [Other]')
    for kind in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
        QtWidgets.QApplication.sendEvent(dialog, QtWidgets.QKeyEvent(kind, QtCore.Qt.Key_Return, QtCore.Qt.NoModifier))
    QtCore.QTimer.singleShot(2000, logged(save_files))


def save_files():
    panels = [w for w in QtWidgets.QApplication.allWidgets()
              if w.metaObject().className().endswith("NodeSettingsPanel")]
    log("settings panels:", len(panels))
    setup_group()
    if len(panels) != 1:
        os._exit(1)
    QtCore.QTimer.singleShot(1000, logged(answer_save_dialog))
    QtCore.QMetaObject.invokeMethod(panels[0], "onExportPresetsActionTriggered")
    t = a.createNode('fr.inria.built-in.Tracker')
    t.setScriptName('Tracker1')
    tracks = t.getTrackerContext()
    tracks.createTrack().setScriptName('track1')
    # a keyword: Natron 2.5 kept it (its Python variable is a SyntaxError)
    tracks.createTrack().setScriptName('if')
    a.selectNode(g, True)
    a.selectNode(t, False)
    a.copySelectedNodes()
    with open(os.path.join(here, 'Callbacks-2.5-clipboard.xml'), 'w') as f:
        f.write(QtWidgets.QApplication.clipboard().text())
    log("saved:", os.path.exists(os.path.join(here, 'Callbacks-2.5.nps')))
    # quit without the clean-up: Natron 2.5 may crash on exit
    os._exit(0)


def logged(function):
    """function, which logs its exception: the GUI prints it into its Script Editor."""
    def run():
        try:
            function()
        except Exception:
            import traceback
            log(traceback.format_exc())
            os._exit(1)
    return run


QtCore.QTimer.singleShot(3000, logged(create_group))
