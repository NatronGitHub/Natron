# Regression test for #1462: "Group from selection" (Ctrl+G) keeps the links between the selected nodes when a
# selected node feeds several selected nodes; only the inputs coming from outside the selection get Input nodes.
# When a selected node can't be copied into the group, Ctrl+G changes nothing (#2794), and when a node of a group
# can't be pasted out of it, expanding the group (Ctrl+Alt+G) changes nothing (#2799). Expanding a group connects
# the links as they are drawn: a new group (its Output connected to its Input), a group fed by a group, and a group
# inside a group, fed by that group's Input, and two groups expanded together, one feeding the other (#2816).
import NatronGuiTest
from natrontest import *

GROUP = "fr.inria.built-in.Group"
INPUT = "fr.inria.built-in.Input"
OUTPUT = "fr.inria.built-in.Output"
ACTION_STATUS = "net.natron.test.ActionStatus"  # its actions return the status a test chose (Tests/OfxTestPlugin)
kOfxStatFailed = 1

require_plugin(ACTION_STATUS)


# src -> A -> B -> out_b, and A -> C -> out_c; A, B and C are selected
src = dot("src", 0, 0)
a = dot("A", 0, 100)
b = dot("B", -100, 200)
c = dot("C", 100, 200)
out_b = dot("out_b", -100, 300)
out_c = dot("out_c", 100, 300)
a.connectInput(0, src)
b.connectInput(0, a)
c.connectInput(0, a)
out_b.connectInput(0, b)
out_c.connectInput(0, c)
wait_idle()

app.setSelection([a, b, c])  # selectNode(n, True) would clear the previous selection
NatronGuiTest.sendKey("NodeGraph", "Ctrl+G")
wait_idle()


def check_grouped(when):
    groups = nodes_of(app, GROUP)
    check(len(groups) == 1, "%s: one group: %r" % (when, [g.getScriptName() for g in groups]))
    group = groups[0]
    names = sorted(n.getScriptName() for n in group.getChildren())
    for name in ("A", "B", "C"):
        check(group.getNode(name) is not None, "%s: no %s in the group: %r" % (when, name, names))
    for name in ("B", "C"):
        inp = input_name(group.getNode(name), 0)
        check(inp == "A", "%s: %s's input in the group: %r" % (when, name, inp))
    inputs = nodes_of(group, INPUT)
    check(len(inputs) == 1, "%s: one Input node (for A's input), got %r" % (when, [n.getScriptName() for n in inputs]))
    check(input_name(group.getNode("A"), 0) == inputs[0].getScriptName(), "%s: A's input in the group: %r" % (when, input_name(group.getNode("A"), 0)))
    check(input_name(group, 0) == "src", "%s: the group's input: %r" % (when, input_name(group, 0)))
    check(all(app.getNode(n) is None for n in ("A", "B", "C")), "%s: the selected nodes are deleted" % when)


def check_ungrouped(when):
    check(len(nodes_of(app, GROUP)) == 0, "%s: the group is deleted" % when)
    for name in ("B", "C"):
        inp = input_name(app.getNode(name), 0)
        check(inp == "A", "%s: %s's input: %r" % (when, name, inp))
    check(input_name(app.getNode("A"), 0) == "src", "%s: A's input: %r" % (when, input_name(app.getNode("A"), 0)))
    check(input_name(out_b, 0) == "B" and input_name(out_c, 0) == "C", "%s: the outputs are connected to B and C" % when)


check_grouped("Group from selection")
app.undo()
wait_idle()
check_ungrouped("undo")
app.redo()
wait_idle()
check_grouped("redo")
app.undo()
wait_idle()
check_ungrouped("undo after redo")

# #2794: the copy of a selected node fails (its create-instance action fails): Ctrl+G makes no group, leaves the
# selected nodes where they were, connected as before, and adds no undo step
fail_src = dot("fail_src", 400, 0)
failing = app.createNode(ACTION_STATUS)
check(failing is not None, "createNode(%s) failed" % ACTION_STATUS)
failing.setPosition(400, 100)
failing.connectInput(0, fail_src)
fail_out = dot("fail_out", 400, 200)
fail_out.connectInput(0, failing)
wait_idle()
names_before = sorted(n.getScriptName() for n in app.getChildren())
groups_before = len(nodes_of(app, GROUP))
# the steps done before (a push drops the steps that were undone, even of a command that QUndoStack deletes)
done = app.getUndoHistory()[:app.getUndoIndex()]
app.setSelection([failing, fail_out])
set_test_plugin_counter("ActionStatus.status.createInstance", kOfxStatFailed)
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["ok"])
try:
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+G")
    wait_idle()
finally:
    set_test_plugin_counter("ActionStatus.status.createInstance", 0)
    NatronGuiTest.setDialogAnswers([])
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["type"] == "dialog", "Ctrl+G with a failed copy: the dialogs %r" % log)
check(len(nodes_of(app, GROUP)) == groups_before, "Ctrl+G with a failed copy made a group")
names = sorted(n.getScriptName() for n in app.getChildren())
check(names == names_before, "Ctrl+G with a failed copy: the nodes %r, before %r" % (names, names_before))
check(input_name(failing, 0) == "fail_src" and input_name(fail_out, 0) == failing.getScriptName(),
      "Ctrl+G with a failed copy: the connections %r, %r" % (input_name(failing, 0), input_name(fail_out, 0)))
check(app.getUndoHistory()[:app.getUndoIndex()] == done and app.getUndoIndex() == len(done),
      "Ctrl+G with a failed copy added an undo step: %r" % app.getUndoHistory()[:app.getUndoIndex()])

# #2799: expanding a group (Ctrl+Alt+G) whose node can't be pasted out of it (its create-instance action fails)
# leaves the group and the graph as they are, and adds no undo step
groups_before = set(g.getScriptName() for g in nodes_of(app, GROUP))
app.setSelection([failing, fail_out])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+G")
wait_idle()
new_groups = [g for g in nodes_of(app, GROUP) if g.getScriptName() not in groups_before]
check(len(new_groups) == 1, "Ctrl+G did not make a group of the ActionStatus node: %r" % [g.getScriptName() for g in new_groups])
grp = new_groups[0]
inner = sorted(n.getScriptName() for n in grp.getChildren())
names_before = sorted(n.getScriptName() for n in app.getChildren())
done = app.getUndoHistory()[:app.getUndoIndex()]
app.setSelection([grp])
set_test_plugin_counter("ActionStatus.status.createInstance", kOfxStatFailed)
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["ok"])
try:
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+Alt+G")
    wait_idle()
finally:
    set_test_plugin_counter("ActionStatus.status.createInstance", 0)
    NatronGuiTest.setDialogAnswers([])
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["type"] == "dialog", "Ctrl+Alt+G with a failed paste: the dialogs %r" % log)
names = sorted(n.getScriptName() for n in app.getChildren())
check(names == names_before, "Ctrl+Alt+G with a failed paste: the nodes %r, before %r" % (names, names_before))
check(sorted(n.getScriptName() for n in grp.getChildren()) == inner, "Ctrl+Alt+G with a failed paste changed the group")
check(input_name(grp, 0) == "fail_src", "Ctrl+Alt+G with a failed paste: the group's input %r" % input_name(grp, 0))
check(app.getUndoHistory()[:app.getUndoIndex()] == done and app.getUndoIndex() == len(done),
      "Ctrl+Alt+G with a failed paste added an undo step: %r" % app.getUndoHistory()[:app.getUndoIndex()])

# #2799 with two groups, the one that can be expanded selected first: the nodes pasted out of it are removed too
ok_grp = app.createNode(GROUP)
check(ok_grp is not None, "createNode(Group) failed")
ok_grp.setPosition(600, 100)
ok_dot = app.createNode(DOT, -1, ok_grp)
check(ok_dot is not None, "createNode(Dot) in the group failed")
ok_dot.setScriptName("ok_dot")
wait_idle()
ok_inner = sorted(n.getScriptName() for n in ok_grp.getChildren())
names_before = sorted(n.getScriptName() for n in app.getChildren())
done = app.getUndoHistory()[:app.getUndoIndex()]
app.setSelection([ok_grp, grp])
set_test_plugin_counter("ActionStatus.status.createInstance", kOfxStatFailed)
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["ok"])
try:
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+Alt+G")
    wait_idle()
finally:
    set_test_plugin_counter("ActionStatus.status.createInstance", 0)
    NatronGuiTest.setDialogAnswers([])
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["type"] == "dialog", "Ctrl+Alt+G of two groups with a failed paste: the dialogs %r" % log)
names = sorted(n.getScriptName() for n in app.getChildren())
check(names == names_before, "Ctrl+Alt+G of two groups with a failed paste: the nodes %r, before %r" % (names, names_before))
check(sorted(n.getScriptName() for n in ok_grp.getChildren()) == ok_inner and
      sorted(n.getScriptName() for n in grp.getChildren()) == inner, "Ctrl+Alt+G of two groups with a failed paste changed a group")
check(app.getUndoHistory()[:app.getUndoIndex()] == done and app.getUndoIndex() == len(done),
      "Ctrl+Alt+G of two groups with a failed paste added an undo step: %r" % app.getUndoHistory()[:app.getUndoIndex()])

# #2816: expanding a group whose Output is connected to its Input, as in a new group, connects the group's outputs
# to the node connected to the group's input (an assertion failed in Debug builds; in Release the group was not
# expanded, and an undo step that does nothing was added)
pass_src = dot("pass_src", 800, 0)
pass_grp = app.createNode(GROUP)
check(pass_grp is not None, "createNode(Group) failed")
pass_grp.setPosition(800, 100)
pass_out = dot("pass_out", 800, 200)
check(pass_grp.connectInput(0, pass_src) and pass_out.connectInput(0, pass_grp), "the group without nodes is not connected")
wait_idle()
pass_name = pass_grp.getScriptName()
pass_outputs = nodes_of(pass_grp, OUTPUT)
check(len(pass_outputs) == 1 and input_name(pass_outputs[0], 0) in [n.getScriptName() for n in nodes_of(pass_grp, INPUT)],
      "a new group's Output is not connected to its Input: %r" % [n.getScriptName() for n in pass_grp.getChildren()])
done = app.getUndoHistory()[:app.getUndoIndex()]
app.setSelection([pass_grp])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+Alt+G")
wait_idle()
check(pass_name not in [g.getScriptName() for g in nodes_of(app, GROUP)], "Ctrl+Alt+G did not expand the group without nodes")
check(input_name(pass_out, 0) == "pass_src", "the expanded group without nodes: pass_out's input %r" % input_name(pass_out, 0))
check(app.getUndoIndex() == len(done) + 1, "Ctrl+Alt+G of the group without nodes: the undo steps %r" % app.getUndoHistory())
undo()
check(pass_name in [g.getScriptName() for g in nodes_of(app, GROUP)], "undo did not restore the group without nodes")
check(input_name(pass_out, 0) == pass_name and input_name(pass_grp, 0) == "pass_src",
      "undo of the expansion of the group without nodes: the inputs %r, %r" % (input_name(pass_out, 0), input_name(pass_grp, 0)))
redo()
check(pass_name not in [g.getScriptName() for g in nodes_of(app, GROUP)], "redo did not expand the group without nodes")
check(input_name(pass_out, 0) == "pass_src", "redo of the expansion of the group without nodes: pass_out's input %r" % input_name(pass_out, 0))


def inner_dot(group, name):
    """A Dot named name in group, between its Input and its Output."""
    d = app.createNode(DOT, -1, group)
    check(d is not None, "createNode(Dot) in %s failed" % group.getScriptName())
    d.setScriptName(name)
    output = nodes_of(group, OUTPUT)[0]
    output.disconnectInput(0)  # a new group's Output is connected to its Input
    check(d.connectInput(0, nodes_of(group, INPUT)[0]) and output.connectInput(0, d),
          "%s: the Dot is not between the Input and the Output" % group.getScriptName())
    return d


def group_graph_target(group):
    """A target name for NatronGuiTest events to the node graph of group (a group of the project).

    The graph and the settings panel of group are both named after it: the graph gets a name of its own.
    """
    graphs = [w for w in all_widgets()
              if w.objectName() == group.getScriptName() and w.metaObject().className().endswith("NodeGraph")]
    check(len(graphs) == 1, "the node graphs of %s: %r" % (group.getScriptName(), graphs))
    name = group.getScriptName() + "_graph_for_test"
    graphs[0].setObjectName(name)
    return name


# #2816: expanding a group fed by another group connects the expanded nodes to that group, not to the node inside it
feed = app.createNode(GROUP)
check(feed is not None, "createNode(Group) failed")
feed.setPosition(1000, 0)
inner_dot(feed, "feed_dot")
fed = app.createNode(GROUP)
check(fed is not None, "createNode(Group) failed")
fed.setPosition(1000, 150)
inner_dot(fed, "fed_dot")
fed_out = dot("fed_out", 1000, 300)
check(fed.connectInput(0, feed) and fed_out.connectInput(0, fed), "the group fed by a group is not connected")
wait_idle()
app.setSelection([fed])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+Alt+G")
wait_idle()
fed_dot = app.getNode("fed_dot")
check(fed_dot is not None, "Ctrl+Alt+G of the group fed by a group: no fed_dot in the project: %r"
      % [n.getScriptName() for n in app.getChildren()])
check(input_name(fed_dot, 0) == feed.getScriptName(),
      "Ctrl+Alt+G of the group fed by a group: fed_dot's input %r" % input_name(fed_dot, 0))
check(input_name(fed_out, 0) == "fed_dot", "Ctrl+Alt+G of the group fed by a group: fed_out's input %r" % input_name(fed_out, 0))

# #2816: expanding a new group inside a group, fed by that group's Input, connects the enclosing group's Output to
# its Input (the link went to the node connected to the enclosing group, in the project's graph, or was lost)
outer_src = dot("outer_src", 1200, 0)
outer = app.createNode(GROUP)
check(outer is not None, "createNode(Group) failed")
# a name of its own: the graph of a group expanded above, kept for undo, may have outer's default name
check(outer.setScriptName("outer_grp"), "outer.setScriptName failed")
outer.setPosition(1200, 150)
check(outer.connectInput(0, outer_src), "the enclosing group is not connected")
outer_in, outer_out = nodes_of(outer, INPUT)[0], nodes_of(outer, OUTPUT)[0]
nested = app.createNode(GROUP, -1, outer)
check(nested is not None and len(nodes_of(nested, INPUT)) == 1, "createNode(Group) in a group failed")
outer_out.disconnectInput(0)  # a new group's Output is connected to its Input
check(nested.connectInput(0, outer_in) and outer_out.connectInput(0, nested), "the group in a group is not connected")
wait_idle()
nested_name = nested.getScriptName()
app.setSelection([nested])
NatronGuiTest.sendKey(group_graph_target(outer), "Ctrl+Alt+G")
wait_idle()
check(nested_name not in [g.getScriptName() for g in nodes_of(outer, GROUP)], "Ctrl+Alt+G did not expand the group in a group")
check(input_name(outer_out, 0) == outer_in.getScriptName(),
      "Ctrl+Alt+G of the group in a group: the Output's input %r" % input_name(outer_out, 0))

# #2816: expanding two groups together, one feeding the other, in either selection order, connects the nodes pasted
# out of the downstream group to the ones pasted out of the upstream group (they were connected to the upstream
# group, which the expansion deactivates); undo restores both groups and the link between them
for k, order in enumerate(("feed first", "fed first")):
    p = "chain%d_" % k  # names of their own for each order: an undone expansion keeps the nodes it pasted
    x = 1400 + 200 * k
    c_src = dot(p + "src", x, 0)
    c_feed = app.createNode(GROUP)
    check(c_feed is not None and c_feed.setScriptName(p + "feed"), "createNode(Group) or setScriptName failed")
    c_feed.setPosition(x, 100)
    inner_dot(c_feed, p + "feed_dot")
    c_fed = app.createNode(GROUP)
    check(c_fed is not None and c_fed.setScriptName(p + "fed"), "createNode(Group) or setScriptName failed")
    c_fed.setPosition(x, 250)
    inner_dot(c_fed, p + "fed_dot")
    c_out = dot(p + "out", x, 400)
    check(c_feed.connectInput(0, c_src) and c_fed.connectInput(0, c_feed) and c_out.connectInput(0, c_fed),
          "%s: the two groups are not connected" % order)
    wait_idle()
    done = app.getUndoHistory()[:app.getUndoIndex()]
    app.setSelection([c_feed, c_fed] if order == "feed first" else [c_fed, c_feed])
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+Alt+G")
    wait_idle()

    def check_expanded(when):
        groups = [g.getScriptName() for g in nodes_of(app, GROUP)]
        check(p + "feed" not in groups and p + "fed" not in groups, "%s, %s: the groups %r" % (when, order, groups))
        feed_dot, fed_dot = app.getNode(p + "feed_dot"), app.getNode(p + "fed_dot")
        check(feed_dot is not None and fed_dot is not None,
              "%s, %s: the nodes %r" % (when, order, [n.getScriptName() for n in app.getChildren()]))
        check(input_name(feed_dot, 0) == p + "src", "%s, %s: feed_dot's input %r" % (when, order, input_name(feed_dot, 0)))
        check(input_name(fed_dot, 0) == p + "feed_dot", "%s, %s: fed_dot's input %r" % (when, order, input_name(fed_dot, 0)))
        check(input_name(c_out, 0) == p + "fed_dot", "%s, %s: the output's input %r" % (when, order, input_name(c_out, 0)))

    check_expanded("Ctrl+Alt+G of two connected groups")
    check(app.getUndoIndex() == len(done) + 1,
          "Ctrl+Alt+G of two connected groups, %s: the undo steps %r" % (order, app.getUndoHistory()))
    undo()
    groups = [g.getScriptName() for g in nodes_of(app, GROUP)]
    check(p + "feed" in groups and p + "fed" in groups, "undo of two connected groups, %s: the groups %r" % (order, groups))
    check(input_name(c_feed, 0) == p + "src" and input_name(c_fed, 0) == p + "feed" and input_name(c_out, 0) == p + "fed",
          "undo of two connected groups, %s: the inputs %r, %r, %r"
          % (order, input_name(c_feed, 0), input_name(c_fed, 0), input_name(c_out, 0)))
    redo()
    check_expanded("redo of two connected groups")
