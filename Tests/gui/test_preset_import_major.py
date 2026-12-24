# Regression test for #2943 (https://github.com/NatronGitHub/Natron/issues/2943) and #3162
# (https://github.com/NatronGitHub/Natron/issues/3162): presets exported from one major of a plug-in are not loaded on
# a node of another major of it (NodeSettingsPanel::onImportPresetsActionTriggered()), whose parameters may mean
# something else (the Clamp of Tracker 1 and 2): before #2943 they were. Since #3162, a new node of the presets' major
# gets them, on the right of the node, its inputs connected as those of the node with the same labels, selected, and a
# message says so; one Undo in the Node Graph removes it, and Redo gives it back with the presets and its inputs.
# Before #3162, the presets were refused, so that the Tracker presets of Natron 2.5.0 (major 1) could not be loaded on
# a new Tracker (major 2). Presets of a major that is not installed are refused, with an error that says so, and so
# are the presets of a multi-instance node (with its instances, which load only on an existing node); presets of the
# same major load on the node.
# The plug-in is net.natron.test.Majors (Tests/OfxTestPlugin/NatronTestPluginMajors.cpp): major 2 has the parameter
# newInMajor2, major 1 has none; both have the host's parameters, e.g. Disable (disableNode), which the presets set
# too. Tests/data/Tracker-2.5.nps (made by Tests/data/Tracker-2.5-presets.py) has the presets of a Tracker of Natron
# 2.5.0, with the tracks track1 and "if". The Tracker part needs NATRON_TEST_DATA (Tests/data, set by
# Tests/CMakeLists.txt) and openfx-misc's Transform and CornerPin, which the Tracker creates inside it; without them it
# is left out, and the Majors part still runs.
import os
import re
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


def tracks_of(tracker):
    """The script names of the tracks of a Tracker."""
    return [t.getScriptName() for t in tracker.getTrackerContext().getAllTracks()]


def import_on_new_node(node, path, presets_version, node_version, inputs):
    """Imports the presets path, of another major, on node: the new node that gets them, after checks of the message,
    which says whether its inputs are connected (inputs)."""
    before = set(n.getScriptName() for n in app.getChildren())
    log = run_action(node, "onImportPresetsActionTriggered", [answer_file_dialog(path), "ok"])
    new = [n for n in app.getChildren() if n.getScriptName() not in before]
    check(len(new) == 1 and new[0].getPluginID() == node.getPluginID(),
          "the import of %s on %s made the nodes %r" % (path, node.getScriptName(), [n.getScriptName() for n in new]))
    created = new[0]
    check(len(log) == 2 and log[0]["answer"] == "handler", "the file dialog was not shown: %r" % log)
    text = log[1]["text"]
    check(log[1]["type"] == "dialog" and log[1]["answer"] == "ok" and path in text and presets_version in text
          and node_version in text and created.getLabel() in text and "Undo in the Node Graph removes it" in text
          and (("with the same names" in text) == inputs),
          "the message of the import on a new node: %r" % log)
    selected = [n.getScriptName() for n in app.getSelectedNodes()]
    check(selected == [created.getScriptName()], "the selection is %r, not the new node" % selected)
    check(created.getPosition()[0] > node.getPosition()[0],
          "the new node, at %r, is not on the right of %s, at %r" % (created.getPosition(), node.getScriptName(),
                                                                     node.getPosition()))
    check(not created.getOutputs(), "the new node is connected to %r" % [n.getScriptName() for n in created.getOutputs()])
    return created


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

    # on major 1: a new node of major 2 gets them, the node of major 1 keeps its values
    old = app.createNode(MAJORS, 1)
    check(old is not None and old.getParam("newInMajor2") is None, "createNode(%s, 1) failed" % MAJORS)
    created = import_on_new_node(old, presets, "version 2", "version 1", False)
    check(created.getParam("newInMajor2") is not None and created.getParam("newInMajor2").getValue()
          and created.getParam("disableNode").getValue(), "the new node of major 2 does not have the presets")
    check(not old.getParam("disableNode").getValue(), "the presets of major 2 changed the node of major 1")

    # of a major that is not installed: refused, with an error that says so
    with open(presets, encoding="utf-8") as f:
        text = f.read()
    check(text.count("<Plugin_major_version>2</Plugin_major_version>") == 1, "the major of %s is not 2" % presets)
    major3 = os.path.join(tmpdir, "major3.nps")
    with open(major3, "w", encoding="utf-8") as f:
        f.write(text.replace("<Plugin_major_version>2</Plugin_major_version>",
                             "<Plugin_major_version>3</Plugin_major_version>"))
    before = len(app.getChildren())
    log = run_action(old, "onImportPresetsActionTriggered", [answer_file_dialog(major3), "ok"])
    check(len(log) == 2 and log[0]["answer"] == "handler", "the file dialog was not shown: %r" % log)
    check(log[1]["type"] == "dialog" and log[1]["answer"] == "ok" and major3 in log[1]["text"]
          and "Version 3 of %s is not installed" % MAJORS in log[1]["text"],
          "no error for the presets of a major that is not installed: %r" % log)
    check(len(app.getChildren()) == before and not old.getParam("disableNode").getValue(),
          "the presets of a major that is not installed changed the project")

    # of a multi-instance node (the node and an instance, as the trackers of Natron 1 wrote them): refused, with an
    # error that says why
    node_element = text[text.index("<Node "):text.index("</Node>") + len("</Node>")]
    # the class information is on the first object of each class only
    instance = re.sub(r' class_id="[0-9]+" tracking_level="[0-9]+" version="[0-9]+"', "", node_element)
    check(text.count("<NodesCount>1</NodesCount>") == 1, "the node count of %s is not 1" % presets)
    instances = os.path.join(tmpdir, "instances.nps")
    with open(instances, "w", encoding="utf-8") as f:
        f.write(text.replace("<NodesCount>1</NodesCount>", "<NodesCount>2</NodesCount>")
                .replace(node_element, node_element + "\n" + instance))
    before = len(app.getChildren())
    log = run_action(old, "onImportPresetsActionTriggered", [answer_file_dialog(instances), "ok"])
    check(len(log) == 2 and log[0]["answer"] == "handler", "the file dialog was not shown: %r" % log)
    check(log[1]["type"] == "dialog" and log[1]["answer"] == "ok" and instances in log[1]["text"]
          and "the instances of the node" in log[1]["text"],
          "no error for the presets of a multi-instance node: %r" % log)
    check(len(app.getChildren()) == before and not old.getParam("disableNode").getValue(),
          "the presets of a multi-instance node changed the project")

    # on major 2: loaded, without an error
    new = app.createNode(MAJORS, 2)
    check(new is not None and not new.getParam("newInMajor2").getValue(), "createNode(%s, 2) failed" % MAJORS)
    log = run_action(new, "onImportPresetsActionTriggered", [answer_file_dialog(presets)])
    check(len(log) == 1 and log[0]["answer"] == "handler", "dialogs at the import on major 2: %r" % log)
    check(new.getParam("newInMajor2").getValue() and new.getParam("disableNode").getValue(),
          "the presets of major 2 did not load on major 2")

    # the Tracker makes its internal nodes from openfx-misc's Transform and CornerPin: without them, no Tracker
    if not all(p in natron.getPluginIDs() for p in TRACKER_PLUGINS):
        print("no Transform or CornerPin plug-in (openfx-misc), which the Tracker needs: the Tracker part is left out")
    else:
        # the presets of a Tracker of Natron 2.5.0 (major 1) on a new Tracker (major 2), connected to a Dot: a new
        # Tracker 1 gets them, with the Dot as its Source
        check(data, "NATRON_TEST_DATA is not set (Tests/CMakeLists.txt sets it)")
        tracker25 = os.path.join(data, "Tracker-2.5.nps")
        dot = app.createNode("fr.inria.built-in.Dot")
        tracker = app.createNode(TRACKER)
        check(tracker is not None and tracker_major(tracker) == 2, "createNode(%s) made no Tracker 2" % TRACKER)
        check(tracker.connectInput(0, dot), "cannot connect the Tracker to the Dot")
        created = import_on_new_node(tracker, tracker25, "version 1", "version 2", True)
        check(tracker_major(created) == 1, "the new Tracker is not a Tracker 1")
        check(tracks_of(created) == ["track1", "if"], "the new Tracker has the tracks %r" % tracks_of(created))
        check(input_name(created, 0) == dot.getScriptName(), "the new Tracker's Source is %r" % input_name(created, 0))
        check(tracks_of(tracker) == [], "the presets of Natron 2.5 changed the Tracker 2")
        name = created.getScriptName()
        undo("NodeGraph")
        check(app.getNode(name) is None, "Undo did not remove the new Tracker")
        check(app.getNode(tracker.getScriptName()) is not None and tracks_of(tracker) == [],
              "Undo changed the Tracker 2")
        redo("NodeGraph")
        again = app.getNode(name)
        check(again is not None and tracks_of(again) == ["track1", "if"], "Redo did not give the new Tracker back")
        for n, what in ((again, "the new Tracker"), (tracker, "the Tracker 2")):
            check(input_name(n, 0) == dot.getScriptName(),
                  "after Redo, the Source of %s is %r" % (what, input_name(n, 0)))
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
