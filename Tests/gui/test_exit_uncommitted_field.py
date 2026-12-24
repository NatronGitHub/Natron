# Regression test for #2850 (https://github.com/NatronGitHub/Natron/issues/2850): a value typed in a parameter's field,
# without Return, when the project is reset, then when it is closed (which quits Natron). The value is committed
# first, while its panel and node are still there, as a focus out would commit it: the focus out of the closing
# window committed it into a Gui being torn down, a crash at exit with the real focus; with the synthetic focus of the
# GUI tests, nothing committed it. The node's onParamChanged callback records the values set.
import __main__

import NatronGuiTest
from natrontest import *

calls = []


def onParamChanged(thisParam, thisNode, thisGroup, app, userEdited):
    del thisNode, thisGroup, app, userEdited  # unused
    if thisParam.getScriptName() == "tTyped":
        calls.append(thisParam.get())


__main__.natronTestOnParamChanged = onParamChanged


def type_without_return(value):
    """A node with a parameter, its panel open, value typed in its field without Return: returns the node."""
    node = app.createNode("fr.inria.built-in.Group")
    check(node is not None, "createNode(Group) failed")
    node.createDoubleParam("tTyped", "Typed")
    node.refreshUserParamsGUI()
    node.getParam("onParamChanged").set("natronTestOnParamChanged")
    open_settings_panel(node)
    click_page(node, "User")
    click_param_field("tTyped")
    field_keys(param_field("tTyped"), "Ctrl+A")
    field_keys(param_field("tTyped"), str(int(value)))
    check(not calls, "the typed value was committed before the reset or close: %r" % calls)
    return node


# app.resetProject(), "Save changes?" answered "discard": the value is set before the node is removed
type_without_return(7.0)
NatronGuiTest.setDialogAnswers(["discard"])
check(app.resetProject(), "resetProject() failed")
check(calls == [7.0], "the value typed before resetProject(): the callback got %r, expected [7.0]" % calls)
wait_idle()

# app.closeProject(), which quits Natron once the events are processed: the value is set before
del calls[:]
type_without_return(9.0)
NatronGuiTest.setDialogAnswers(["discard"])
check(app.closeProject(), "closeProject() failed")
check(calls == [9.0], "the value typed before closeProject(): the callback got %r, expected [9.0]" % calls)
