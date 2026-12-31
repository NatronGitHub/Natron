# The GUI commands that upgrade nodes to the latest installed versions of their plug-ins or PyPlugs (#2994): Edit >
# Upgrade to Latest Version in the right-click menu of the Node Graph, for the selected nodes
# (GuiAppInstance::upgradeNodes()), and the "Upgrade All Nodes" button of the report of a project load
# (GuiAppInstance::upgradeAllNodesFromLoadReport()). Each is one step of the undo stack of the Node Graph, whose undo
# puts the old nodes back (UpgradeNodesCommand, NodeUpgradeUndo), and each shows its report. The upgrade itself, and
# its undo, are checked by Tests/NodeUpgrade_Test.cpp and Tests/PyPlugUpgrade_Test.cpp; the report of the load by
# test_newer_majors_report.py.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

MAJORS = "net.natron.test.Majors"  # majors 1 and 2 (Tests/OfxTestPlugin/NatronTestPluginMajors.cpp)
NOT_OFFERED = "net.natron.test.MajorsNotOffered"  # majors 1 and 2, where 2 is never offered: no upgrade
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText
MENU_ITEM = "Upgrade to Latest Version"
REPORT_TITLE = "Upgrade to Latest Version"  # GuiAppInstance.cpp, nodeUpgradeReportTitle()

require_plugin(MAJORS)


def upgrade_reports():
    """The texts of the upgrade reports in the Qt messages since the last clearMessageLog() (without their title)."""
    return [m[len(REPORT_TITLE) + 1:] for m in NatronGuiTest.getMessageLog() if m.startswith(REPORT_TITLE + "\n")]


def source_input(node):
    """The number of the Source input of node, which both majors have."""
    found = [i for i in range(node.getMaxInputCount()) if node.getInputLabel(i) == "Source"]
    check(len(found) == 1, "Source inputs of %s: %r" % (node.getScriptName(), found))
    return found[0]


def graph_state(current, names):
    """For each node of names: its major, its Source and the value of its parameter shared; and the Source of Down.

    The node of each name is also its Python variable (app.Old), which the undo and the redo give to the node in the
    graph.
    """
    state = []
    for name in names:
        node = current.getNode(name)
        variable = getattr(current, name, None)
        check(variable is not None and variable.getPluginMajorVersion() == node.getPluginMajorVersion(),
              "the Python variable %s is not the node %s of major %d" % (name, name, node.getPluginMajorVersion()))
        source = node.getInput("Source")
        state.append((name, node.getPluginMajorVersion(), source.getScriptName() if source else None,
                      node.getParam("shared").getValue()))
    down = current.getNode("Down").getInput("Source")
    state.append(("Down", down.getScriptName() if down else None, down.getPluginMajorVersion() if down else None))
    return state


def upgrade_old(wait=True):
    """Edit > Upgrade to Latest Version on Old, whose report is then closed (with wait)."""
    app.clearSelection()
    app.selectNode(app.getNode("Old"), True)
    x, y = node_center(app.getNode("Old"))
    NatronGuiTest.setDialogAnswers([MENU_ITEM])
    for event, button in (("move", "none"), ("press", "right"), ("release", "right")):
        NatronGuiTest.penEvent("NodeGraph", event, x, y, button=button)  # the menu runs in the press
    NatronGuiTest.setDialogAnswers([])
    if wait:
        wait_idle()
        close_upgrade_reports()


def close_upgrade_reports():
    for report in find_widgets(lambda w: w.objectName() == "upgradeReport" and w.isVisible()):
        report.close()
    wait_idle()


tmpdir = tempfile.mkdtemp(prefix="natron-test-2994-")
try:
    src = app.createNode(MAJORS, 2)
    old = app.createNode(MAJORS, 1)
    down = app.createNode(MAJORS, 2)
    check(src is not None and old is not None and down is not None, "createNode(%s) failed" % MAJORS)
    check(src.setScriptName("Src") and old.setScriptName("Old") and down.setScriptName("Down"), "setScriptName failed")
    old.setLabel("Old")
    check(old.connectInput(source_input(old), src) and down.connectInput(source_input(down), old), "connectInput failed")
    old.getParam("shared").setValue(3.0)
    old.setPosition(0, 0)
    src.setPosition(0, -200)
    down.setPosition(0, 200)
    # a viewer shows Src, its input 2, and still does after the upgrade of Old, its input 1, the undo and the redo
    viewer = viewer_node(app)
    if viewer.getInput(0) is not None:
        viewer.disconnectInput(0)
    check(viewer.connectInput(0, old) and viewer.connectInput(1, src), "couldn't connect the viewer")
    app.getViewer("Viewer1").setAInput(1)
    wait_idle()
    check(old.getParam("newInMajor2") is None, "Old was created with major 2")

    # the menu item is disabled when no selected node has a newer version
    app.clearSelection()
    app.selectNode(src, True)
    items = graph_menu_items(*node_center(src))
    check(items.get(MENU_ITEM) is False, "%s with only Src (major 2) selected: %r" % (MENU_ITEM, items.get(MENU_ITEM)))

    # Edit > Upgrade to Latest Version, on the selected nodes: Old is upgraded, and the report names only it
    app.clearSelection()
    app.selectNode(src, True)
    app.selectNode(old, True)
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.clearMessageLog()
    before = graph_state(app, ["Old"])
    x, y = node_center(old)
    NatronGuiTest.setDialogAnswers([MENU_ITEM])
    click("NodeGraph", x, y, button="right")  # the menu runs in the press
    NatronGuiTest.setDialogAnswers([])
    log = list(NatronGuiTest.getDialogLog())
    check(len(log) == 1 and log[0]["type"] == "menu" and log[0]["answer"] == MENU_ITEM, "dialog log: %r" % log)
    after = graph_state(app, ["Old"])
    check(after == [("Old", 2, "Src", 3.0), ("Down", "Old", 2)], "after the upgrade: %r" % after)
    check(app.getViewer("Viewer1").getAInput() == 1, "after the upgrade, the viewer shows %d" % app.getViewer("Viewer1").getAInput())
    check(app.getNode("Old").getParam("newInMajor2") is not None, "Old has no parameter of major 2")
    reports = upgrade_reports()
    # (one line per node, then its details, indented)
    named = [line for line in reports[0].split("\n") if not line.startswith(" ")] if len(reports) == 1 else []
    check(len(named) == 1 and named[0].startswith("Old (") and "upgraded from version 1 to version 2" in named[0],
          "the report of the upgrade: %r" % reports)
    found = find_widgets(lambda w: w.objectName() == "upgradeReport" and w.isVisible())
    check(len(found) == 1, "upgrade report dialogs: %d" % len(found))
    edits = [w for w in found[0].findChildren(qt_modules()[2].QPlainTextEdit) if w.objectName() == "upgradeReportText"]
    check(len(edits) == 1 and edits[0].toPlainText() == reports[0], "the upgrade report dialog doesn't show the report")
    found[0].close()
    wait_idle()
    # one undo step: the undo puts major 1 back, with its connections and value, the redo major 2
    check_undo_redo(lambda: graph_state(app, ["Old"]), before, after, "Upgrade to Latest Version", "NodeGraph",
                    undo_again=True)
    check(app.getNode("Old").getParam("newInMajor2") is None, "the undo didn't put major 1 back")
    check(app.getViewer("Viewer1").getAInput() == 1, "after the undo, the viewer shows %d" % app.getViewer("Viewer1").getAInput())

    # the viewer renders the upgraded node, not the cached image of the old one: major 1 renders 0, major 2 renders 1
    app.getViewer("Viewer1").setAInput(0)
    wait_idle()
    fit_viewer()
    x, y = rod_center(app.getNode("Old"))
    check(displayed_red(x, y) == 0, "the viewer shows %r instead of major 1" % displayed_red(x, y))
    upgrade_old()
    check(displayed_red(x, y) == 255, "after the upgrade, the viewer shows %r" % displayed_red(x, y))
    undo()
    check(displayed_red(x, y) == 0, "after the undo, the viewer shows %r" % displayed_red(x, y))
    app.getViewer("Viewer1").setAInput(1)

    # an upgrade while Down and the viewer are being rendered: they take the upgraded node as their input once the render
    # ends, and Down, whose plug-in sets centre and premult when the user connects its input, keeps its values
    down = app.getNode("Down")
    down.getParam("centre").setValue(7.0)
    down.getParam("premult").setValue(False)
    wait_idle()

    def rendered(action, major, what, expected=(7.0, False)):
        """Runs action() while Down and the viewer are held as being rendered, then checks them: the major of the input
        of Down, and its centre and premult."""
        for name in ("Down", "Viewer1"):
            NatronGuiTest.holdRenderingOf(name)
        try:
            action()
        finally:
            NatronGuiTest.holdRenderingOfNewNodes(False)  # releases them
        wait_idle()
        check(down.getInput("Source").getPluginMajorVersion() == major, "%s during a render: the input of Down" % what)
        values = (down.getParam("centre").getValue(), down.getParam("premult").getValue())
        check(values == expected, "%s during a render: centre and premult of Down are %r" % (what, values))
        check(app.getViewer("Viewer1").getAInput() == 1,
              "%s during a render: the viewer shows %d" % (what, app.getViewer("Viewer1").getAInput()))

    def press_undo():
        NatronGuiTest.sendKey("NodeGraph", "Ctrl+Z")

    def press_redo():
        NatronGuiTest.sendKey("NodeGraph", redo_shortcut())

    def check_viewer_reads(major, what):
        found = viewer.getInput(0).getPluginMajorVersion()
        check(found == major, "%s during a render: input 1 of the viewer has major %d" % (what, found))

    rendered(lambda: upgrade_old(wait=False), 2, "the upgrade")
    close_upgrade_reports()
    rendered(press_undo, 1, "the undo")
    rendered(press_redo, 2, "the redo")
    undo()

    # the same with the undo, then the redo, before the render that they started in ends
    for actions, major, what in (((press_undo,), 1, "the upgrade and its undo"),
                                 ((press_undo, press_redo), 2, "the upgrade, its undo and its redo")):
        rendered(lambda: (upgrade_old(wait=False), [action() for action in actions]), major, what)
        check_viewer_reads(major, what)
        close_upgrade_reports()
    rendered(lambda: (press_undo(), press_redo()), 2, "the undo and the redo")
    check_viewer_reads(2, "the undo and the redo")
    undo()

    # an input that the user connects during a render is still told so, alone or before an upgrade during the same
    # render
    def without_input():
        down.disconnectInput(source_input(down))
        down.getParam("centre").setValue(7.0)
        down.getParam("premult").setValue(False)
        wait_idle()

    without_input()
    rendered(lambda: down.connectInput(source_input(down), app.getNode("Src")), 2, "a connection", (100.0, True))
    without_input()
    rendered(lambda: (down.connectInput(source_input(down), app.getNode("Old")), upgrade_old(wait=False)), 2,
             "a connection, then an upgrade", (100.0, True))
    close_upgrade_reports()
    undo()
    without_input()
    rendered(lambda: (down.connectInput(source_input(down), app.getNode("Old")), upgrade_old(wait=False), press_undo()),
             1, "a connection, an upgrade and its undo", (100.0, True))
    close_upgrade_reports()

    # the report of a load: "Upgrade All Nodes" upgrades both nodes of major 1, in one undo step
    second = app.createNode(MAJORS, 1)
    check(second is not None and second.setScriptName("Second"), "createNode(%s, 1) failed" % MAJORS)
    second.setPosition(300, 0)
    check(second.connectInput(source_input(second), app.getNode("Src")), "connectInput failed")
    project = os.path.join(tmpdir, "majors.ntp")
    check(app.saveProjectAs(project, TEXT), "saveProjectAs(%s) failed" % project)
    check(app.resetProject(), "resetProject() failed")
    wait_idle()
    loaded, reports = load_reports(app, project, "load")
    check(len(reports) == 1, "one report expected at the load, got %r" % reports)
    shown = load_report_dialog()
    check(shown is not None, "no report dialog")
    dialog, edit = shown
    buttons = [b for b in dialog.findChildren(qt_modules()[2].QPushButton) if b.objectName() == "loadReportUpgradeAll"]
    check(len(buttons) == 1 and buttons[0].isVisible() and buttons[0].isEnabled(),
          "the Upgrade All Nodes button of the report: %r" % [(b.isVisible(), b.isEnabled()) for b in buttons])
    names = ["Old", "Second"]
    before = graph_state(loaded, names)
    check(before == [("Old", 1, "Src", 3.0), ("Second", 1, "Src", 0.0), ("Down", "Old", 1)],
          "after the load: %r" % before)
    NatronGuiTest.clearMessageLog()
    buttons[0].click()
    wait_idle()
    after = graph_state(loaded, names)
    check(after == [("Old", 2, "Src", 3.0), ("Second", 2, "Src", 0.0), ("Down", "Old", 2)],
          "after Upgrade All Nodes: %r" % after)
    reports = upgrade_reports()
    check(len(reports) == 1 and len(reports[0].split("\n")) >= 2, "the report of Upgrade All Nodes: %r" % reports)
    text = edit.toPlainText()
    check(text.startswith(REPORT_TITLE + "\n" + reports[0]), "the report dialog doesn't show the upgrades: %r" % text)
    check("When the project was opened:" in text, "the report dialog lost the report of the load: %r" % text)
    check(not buttons[0].isEnabled(), "Upgrade All Nodes is still enabled after the upgrades")
    # (the project was opened in the window of the reset project: Edit > Undo is that of the Node Graph again)
    dialog.close()
    wait_idle()
    check_undo_redo(lambda: graph_state(loaded, names), before, after, "Upgrade All Nodes", "NodeGraph",
                    undo_again=True)

    # the report of a load whose nodes have no version to upgrade to: no Upgrade All Nodes button
    NatronGuiTest.setDialogAnswers(["discard"])  # "Save changes?"
    check(loaded.resetProject(), "resetProject() failed")
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    stuck = loaded.createNode(NOT_OFFERED, 1)
    check(stuck is not None and stuck.setScriptName("Stuck"), "createNode(%s, 1) failed" % NOT_OFFERED)
    project = os.path.join(tmpdir, "not-offered.ntp")
    check(loaded.saveProjectAs(project, TEXT), "saveProjectAs(%s) failed" % project)
    check(loaded.resetProject(), "resetProject() failed")
    wait_idle()
    loaded, reports = load_reports(loaded, project, "load of a node that can't be upgraded")
    check(len(reports) == 1 and "Stuck" in reports[0], "the report of the load: %r" % reports)
    shown = load_report_dialog()
    check(shown is not None, "no report dialog for the node that can't be upgraded")
    buttons = [b for b in shown[0].findChildren(qt_modules()[2].QPushButton) if b.objectName() == "loadReportUpgradeAll"]
    check(all(not b.isVisible() for b in buttons),
          "the Upgrade All Nodes button is shown with no node to upgrade: %r" % [b.isVisible() for b in buttons])
    shown[0].close()
    wait_idle()
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
