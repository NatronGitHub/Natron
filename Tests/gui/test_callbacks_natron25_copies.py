"""A node clipboard and a presets file of Natron 2.5 keep their callback expressions, as in Natron 2.5 (#3070).

Natron 2.5 evaluated the text of a callback parameter, so that an expression that gives a function, such as
handlers['cb'], was a callback; Natron 2.6 runs only a function name from a file that it saved (#3051). Saved by the
official Natron 2.5.0 release (Tests/data/Callbacks-2.5-gui.py): Tests/data/Callbacks-2.5-clipboard.xml, a node
clipboard (Ctrl+C) with a Group whose afterNodeCreated and onParamChanged are such expressions, and a Tracker with a
track named "if" (a keyword, which 2.5 allowed), and Tests/data/Callbacks-2.5.nps, the presets of that Group. Pasted
or imported, the callbacks run; copied and pasted again by this version, they don't; the track keeps its name. A
callback typed in the settings panel of the 2.6 copy runs as in 2.5; Ctrl+Z gives the copy's text and rule back, and
redo the typed ones.
Skipped without openfx-misc's Transform and CornerPin, which the Tracker creates inside it; needs NATRON_TEST_DATA
(Tests/data, set by Tests/CMakeLists.txt).
"""
import __main__
import os

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

calls = []  # the callbacks that ran, by the key of handlers
# the callbacks of the files: handlers['<key>'] (a module-level name of __main__, where the callbacks run), with the
# argument names that Natron checks
__main__.handlers = {
    "groupAfterNodeCreated": lambda thisNode, app, userEdited: calls.append("groupAfterNodeCreated"),
    "onParamChanged": lambda thisParam, thisNode, thisGroup, app, userEdited: calls.append("onParamChanged"),
}
EXPECTED_25 = ["groupAfterNodeCreated", "onParamChanged"]

data = os.environ.get("NATRON_TEST_DATA")
if not data:
    NatronGuiTest.skip("NATRON_TEST_DATA is not set")
for plugin in ("net.sf.openfx.TransformPlugin", "net.sf.openfx.CornerPinPlugin"):  # inside the pasted Tracker
    require_plugin(plugin)


def exercise(group):
    """Creates a node in the Group and changes its param: the callbacks that ran."""
    texts = (group.getParam("afterNodeCreated").getValue(), group.getParam("onParamChanged").getValue())
    check(texts == ("handlers['groupAfterNodeCreated']", "handlers['onParamChanged']"),
          "the callbacks of %s are not those of the file: %r" % (group.getScriptName(), texts))
    del calls[:]
    app.createNode("fr.inria.built-in.Dot", -1, group)
    group.getParam("myInt").setValue(group.getParam("myInt").getValue() + 1)
    wait_idle()
    ran = sorted(set(calls))
    del calls[:]
    return ran


def paste():
    """Pastes the system clipboard in the Node Graph: the new nodes, by script name."""
    before = set(n.getScriptName() for n in app.getChildren())
    app.pasteNodes()
    wait_idle()
    return dict((n.getScriptName(), n) for n in app.getChildren() if n.getScriptName() not in before)


clipboard = QtWidgets.QApplication.clipboard()

# the clipboard of Natron 2.5: its callbacks run, its keyword track keeps its name
with open(os.path.join(data, "Callbacks-2.5-clipboard.xml"), encoding="utf-8") as f:
    clipboard.setText(f.read())
pasted = paste()
check(sorted(pasted) == ["CallbackGroup", "Tracker1"], "the paste of the 2.5 clipboard made %r" % sorted(pasted))
check(exercise(pasted["CallbackGroup"]) == EXPECTED_25, "the callbacks of the 2.5 clipboard did not run")
tracks = [t.getScriptName() for t in pasted["Tracker1"].getTrackerContext().getAllTracks()]
check(tracks == ["track1", "if"], "the tracks of the 2.5 clipboard are %r" % tracks)

# copied and pasted by this version: the callbacks are those of a 2.6 file, which are function names only
app.clearSelection()
app.selectNode(pasted["CallbackGroup"], True)
app.copySelectedNodes()
for node in pasted.values():
    node.destroy()
wait_idle()
copy = paste()
check(sorted(copy) == ["CallbackGroup"], "the paste of the copy made %r" % sorted(copy))
ran = exercise(copy["CallbackGroup"])
check(ran == [], "the callbacks of a copy made by this version ran: %r" % ran)

# a callback typed in the settings panel of the copy follows the 2.5 rule; Ctrl+Z gives the copy's text back, with its
# rule (the text of a 2.6 file: a function name only), and redo the typed text, with the 2.5 rule
group = copy["CallbackGroup"]
callback = group.getParam("onParamChanged")
TYPED = "handlers['typed']"
__main__.handlers["typed"] = lambda thisParam, thisNode, thisGroup, app, userEdited: calls.append("typed")


def param_change():
    """Changes the Group's param: the callbacks that ran."""
    del calls[:]
    group.getParam("myInt").setValue(group.getParam("myInt").getValue() + 1)
    wait_idle()
    ran = sorted(set(calls))
    del calls[:]
    return ran


def check_callback(text, ran, what):
    check(callback.getValue() == text, "%s: the callback is %r, not %r" % (what, callback.getValue(), text))
    got = param_change()
    check(got == ran, "%s: the callbacks %r ran, not %r" % (what, got, ran))


open_settings_panel(group)
click_page(group, "Node")
field = click_param_field("onParamChanged", "LineEdit", count=1)
field.selectAll()
type_text(field, TYPED)
press_key(field, "Return")
wait_idle()
check_callback(TYPED, ["typed"], "the callback typed in the panel of a 2.6 copy")
field_keys(field, "Ctrl+Z")
check_callback("handlers['onParamChanged']", [], "Ctrl+Z after the callback typed")
field_keys(field, redo_shortcut())
check_callback(TYPED, ["typed"], "%s after Ctrl+Z" % redo_shortcut())
field_keys(field, "Ctrl+Z")
check_callback("handlers['onParamChanged']", [], "Ctrl+Z after the redo")
close_settings_panel(group)
copy["CallbackGroup"].destroy()
wait_idle()

# the presets of Natron 2.5, imported onto a Group: its callbacks run
group = app.createNode("fr.inria.built-in.Group")
check(group is not None, "cannot create a Group")
open_settings_panel(group)
panels = [w for w in all_widgets()
          if w.metaObject().className() == "Natron::NodeSettingsPanel" and w.objectName() == group.getScriptName()]
check(len(panels) == 1, "%d settings panels for %s" % (len(panels), group.getScriptName()))
presets = os.path.join(data, "Callbacks-2.5.nps")


def open_presets(title, text, class_name):
    """Answers the file dialog with the presets file, as a user who types its path and presses Open."""
    del title, text  # unused
    dialog = QtWidgets.QApplication.activeModalWidget()
    edit = dialog.focusWidget()  # the file name line edit has the focus when the dialog opens
    check(isinstance(edit, QtWidgets.QLineEdit), "%s: the focus widget is %r, not the file name" % (class_name, edit))
    edit.setText(presets)
    check(QtCore.QMetaObject.invokeMethod(dialog, "openSelectedFiles"), "openSelectedFiles() failed")
    return None


NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers([open_presets])
check(QtCore.QMetaObject.invokeMethod(panels[0], "onImportPresetsActionTriggered"), "onImportPresetsActionTriggered() failed")
wait_idle()
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["answer"] == "handler", "the dialogs of the import are %r" % log)
check(group.getParam("myInt") is not None, "the presets did not give the Group its param")
check(exercise(group) == EXPECTED_25, "the callbacks of the 2.5 presets did not run")
clipboard.clear()
