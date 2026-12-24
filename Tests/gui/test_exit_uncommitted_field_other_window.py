# Regression test for #2850 (https://github.com/NatronGitHub/Natron/issues/2850), with two project windows: resetting
# the project of one window commits the value typed, without Return, in a field of that window only. A field of the
# other window keeps its typed text, uncommitted, until that window's own project is reset. The node's onParamChanged
# callback records the values set.
import os
import shutil
import tempfile

import __main__

import NatronGuiTest
from natrontest import *

first = app
calls = []


def onParamChanged(thisParam, thisNode, thisGroup, app, userEdited):
    del thisNode, thisGroup, app, userEdited  # unused
    if thisParam.getScriptName() == "tTyped":
        calls.append(thisParam.get())


__main__.natronTestOnParamChanged = onParamChanged

tmpdir = tempfile.mkdtemp(prefix="natron-test-2850-")
try:
    # the project of the second window: a Dot
    dot = first.createNode("fr.inria.built-in.Dot")
    check(dot is not None, "createNode(Dot) failed")
    other = os.path.join(tmpdir, "other.ntp")
    check(first.saveProjectAs(other), "saveProjectAs(other.ntp) failed")
    dot.destroy()

    # the first window: a node with a parameter, its panel open, saved so that the next project opens in a new window
    node = first.createNode("fr.inria.built-in.Group")
    check(node is not None, "createNode(Group) failed")
    node.createDoubleParam("tTyped", "Typed")
    node.refreshUserParamsGUI()
    node.getParam("onParamChanged").set("natronTestOnParamChanged")
    open_settings_panel(node)
    click_page(node, "User")
    check(first.saveProjectAs(os.path.join(tmpdir, "first.ntp")), "saveProjectAs(first.ntp) failed")
    instances = natron.getNumInstances()
    second = first.loadProject(other)
    wait_idle()
    check(second is not None, "loadProject(other.ntp) failed")
    check(natron.getNumInstances() == instances + 1, "the project was not opened in a new window")

    # 5 typed in the field of the first window, without Return
    click_param_field("tTyped")
    field_keys(param_field("tTyped"), "Ctrl+A")
    field_keys(param_field("tTyped"), "5")
    check(not calls, "the typed value was committed before any reset: %r" % calls)

    # the second window's project is reset: the first window's field is not committed
    NatronGuiTest.setDialogAnswers(["discard"])
    check(second.resetProject(), "resetProject() of the second window failed")
    wait_idle()
    check(not calls, "resetting the second window's project committed the first window's field: %r" % calls)

    # the first window's project is reset: its field is committed first
    NatronGuiTest.setDialogAnswers(["discard"])
    check(first.resetProject(), "resetProject() of the first window failed")
    wait_idle()
    check(calls == [5.0], "the value typed before resetProject(): the callback got %r, expected [5.0]" % calls)
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
