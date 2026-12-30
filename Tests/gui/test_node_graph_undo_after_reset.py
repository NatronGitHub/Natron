# Regression test: after a project reset (New Project, Close Project, opening a project in the same window), Edit >
# Undo and Redo of the Node Graph were missing from the Edit menu until another panel's undo stack became active.
# The reset took the undo and redo actions out of the menu, but the Node Graph's stack stayed the active one of the
# window's undo group, so making it active again (the mouse over the graph, an edit pushed there) changed nothing and
# put no action back: Ctrl+Z in the graph of the new project undid nothing. A node deleted with Delete in the graph,
# before and after app.resetProject(), is given back by Ctrl+Z.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)


def delete_and_undo(what):
    node = app.createNode(GENERATOR)
    name = node.getScriptName()
    app.clearSelection()
    app.selectNode(node, True)
    # the mouse over the node graph (which makes its undo stack the active one), then Delete there
    for x in (100, 110):
        NatronGuiTest.penEvent("NodeGraph", "move", x, 100, "none")
        wait_idle()
    NatronGuiTest.sendKey("NodeGraph", "Delete")
    wait_idle()
    check(app.getNode(name) is None, "Delete in the node graph did not delete the node (%s)" % what)
    undo("NodeGraph")
    check(app.getNode(name) is not None, "Ctrl+Z in the node graph did not give the deleted node back (%s)" % what)


delete_and_undo("before the reset")
NatronGuiTest.setDialogAnswers(["discard"])  # "Save changes?"
check(app.resetProject(), "resetProject() failed")
wait_idle()
delete_and_undo("after the reset")
