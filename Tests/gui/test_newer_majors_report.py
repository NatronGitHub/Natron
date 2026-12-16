# The report of a project load on the nodes that keep an older major of their plug-in than the newest one installed
# (#2951, GuiAppInstance::showPluginVersionsReport()): the GUI shows it in one dialog, but in test mode, where a
# dialog that the test doesn't expect fails the test (the other GUI tests load projects with such nodes), it goes to
# the Qt messages instead. The node keeps its major. The report itself is checked by Tests/NewerMajorNodes_Test.cpp.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

MAJORS = "net.natron.test.Majors"  # majors 1 and 2 (Tests/OfxTestPlugin/NatronTestPluginMajors.cpp)
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText

require_plugin(MAJORS)
tmpdir = tempfile.mkdtemp(prefix="natron-test-2951-")
try:
    old = app.createNode(MAJORS, 1)
    check(old is not None and old.setScriptName("Old"), "createNode(%s, 1) failed" % MAJORS)
    # major 2 has the parameter newInMajor2, major 1 has not
    check(old.getParam("newInMajor2") is None, "Old was created with major 2")
    project = os.path.join(tmpdir, "majors.ntp")
    check(app.saveProjectAs(project, TEXT), "saveProjectAs(%s) failed" % project)
    check(app.resetProject(), "resetProject() failed")
    wait_idle()

    NatronGuiTest.clearDialogLog()
    NatronGuiTest.clearMessageLog()
    loaded = app.loadProject(project)
    wait_idle()
    check(loaded is not None, "the project was not loaded")
    log = list(NatronGuiTest.getDialogLog())
    check(not log, "dialogs at the load in test mode: %r" % log)
    line = "Old (%s): version 1; version 2 is installed." % MAJORS
    messages = list(NatronGuiTest.getMessageLog())
    reports = [m for m in messages if m.startswith("Plug-in versions\n")]
    check(len(reports) == 1, "one report expected at the load, got %r" % messages)
    check(line in reports[0].split("\n"), "%r not in the report %r" % (line, reports[0]))
    check("majors.ntp has nodes" in reports[0], "the report doesn't name the project: %r" % reports[0])
    node = loaded.getNode("Old")
    check(node is not None, "no Old node")
    check(node.getParam("newInMajor2") is None, "Old is loaded with major 2")
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
