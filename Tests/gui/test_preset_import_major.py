# Regression test for #2943 (https://github.com/NatronGitHub/Natron/issues/2943): presets exported from one major of a
# plug-in are refused on a node of another major of it, with an error, as the presets of another plug-in are
# (NodeSettingsPanel::onImportPresetsActionTriggered()): another major may give its parameters another meaning (the
# Clamp of Tracker 1 and 2). Before the fix they were applied. Presets of the same major still load. The plug-in is
# net.natron.test.Majors (Tests/OfxTestPlugin/NatronTestPluginMajors.cpp): major 2 has the parameter newInMajor2,
# major 1 has none; both have the host's parameters, e.g. Disable (disableNode), which the presets set too.
# Regression test for #3162 (https://github.com/NatronGitHub/Natron/issues/3162): the error says where a node of the
# presets' major is. Tests/data/Tracker-2.5.nps (made by Tests/data/Tracker-2.5-presets.py) has the presets of a
# Tracker of Natron 2.5.0, of major 1, which a new Tracker (major 2) refuses: the error says that a project saved by
# Natron 2.5 has a Tracker of version 1. The Tracker part needs NATRON_TEST_DATA (Tests/data, set by Tests/CMakeLists.txt).
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

MAJORS = "net.natron.test.Majors"
TRACKER = "fr.inria.built-in.Tracker"
require_plugin(MAJORS)
# set by ctest; checked by the Tracker part only, so that the Majors part runs without it
data = os.environ.get("NATRON_TEST_DATA")


def tracker_major(tracker):
    """The major of a Tracker: the Fitting Error of a Tracker 1, the Tracker of Natron 2.5, is computed as in 2.5."""
    return 1 if "computed as in Natron 2.5" in tracker.getParam("fittingError").getHelp() else 2


def panel_of(node):
    """The settings panel of node (a Natron::NodeSettingsPanel widget), opened if it was not."""
    open_settings_panel(node)
    panels = [w for w in all_widgets()
              if w.metaObject().className() == "Natron::NodeSettingsPanel" and w.objectName() == node.getScriptName()]
    check(len(panels) == 1, "%d settings panels for %s" % (len(panels), node.getScriptName()))
    return panels[0]


def answer_file_dialog(path):
    """The answer to the file dialog: path, as a user who types it and presses Open or Save."""
    def answer(title, text, class_name):
        dialog = QtWidgets.QApplication.activeModalWidget()
        edit = dialog.focusWidget()  # the file name line edit has the focus when the dialog opens
        check(isinstance(edit, QtWidgets.QLineEdit), "%s: the focus widget is %r, not the file name" % (class_name, edit))
        edit.setText(path)
        check(QtCore.QMetaObject.invokeMethod(dialog, "openSelectedFiles"), "openSelectedFiles() failed")
        check(not dialog.isVisible(), "the file dialog did not accept %s" % path)
        return None
    return answer


def run_action(node, slot, answers):
    """Run the action slot of the Settings menu of the panel of node, with the dialog answers; returns the dialog log."""
    panel = panel_of(node)
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(answers)
    check(QtCore.QMetaObject.invokeMethod(panel, slot), "%s() failed" % slot)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    log = list(NatronGuiTest.getDialogLog())
    print("%s on %s: dialogs %r" % (slot, node.getScriptName(), log))
    return log


tmpdir = tempfile.mkdtemp(prefix="natron-test-2943-")
try:
    presets = os.path.join(tmpdir, "major2.nps")
    source = app.createNode(MAJORS, 2)
    check(source is not None and source.getParam("newInMajor2") is not None, "createNode(%s, 2) failed" % MAJORS)
    source.getParam("newInMajor2").setValue(True)
    source.getParam("disableNode").setValue(True)  # a parameter of both majors
    log = run_action(source, "onExportPresetsActionTriggered", [answer_file_dialog(presets)])
    check(os.path.isfile(presets), "Export presets wrote no %s: %r" % (presets, log))

    # on major 1: refused, with an error that names both majors
    old = app.createNode(MAJORS, 1)
    check(old is not None and old.getParam("newInMajor2") is None, "createNode(%s, 1) failed" % MAJORS)
    log = run_action(old, "onImportPresetsActionTriggered", [answer_file_dialog(presets), "ok"])
    check(len(log) == 2 and log[0]["answer"] == "handler", "the file dialog was not shown: %r" % log)
    check(log[1]["type"] == "dialog" and log[1]["answer"] == "ok" and presets in log[1]["text"]
          and "version 2" in log[1]["text"] and "version 1" in log[1]["text"]
          and "a newer version of the plug-in" in log[1]["text"],
          "no error for the presets of major 2 on major 1: %r" % log)
    check(not old.getParam("disableNode").getValue(), "the refused presets of major 2 changed the node of major 1")

    # on major 2: loaded, without an error
    new = app.createNode(MAJORS, 2)
    check(new is not None and not new.getParam("newInMajor2").getValue(), "createNode(%s, 2) failed" % MAJORS)
    log = run_action(new, "onImportPresetsActionTriggered", [answer_file_dialog(presets)])
    check(len(log) == 1 and log[0]["answer"] == "handler", "dialogs at the import on major 2: %r" % log)
    check(new.getParam("newInMajor2").getValue() and new.getParam("disableNode").getValue(),
          "the presets of major 2 did not load on major 2")

    # the presets of a Tracker of Natron 2.5.0 (major 1) on a new Tracker (major 2): refused, with an error that says
    # where a Tracker of version 1 is
    check(data, "NATRON_TEST_DATA is not set (Tests/CMakeLists.txt sets it)")
    tracker25 = os.path.join(data, "Tracker-2.5.nps")
    tracker = app.createNode(TRACKER)
    check(tracker is not None and tracker_major(tracker) == 2, "createNode(%s) made no Tracker 2" % TRACKER)
    log = run_action(tracker, "onImportPresetsActionTriggered", [answer_file_dialog(tracker25), "ok"])
    check(len(log) == 2 and log[0]["answer"] == "handler", "the file dialog was not shown: %r" % log)
    check(log[1]["type"] == "dialog" and log[1]["answer"] == "ok" and tracker25 in log[1]["text"]
          and "version 1 of the plug-in %s" % TRACKER in log[1]["text"] and "Natron 2.5" in log[1]["text"],
          "the error for the Tracker presets of Natron 2.5 does not say where a Tracker 1 is: %r" % log)
    check(len(tracker.getTrackerContext().getAllTracks()) == 0, "the refused presets of Natron 2.5 changed the Tracker")
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
