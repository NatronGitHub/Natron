# Regression test: importing presets that also have instances (NodesCount > 1, as the multi-instance trackers of
# Natron 1 wrote them) on a node of the same plug-in and major that is no multi-instance node shows an error and
# changes nothing (NodeSettingsPanel::onImportPresetsActionTriggered()). Before the fix, LoadNodePresetsCommand::redo()
# created the instances with the node's multi-instance panel, which such a node doesn't have: Natron crashed. The file
# is the presets that "Export presets" writes for a Generator, with the node repeated as an instance.
import os
import re
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

require_plugin(GENERATOR)


def answer_file_dialog(path):
    """The answer to the file dialog: path, as a user who types it and presses Open or Save."""
    def answer(title, text, class_name):
        del title, text  # unused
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
    open_settings_panel(node)
    panels = [w for w in all_widgets()
              if w.metaObject().className() == "Natron::NodeSettingsPanel" and w.objectName() == node.getScriptName()]
    check(len(panels) == 1, "%d settings panels for %s" % (len(panels), node.getScriptName()))
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(answers)
    check(QtCore.QMetaObject.invokeMethod(panels[0], slot), "%s() failed" % slot)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    log = list(NatronGuiTest.getDialogLog())
    print("%s on %s: dialogs %r" % (slot, node.getScriptName(), log))
    return log


tmpdir = tempfile.mkdtemp(prefix="natron-test-presets-instances-")
try:
    exported = os.path.join(tmpdir, "generator.nps")
    source = app.createNode(GENERATOR)
    check(source is not None, "createNode(%s) failed" % GENERATOR)
    source.getParam("disableNode").setValue(True)
    log = run_action(source, "onExportPresetsActionTriggered", [answer_file_dialog(exported)])
    check(os.path.isfile(exported), "Export presets wrote no %s: %r" % (exported, log))

    # the node and an instance: the Node element again, without the class information, which only the first object of
    # each class has
    with open(exported, encoding="utf-8") as f:
        text = f.read()
    check(text.count("<NodesCount>1</NodesCount>") == 1, "the node count of %s is not 1" % exported)
    node_element = text[text.index("<Node "):text.index("</Node>") + len("</Node>")]
    instance = re.sub(r' class_id="[0-9]+" tracking_level="[0-9]+" version="[0-9]+"', "", node_element)
    presets = os.path.join(tmpdir, "instances.nps")
    with open(presets, "w", encoding="utf-8") as f:
        f.write(text.replace("<NodesCount>1</NodesCount>", "<NodesCount>2</NodesCount>")
                .replace(node_element, node_element + "\n" + instance))

    target = app.createNode(GENERATOR)
    check(target is not None, "createNode(%s) failed" % GENERATOR)
    before = len(app.getChildren())
    log = run_action(target, "onImportPresetsActionTriggered", [answer_file_dialog(presets), "ok"])
    check(len(log) == 2 and log[0]["answer"] == "handler", "the file dialog was not shown: %r" % log)
    check(log[1]["type"] == "dialog" and log[1]["answer"] == "ok" and presets in log[1]["text"]
          and "instances of a multi-instance node" in log[1]["text"],
          "no error for presets with instances on a node without a multi-instance panel: %r" % log)
    check(len(app.getChildren()) == before and not target.getParam("disableNode").getValue(),
          "the presets with instances changed the project")
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
