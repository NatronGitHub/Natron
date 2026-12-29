# Regression test for #3128 (https://github.com/NatronGitHub/Natron/issues/3128), with two project windows: an
# expression typed in a numeric field of the first project's floating settings panel, then a switch to another
# application, keeps the edit (test_param_field_focus_away_regressions.py). A Save, a copy saved by a script or a
# reset of the second project leaves that edit as it is: the field still shows the typed text, and the first
# project's parameter is unchanged. A Save of the first project then commits it. (The harness's undo stacks are those
# of the last window: test_param_field_focus_away_regressions.py checks the undo step of a commit at a Save.) The
# window switch is setWindowActive(), which needs the synthetic focus: with the real focus (NATRON_TEST_NO_FOCUS=0),
# the test does nothing.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText
EXPR = "thisNode.tSrc.get() * 10"
TYPED = EXPR + " + 1"

if not synthetic_focus():
    print("the real focus (NATRON_TEST_NO_FOCUS=0): not run (setWindowActive() needs the synthetic focus)")
else:
    first = app
    tmpdir = tempfile.mkdtemp(prefix="natron-test-3128-")
    try:
        # the project of the second window: a Dot
        dot = first.createNode("fr.inria.built-in.Dot")
        check(dot is not None, "createNode(Dot) failed")
        other = os.path.join(tmpdir, "other.ntp")
        check(first.saveProjectAs(other), "saveProjectAs(other.ntp) failed")
        dot.destroy()

        # the first window: a node with an expression, its panel floating, saved so that the next project opens in
        # a new window
        node = first.createNode("fr.inria.built-in.Group")
        check(node is not None, "createNode(Group) failed")
        src = node.createDoubleParam("tSrc", "Source")
        expr = node.createDoubleParam("tExpr", "Expression")
        src.setValue(2.0)
        node.refreshUserParamsGUI()
        open_settings_panel(node)
        click_page(node, "User")
        check(expr.setExpression(EXPR, False), "setExpression")
        wait_idle()
        check(QtCore.QMetaObject.invokeMethod(settings_panel(node), "floatPanel"), "floatPanel() failed")
        wait_idle()
        first_path = os.path.join(tmpdir, "first.ntp")
        check(first.saveProjectAs(first_path), "saveProjectAs(first.ntp) failed")
        instances = natron.getNumInstances()
        second = first.loadProject(other)
        wait_idle()
        check(second is not None, "loadProject(other.ntp) failed")
        check(natron.getNumInstances() == instances + 1, "the project was not opened in a new window")

        # ' + 1' typed at the end of the expression shown in the floating panel, then a switch to another application
        w = click_param_field("tExpr")
        field_keys(param_field("tExpr"), line_end_key())
        type_text(param_field("tExpr"), " + 1")
        NatronGuiTest.setWindowActive(w.objectName(), False)
        wait_idle()

        def check_kept(what):
            check(param_field("tExpr").text() == TYPED and expr.getExpression(0)[0] == EXPR,
                  "' + 1' typed in the first project's floating panel, a window switch, then %s: the field shows %r, "
                  "the expression %r" % (what, param_field("tExpr").text(), expr.getExpression(0)[0]))

        check_kept("nothing")
        check(second.saveProjectAs(os.path.join(tmpdir, "other2.ntp"), TEXT), "saveProjectAs(other2.ntp) failed")
        wait_idle()
        check_kept("a Save As of the second project")
        check(second.saveProjectCopy(os.path.join(tmpdir, "copy.ntp"), TEXT), "saveProjectCopy(copy.ntp) failed")
        wait_idle()
        check_kept("a copy of the second project saved by a script")
        NatronGuiTest.setDialogAnswers(["discard"])
        check(second.resetProject(), "resetProject() of the second window failed")
        wait_idle()
        NatronGuiTest.setDialogAnswers([])  # (unused if the saved project wasn't modified)
        check_kept("a reset of the second project")

        # a Save of the first project commits the edit, which the saved file has
        check(first.saveProject(first_path, TEXT), "saveProject(first.ntp) failed")
        wait_idle()
        check(expr.getExpression(0)[0] == TYPED, "then a Save of the first project: the expression %r"
              % (expr.getExpression(0)[0],))
        with open(first_path) as f:
            check(TYPED in f.read(), "the saved first project lacks the expression %r" % (TYPED,))
        NatronGuiTest.setWindowActive(w.objectName(), True)
        wait_idle()
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
