# An edit of the Node Graph while a node is being rendered sees the connections that the user has just made or removed,
# which the graph shows and which the render takes once it ends (Node::dequeueActions()). Group from selection, Extract,
# and the creation of a node after the selected one read the connections of the render: a node just connected to the
# node that leaves the graph still read it, and a node just disconnected was connected again.
import NatronGuiTest
from natrontest import *

GROUP = "fr.inria.built-in.Group"


def make_dots(x):
    """Four Dots: Src; Mid, which the edit changes; New, not connected; and Gone, which reads Mid."""
    src, mid, new, gone = [dot("%s%d" % (name, x), x + dx, y) for name, dx, y in
                           (("Src", 0, 0), ("Mid", 0, 200), ("New", -100, 400), ("Gone", 100, 400))]
    check(mid.connectInput(0, src) and gone.connectInput(0, mid), "connectInput failed")
    app.clearSelection()
    app.selectNode(mid, True)
    wait_idle()
    return src, mid, new, gone


def reconnect(mid, new, gone):
    """The user connects New to Mid, and disconnects Gone."""
    check(new.connectInput(0, mid), "couldn't connect %s" % new.getScriptName())
    gone.disconnectInput(0)


def check_inputs(expected, what):
    """expected: for each node, the script name of its input (or None)."""
    got = [(node.getScriptName(), input_name(node, 0)) for node, _ in expected]
    check(got == [(node.getScriptName(), name) for node, name in expected], "%s: %r" % (what, got))


# Group from selection (Ctrl+G): New reads the Group, Gone reads nothing
src, mid, new, gone = make_dots(0)
held([new, gone], lambda: (reconnect(mid, new, gone), NatronGuiTest.sendKey("NodeGraph", "Ctrl+G")))
groups = nodes_of(app, GROUP)
check(len(groups) == 1, "Ctrl+G made %d groups" % len(groups))
group = groups[0].getScriptName()
check_inputs([(groups[0], src.getScriptName()), (new, group), (gone, None)], "Group from selection during a render")
undo()
check_inputs([(mid, src.getScriptName()), (new, mid.getScriptName()), (gone, None)], "the undo of the Group")
redo()
check_inputs([(new, group), (gone, None)], "the redo of the Group")

# the inputs of the Group are those of the graph too: Mid was just connected to New, instead of Src
src, mid, new, gone = make_dots(400)
held([mid], lambda: (mid.disconnectInput(0), mid.connectInput(0, new), NatronGuiTest.sendKey("NodeGraph", "Ctrl+G")))
groups = [g for g in nodes_of(app, GROUP) if g.getScriptName() != group]
check(len(groups) == 1, "Ctrl+G made %d groups" % len(groups))
check_inputs([(groups[0], new.getScriptName()), (gone, groups[0].getScriptName())],
             "Group from selection of a node connected during a render")

# Extract (Ctrl+Shift+X): New reads the input of Mid, Gone reads nothing
src, mid, new, gone = make_dots(800)
held([new, gone], lambda: (reconnect(mid, new, gone), NatronGuiTest.sendKey("NodeGraph", "Ctrl+Shift+X")))
check_inputs([(mid, None), (new, src.getScriptName()), (gone, None)], "Extract during a render")
undo()
check_inputs([(mid, src.getScriptName()), (new, mid.getScriptName()), (gone, None)], "the undo of Extract")
redo()
check_inputs([(mid, None), (new, src.getScriptName()), (gone, None)], "the redo of Extract")

# a node created after the selected one: New reads it, Gone reads nothing
src, mid, new, gone = make_dots(1200)
before = set(n.getScriptName() for n in app.getChildren())
click("NodeGraph", *node_center(mid))  # Tab opens the dialog once the mouse is in the graph
check(selected_names() == [mid.getScriptName()], "the click selected %r" % selected_names())
open_tab_dialog()
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "D, O, T")
wait_idle()
held([new, gone], lambda: (reconnect(mid, new, gone), NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Return")))
created = [n for n in app.getChildren() if n.getScriptName() not in before]
check(len(created) == 1 and created[0].getPluginID() == DOT, "created %r" % [n.getScriptName() for n in created])
after_creation = [(created[0], mid.getScriptName()), (new, created[0].getScriptName()), (gone, None)]
check_inputs(after_creation, "a node created during a render")
undo()
check_inputs([(new, mid.getScriptName()), (gone, None)], "the undo of the creation")
redo()
check_inputs(after_creation, "the redo of the creation")

check_no_traceback("editing the graph during a render")
print("PASS")
