# Regression test for #1462: "Group from selection" (Ctrl+G) keeps the links between the selected nodes when a
# selected node feeds several selected nodes; only the inputs coming from outside the selection get Input nodes.
# When a selected node can't be copied into the group, Ctrl+G changes nothing (#2794), and when a node of a group
# can't be pasted out of it, expanding the group (Ctrl+Alt+G) changes nothing (#2799).
import NatronGuiTest
from natrontest import *

GROUP = "fr.inria.built-in.Group"
INPUT = "fr.inria.built-in.Input"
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
