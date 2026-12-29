# Regression test for #2316 (https://github.com/NatronGitHub/Natron/issues/2316): what the Python callbacks print, and
# their errors, are shown in the Script Editor's output area as written. They went through its rich-text detection:
# a line that looked like HTML (here "<b>") was shown as rich text, without its tags and line breaks, and the spaces of
# an error, its traceback included, were collapsed. Checked for a node's onParamChanged callback
# (EffectInstance::Implementation::runChangedParamCallback()) and the project's afterNodeCreated callback
# (Node::Implementation::runOnNodeCreatedCBInternal()), which print a text and raise an error; the other callbacks (node
# deletion, input change, project load, save and close, render) and the other Python output and errors go through the
# same plain-text path (AppInstance::appendPlainTextToScriptEditor()). App.writeToScriptEditor() writes its message as
# written too: "<b>x</b>" was shown as a bold x, and "&lt;" as "<" when the message looked like HTML.
import __main__

import NatronGuiTest
from natrontest import *

out = script_editor_widget("OutputScriptTextEdit")
PRINTED = "<b>printed</b>  as  written\n  indented"
RAISED = "<i>raised</i>  as  written"
mode = {"raise": False}


def _run():
    if mode["raise"]:
        raise ValueError(RAISED)
    print(PRINTED)


# the callbacks, with the signatures that Natron checks, as module-level names of __main__, where they run
def natronTestParamChanged(thisParam, thisNode, thisGroup, app, userEdited):
    del thisParam, thisNode, thisGroup, app, userEdited  # unused
    _run()


def natronTestNodeCreated(thisNode, app, userEdited):
    del thisNode, app, userEdited  # unused
    _run()


__main__.natronTestParamChanged = natronTestParamChanged
__main__.natronTestNodeCreated = natronTestNodeCreated


def shown_by(what, run):
    """The text that run() added to the output area: its output, then its error."""
    result = []
    for raising in (False, True):
        mode["raise"] = raising
        out.clear()
        with ScriptEditorOutput():
            run()
            wait_idle()
        result.append(out.toPlainText())  # gives the non-breaking spaces of the output as spaces
    printed, error = result
    check(PRINTED in printed, "%s: the output is shown as %r, not as written (%r)" % (what, printed, PRINTED))
    check(RAISED in error, "%s: the error is shown as %r, not as written (%r)" % (what, error, RAISED))
    check("ValueError" in error and "Traceback" in error, "%s: the error has no traceback: %r" % (what, error))


node = app.createNode(GENERATOR)  # a Dot has no Python callbacks
value = node.createIntParam("value", "Value")
node.getParam("onParamChanged").set("natronTestParamChanged")
counter = [0]


def change_value():
    counter[0] += 1
    value.set(counter[0])


shown_by("onParamChanged", change_value)

created = []
app.getProjectParam("afterNodeCreated").set("natronTestNodeCreated")
try:
    shown_by("afterNodeCreated", lambda: created.append(app.createNode(GENERATOR)))
finally:
    app.getProjectParam("afterNodeCreated").set("")

# App.writeToScriptEditor(): the message as written, not as HTML
for message in ("<b>x</b>", "<p>a &lt; b</p>", "&lt;b&gt;  two  spaces"):
    out.clear()
    app.writeToScriptEditor(message)
    wait_idle()
    shown = out.toPlainText()
    check(message in shown, "writeToScriptEditor(%r) is shown as %r, not as written" % (message, shown))
