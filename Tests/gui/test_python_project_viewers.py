# The Viewers of a project saved as Python (#2241, https://github.com/NatronGitHub/Natron/issues/2241): the GUI
# creates them, with their names, inputs and positions; the Group.setViewerWithoutGui() lines that the script has
# for NatronRenderer, which keeps the Viewers without creating them, are not run. Tests/gui/run_project_python_test.py
# tests the same project in NatronRenderer. Natron saves the Viewer of Tests/data/ProjectGuiData.ntp as Python as
# Tests/data/ProjectGuiData.py has it, which NatronRenderer writes too (Tests/gui/run_project_gui_data_test.py).
import os
import shutil
import tempfile

from natrontest import *

import natronprojectpython
import natronrunner

tmpdir = tempfile.mkdtemp(prefix="natron-test-2241-")
try:
    project = os.path.join(tmpdir, "viewers.py")
    with open(project, "w", encoding="utf-8") as f:
        f.write(natronprojectpython.VIEWERS)
    loaded = app.loadProject(project)
    wait_idle()
    check(loaded is not None and not loaded.projectLoadedWithErrors(), "%s was not loaded" % project)
    for name, index, input_name, position in (("Viewer1", 0, "Dot1", [10., 20.]),
                                              ("Group1.InnerViewer", 1, "Dot2", [30., 40.])):
        viewer = loaded.getNode(name)
        check(viewer is not None and viewer.getPluginID() == "fr.inria.built-in.Viewer", "no Viewer %s" % name)
        node = viewer.getInput(index)
        check(node is not None and node.getScriptName() == input_name,
              "the input %d of %s is %r, expected %s" % (index, name, node.getScriptName() if node else None, input_name))
        check(list(viewer.getPosition()) == position,
              "%s is at %r, expected %r" % (name, viewer.getPosition(), position))
    # with a GUI, the Viewers are nodes: the group keeps none
    check(not loaded.setViewerWithoutGui("Viewer1", {0: "Dot1"}), "setViewerWithoutGui() found a Viewer with a GUI")
    check(not loaded.setViewerWithoutGui("Viewer1", {0: "Dot1"}, 1, 2),
          "setViewerWithoutGui(x, y) found a Viewer with a GUI")

    # (in a new window: the project has nodes)
    gui_project = loaded.loadProject(natronrunner.GUI_TEST_PROJECT)
    wait_idle()
    check(gui_project is not None, "%s was not loaded" % natronrunner.GUI_TEST_PROJECT)
    saved = os.path.join(tmpdir, "guidata.py")
    check(gui_project.saveProjectAsPython(saved), "saveProjectAsPython(%s) failed" % saved)
    lines = natronrunner.viewer_lines(saved)
    expected = natronrunner.viewer_lines(natronrunner.GUI_TEST_PYTHON_PROJECT)
    check(lines == expected, "the Viewer lines are %r, expected %r" % (lines, expected))
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
