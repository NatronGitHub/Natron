# The report of a project load on the nodes that keep an older major of their plug-in than the newest one installed
# (#2951, GuiAppInstance::showPluginVersionsReport()): the GUI shows it at every load that has such nodes (#3164), in
# a dialog that is not modal, so that the user can look for the nodes while it is open (and a test that doesn't
# expect it isn't stopped by it); in test mode, its text also goes to the Qt messages. The node keeps its major. The
# report itself is checked by Tests/NewerMajorNodes_Test.cpp.
# The report names each node as Find in the Node Graph finds it (its label, in the graph of its group), and this test
# finds each one with Find (Ctrl+F); its text can be selected and copied, and the Script Editor gets it too. Before
# #3164, the report was a message box whose list (of fully qualified script names) could not be copied, and the
# Script Editor didn't list these nodes. The OpenColorIO part of the report: test_load_report_ocio.py.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

MAJORS = "net.natron.test.Majors"  # majors 1 and 2 (Tests/OfxTestPlugin/NatronTestPluginMajors.cpp)
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText
PYTHON = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatPython

require_plugin(MAJORS)
tmpdir = tempfile.mkdtemp(prefix="natron-test-2951-")
try:
    old = app.createNode(MAJORS, 1)
    check(old is not None and old.setScriptName("Old"), "createNode(%s, 1) failed" % MAJORS)
    old.setLabel("Old")  # a node renamed in the Node Graph gets both names
    # major 2 has the parameter newInMajor2, major 1 has not
    check(old.getParam("newInMajor2") is None, "Old was created with major 2")
    # also as Python, for a load in the same window (below)
    python_project = os.path.join(tmpdir, "majors.py")
    check(app.saveProjectAs(python_project, PYTHON), "saveProjectAs(%s) failed" % python_project)
    project = os.path.join(tmpdir, "majors.ntp")
    check(app.saveProjectAs(project, TEXT), "saveProjectAs(%s) failed" % project)
    check(app.resetProject(), "resetProject() failed")
    wait_idle()

    loaded, reports = load_reports(app, project, "first load")
    line = "Old (Majors, %s): version 1; version 2 is installed." % MAJORS
    check(len(reports) == 1, "one report expected at the load, got %r" % reports)
    check(line in reports[0].split("\n"), "%r not in the report %r" % (line, reports[0]))
    check("majors.ntp has nodes" in reports[0], "the report doesn't name the project: %r" % reports[0])
    check_load_report_dialog(reports[0], "first load")
    node = loaded.getNode("Old")
    check(node is not None, "no Old node")
    check(node.getParam("newInMajor2") is None, "Old is loaded with major 2")
    check(find_in_graph(None, "Old") == ["Old"], "Find doesn't select Old")

    # a load in the same window while the report is shown: File > Open loads there when the graph is empty (here
    # after its nodes are deleted); closing the project closes the report, which the event loop deletes later, and
    # the load shows a new one, which stays. (This step passes without the reset of the dialog's pointer in
    # GuiAppInstance::showPluginVersionsReport() too: in these loads, the closed dialog is already deleted when the
    # report is shown. The reset is kept, so that the pointer never names a dialog that is to be deleted.)
    for node in loaded.getChildren():
        node.destroy()
    wait_idle()
    check(not loaded.getChildren(), "nodes left: %r" % [n.getScriptName() for n in loaded.getChildren()])
    check(load_report_dialog() is not None, "the report was closed when its nodes were deleted")
    instances = natron.getNumInstances()
    same, reports = load_reports(loaded, python_project, "load in the same window")
    check(natron.getNumInstances() == instances and same.getProjectParam("projectName").getValue() == "majors.py",
          "majors.py was not loaded in the same window")
    check(len(reports) == 1, "the report was not shown at the load in the same window: %r" % reports)
    check_load_report_dialog(reports[0], "load in the same window")
    loaded = same

    # closing the project closes the report, which doesn't modify the project; the next load shows the report again
    NatronGuiTest.clearDialogLog()
    check(loaded.resetProject(), "resetProject() failed")
    wait_idle()
    log = list(NatronGuiTest.getDialogLog())
    check(not log, "a question when closing the project after the report: %r" % log)
    check(load_report_dialog() is None, "the report is still shown after the project was closed")
    loaded, reports = load_reports(loaded, project, "second load")
    check(len(reports) == 1, "the report was not shown at the second load: %r" % reports)
    check_load_report_dialog(reports[0], "second load")

    # a node with an older major in a group, and a node whose label is not its script name: named as Find finds them,
    # with their group, and with the script name where it is not the label
    group = loaded.createNode("fr.inria.built-in.Group")
    check(group is not None, "cannot create a Group")
    group_name = group.getScriptName()
    inner = loaded.createNode(MAJORS, 1, group)
    check(inner is not None and inner.setScriptName("Inner"), "createNode(%s, 1) in %s failed" % (MAJORS, group_name))
    inner.setLabel("Inner")
    loaded.getNode("Old").setLabel("Old label")
    check(loaded.saveProject(project), "saveProject(%s) failed" % project)
    check(loaded.resetProject(), "resetProject() failed after the save")
    wait_idle()
    before = len(script_editor_output())
    loaded, reports = load_reports(loaded, project, "saved with more nodes")
    check(len(reports) == 1, "the report was not shown after the save: %r" % reports)
    group = loaded.getNode(group_name)
    check(group is not None, "no %s node" % group_name)
    inner_line = "Inner in %s (Majors, %s): version 1; version 2 is installed." % (group.getLabel(), MAJORS)
    label_line = "Old label, script name Old (Majors, %s): version 1; version 2 is installed." % MAJORS
    report_lines = reports[0].split("\n")
    check(inner_line in report_lines, "%r not in the report %r" % (inner_line, reports[0]))
    check(label_line in report_lines, "%r not in the report %r" % (label_line, reports[0]))
    check_load_report_dialog(reports[0], "saved with more nodes")
    check(find_in_graph(None, "Old label") == ["Old"], "Find doesn't select Old by its label")
    check(find_in_graph(group, "Inner") == ["Inner"], "Find in %s doesn't select Inner" % group_name)

    # the Script Editor has the same text
    # (its output shows no empty lines)
    output = script_editor_output()[before:]
    expected = [l.strip() for l in (LOAD_REPORT_TITLE + "\n" + reports[0]).split("\n") if l.strip()]
    got = [l.strip() for l in output.split("\n") if l.strip()]
    check(any(got[i:i + len(expected)] == expected for i in range(len(got))),
          "the Script Editor doesn't have the report: %r" % output)
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
