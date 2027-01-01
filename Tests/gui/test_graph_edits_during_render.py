# An edit of the Node Graph while a node is being rendered sees the connections that the user has just made or removed,
# which the graph shows and which the render takes once it ends (Node::dequeueActions()). Group from selection, Expand
# Group, Extract, and the creation of a node after the selected one read the connections of the render: a node just
# connected to the node that leaves the graph still read it, and a node just disconnected was connected again.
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

# a Viewer, which has a node on one of its inputs only: the inputs that count are those of the graph
viewer = viewer_node(app)
viewer.setPosition(2000, 600)
va, vb = dot("ViewA", 1900, 0), dot("ViewB", 2100, 0)


def view(first, second):
    """Connects first and second (or None) to the first two inputs of the Viewer."""
    for i in range(2):
        viewer.disconnectInput(i)
    for i, node in enumerate((first, second)):
        check(node is None or viewer.connectInput(i, node), "couldn't connect the Viewer")
    wait_idle()


def check_viewer(first, second, what):
    got = (input_name(viewer, 0), input_name(viewer, 1))
    check(got == (first, second), "%s: the Viewer reads %r" % (what, got))


view(va, None)
held([viewer], lambda: (viewer.disconnectInput(0), viewer.connectInput(0, va)))
check_viewer("ViewA", None, "a node disconnected and connected again")
view(va, None)
held([viewer], lambda: (viewer.disconnectInput(0), viewer.connectInput(0, vb), viewer.connectInput(1, va)))
check_viewer("ViewB", "ViewA", "a node replaced, then connected to another input")


def select_only(node):
    app.clearSelection()
    app.selectNode(node, True)


def show(*nodes):
    """Frames nodes in the Node Graph, and leaves them selected."""
    app.clearSelection()
    for node in nodes:
        app.selectNode(node, False)
    wait_idle()
    NatronGuiTest.sendKey("NodeGraph", "F")
    wait_idle()


# the deletion of the node just connected again, and its undo, both during the render
view(va, None)
select_only(va)
wait_idle()
held([viewer], lambda: (viewer.disconnectInput(0), viewer.connectInput(0, vb), viewer.disconnectInput(0),
                        viewer.connectInput(0, va), NatronGuiTest.sendKey("NodeGraph", "Delete"),
                        NatronGuiTest.sendKey("NodeGraph", "Ctrl+Z")))
check_viewer("ViewA", None, "a deletion and its undo during the render")

# the key 2 connects the selected node, just connected to the first input, to the second one
view(None, vb)
select_only(va)
wait_idle()
held([viewer], lambda: (viewer.connectInput(0, va), NatronGuiTest.sendKey("NodeGraph", "2")))
check_viewer(None, "ViewA", "a node connected to one input, then to another")

# a node created above the Viewer: its first input, just disconnected, is free
view(va, None)
before = set(n.getScriptName() for n in app.getChildren())
click("NodeGraph", *node_center(viewer))
check(selected_names() == [viewer.getScriptName()], "the click selected %r" % selected_names())
open_tab_dialog()
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "D, O, T")
wait_idle()
held([viewer], lambda: (viewer.disconnectInput(0), NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Return")))
created = [n.getScriptName() for n in app.getChildren() if n.getScriptName() not in before]
check(len(created) == 1, "created %r" % created)
check_viewer(created[0], None, "a node created above the Viewer")

# a node dropped on an arrow (Ctrl+drag) keeps the input that it was just given, after the undo too
src, mid, new, gone = make_dots(2400)
other = dot("Other2400", 2250, 0)
show(src, mid, new, gone, other)  # a node is dropped only on the arrows in view
app.clearSelection()
wait_idle()
(x1, y1), (x2, y2) = node_center(mid), node_center(gone)
held([new], lambda: (new.connectInput(0, other),
                     NatronGuiTest.drag("NodeGraph", *node_center(new), (x1 + x2) / 2.0, (y1 + y2) / 2.0, steps=20,
                                        modifiers="Ctrl")))
check_inputs([(gone, new.getScriptName()), (new, other.getScriptName())], "a node dropped on an arrow during a render")
undo()
check_inputs([(gone, mid.getScriptName()), (new, other.getScriptName())], "the undo of the drop")

# Expand Group (Ctrl+Alt+G), with changes around the Group and in it: the Group reads Other instead of Src; in it, the
# input goes through Extra and Tail to the output, instead of Mid
src, mid, new, gone = make_dots(1600)
other = dot("Other1600", 1500, 0)
known = set(g.getScriptName() for g in nodes_of(app, GROUP))
app.clearSelection()
app.selectNode(mid, True)
wait_idle()
NatronGuiTest.sendKey("NodeGraph", "Ctrl+G")
wait_idle()
group = [g for g in nodes_of(app, GROUP) if g.getScriptName() not in known][0]
inner_mid = nodes_of(group, DOT)[0]
inner_input = nodes_of(group, "fr.inria.built-in.Input")[0]
inner_output = nodes_of(group, "fr.inria.built-in.Output")[0]
extra, tail = [app.createNode(DOT, -1, group) for _ in range(2)]
for node, name in ((inner_mid, "InnerMid"), (extra, "InnerExtra"), (tail, "InnerTail")):
    check(node.setScriptName(name), "couldn't rename %s" % name)
check(tail.connectInput(0, inner_mid), "couldn't connect InnerTail")
check_inputs([(group, src.getScriptName()), (gone, group.getScriptName()), (inner_mid, inner_input.getScriptName()),
              (inner_output, "InnerMid")], "the Group to expand")
app.clearSelection()
app.selectNode(group, True)
wait_idle()


def edit_and_expand():
    reconnect(group, new, gone)
    for node, new_input in ((group, other), (inner_mid, None), (extra, inner_input), (tail, extra),
                            (inner_output, tail)):
        node.disconnectInput(0)
        check(new_input is None or node.connectInput(0, new_input), "couldn't connect %s" % node.getScriptName())
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+Alt+G")


before = set(n.getScriptName() for n in app.getChildren())
group_name = group.getScriptName()
held([new, gone, group] + ["%s.%s" % (group_name, node.getScriptName()) for node in (inner_mid, extra, tail, inner_output)],
     edit_and_expand)
expanded = dict((n.getScriptName(), n) for n in app.getChildren() if n.getScriptName() not in before)
check(sorted(expanded) == ["InnerExtra", "InnerMid", "InnerTail"], "Expand Group made %r" % sorted(expanded))
after_expand = [(expanded["InnerExtra"], other.getScriptName()), (expanded["InnerTail"], "InnerExtra"),
                (expanded["InnerMid"], None), (new, "InnerTail"), (gone, None)]
check_inputs(after_expand, "Expand Group during a render")
undo()
check_inputs([(group, other.getScriptName()), (new, group_name), (gone, None)], "the undo of Expand Group")
redo()
check_inputs(after_expand, "the redo of Expand Group")

# a Dot added on an arrow that was just made: Ctrl shows the points where a click adds it
src, mid, new, gone = make_dots(2800)
show(src, mid, new, gone)
app.clearSelection()
before = set(n.getScriptName() for n in app.getChildren())


def click_bend_point():
    check(new.connectInput(0, mid), "couldn't connect New2800")
    QtCore, QtGui, QtWidgets = qt_modules()
    graph = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph" and w.isVisible())[0]
    QtWidgets.QApplication.sendEvent(graph, QtGui.QKeyEvent(QtCore.QEvent.KeyPress, QtCore.Qt.Key_Control,
                                                            QtCore.Qt.ControlModifier))
    x, y = edge_point(new, 0, 0.5)
    NatronGuiTest.penEvent("NodeGraph", "press", x, y, modifiers="Ctrl")
    NatronGuiTest.penEvent("NodeGraph", "release", x, y, modifiers="Ctrl")


held([new], click_bend_point)
created = [n for n in app.getChildren() if n.getScriptName() not in before]
check(len(created) == 1, "a click on an arrow made during a render added %r" % [n.getScriptName() for n in created])
check_inputs([(created[0], mid.getScriptName()), (new, created[0].getScriptName())], "a Dot added on an arrow")
undo()
check_inputs([(new, mid.getScriptName())], "the undo of the Dot added on an arrow")

check_no_traceback("editing the graph during a render")
print("PASS")
