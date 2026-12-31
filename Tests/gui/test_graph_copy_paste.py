# Node Graph (#2316, https://github.com/NatronGitHub/Natron/issues/2316): copy (Ctrl+C), paste (Ctrl+V), cut
# (Ctrl+X), duplicate (Alt+C), clone (Alt+K) and declone (Alt+Shift+K) with the keyboard, and the undo and redo
# of each: a copy keeps the values and the links between the copied nodes, but not the links to other nodes; a
# clone follows the values of its original until it is decloned, or its original deleted (an undo makes it a clone
# again). A node that can't be created (a second instance
# of a single-instance plug-in) is left out of a clone or a paste, also inside a group, without a crash (#2702), and
# only the reason that createNode() gives is shown (#2795).
import NatronGuiTest
from natrontest import *

SINGLE = "net.natron.test.SingleInstance"  # allows only one instance at a time (Tests/OfxTestPlugin)
GROUP = "fr.inria.built-in.Group"

require_plugin(GENERATOR)
require_plugin(SINGLE)


def new_nodes(known):
    names = set(n.getScriptName() for n in known)
    return [n for n in app.getChildren() if n.getScriptName() not in names]


src = app.createNode(DOT)
src.setScriptName("src")
src.setPosition(0, 0)
gen = app.createNode(GENERATOR)
gen.setPosition(200, 0)
gen.getParam("par").setValue(0.25)
out = app.createNode(DOT)
out.setScriptName("out")
out.setPosition(200, 150)
out.connectInput(0, gen)
wait_idle()

# Ctrl+C, Ctrl+V: copies of the selected nodes at the cursor, with their values and the link between them
app.setSelection([gen, out])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+C")
NatronGuiTest.penEvent("NodeGraph", "move", 600, 400, button="none")
known = app.getChildren()
NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
wait_idle()
pasted = new_nodes(known)
check(len(pasted) == 2, "Ctrl+V did not paste 2 nodes: %r" % [n.getScriptName() for n in pasted])
pgen = [n for n in pasted if n.getPluginID() == GENERATOR]
pdot = [n for n in pasted if n.getPluginID() == DOT]
check(len(pgen) == 1 and len(pdot) == 1, "pasted: %r" % [n.getPluginID() for n in pasted])
pgen, pdot = pgen[0], pdot[0]
check_close(pgen.getParam("par").getValue(), 0.25, 1e-9, "the pasted generator's value")
check(same_node(pdot.getInput(0), pgen),
      "the pasted Dot is not connected to the pasted generator: %r" % input_name(pdot, 0))
cx = sum(node_center(n)[0] for n in pasted) / 2.0
cy = sum(node_center(n)[1] for n in pasted) / 2.0
check(abs(cx - 600) < 250 and abs(cy - 400) < 250, "the nodes are not pasted at the cursor: centre (%g, %g)" % (cx, cy))
check(sorted(selected_names()) == sorted(n.getScriptName() for n in pasted),
      "the pasted nodes are not selected: %r" % selected_names())
# the undo step is named (Edit > Undo used to say just "Undo")
check(app.getUndoHistory()[-1] == "Add node(s)", "the undo step of the paste: %r" % app.getUndoHistory()[-1:])
# a copy, not a clone
gen.getParam("par").setValue(0.75)
wait_idle()
check_close(pgen.getParam("par").getValue(), 0.25, 1e-9, "the pasted generator follows the original")
gen.getParam("par").setValue(0.25)
names = [n.getScriptName() for n in pasted]
undo()
check(all(app.getNode(n) is None for n in names), "undo did not remove the pasted nodes")
redo()
check(all(app.getNode(n) is not None for n in names), "redo did not paste the nodes again")
undo()

# Ctrl+X: cuts the selection (deleted, the clipboard has it), undo restores it with its connections
app.setSelection([gen])
gen_name = gen.getScriptName()
NatronGuiTest.sendKey("NodeGraph", "Ctrl+X")
wait_idle()
check(app.getNode(gen_name) is None, "Ctrl+X did not delete the generator")
check(out.getInput(0) is None, "out is still connected after the cut")
known = app.getChildren()
NatronGuiTest.penEvent("NodeGraph", "move", -300, 400, button="none")
NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
wait_idle()
pasted = new_nodes(known)
check(len(pasted) == 1 and pasted[0].getPluginID() == GENERATOR,
      "Ctrl+V after Ctrl+X: %r" % [n.getScriptName() for n in pasted])
undo()  # the paste
undo()  # the cut
gen = app.getNode(gen_name)
check(gen is not None, "undo did not restore the cut generator")
check(same_node(out.getInput(0), gen), "undo did not reconnect out to the generator: %r" % input_name(out, 0))

# Alt+C duplicates the selection (a copy, next to it), with the links between the duplicated nodes
app.setSelection([gen, out])
known = app.getChildren()
NatronGuiTest.sendKey("NodeGraph", "Alt+C")
wait_idle()
dup = new_nodes(known)
check(len(dup) == 2, "Alt+C did not duplicate 2 nodes: %r" % [n.getScriptName() for n in dup])
dgen = [n for n in dup if n.getPluginID() == GENERATOR][0]
ddot = [n for n in dup if n.getPluginID() == DOT][0]
check(same_node(ddot.getInput(0), dgen), "the duplicated Dot is not connected to the duplicated generator")
check(app.getUndoHistory()[-1] == "Add node(s)", "the undo step of the duplicate: %r" % app.getUndoHistory()[-1:])
gen.getParam("par").setValue(0.5)
wait_idle()
check_close(dgen.getParam("par").getValue(), 0.25, 1e-9, "the duplicate follows the original")
gen.getParam("par").setValue(0.25)
undo()
check(app.getNode(dgen.getScriptName()) is None, "undo did not remove the duplicates")

# Alt+K clones: the clone follows the original's values; Alt+Shift+K declones it
app.setSelection([gen])
known = app.getChildren()
NatronGuiTest.sendKey("NodeGraph", "Alt+K")
wait_idle()
clones = new_nodes(known)
check(len(clones) == 1 and clones[0].getPluginID() == GENERATOR, "Alt+K: %r" % [n.getScriptName() for n in clones])
clone = clones[0]
check(app.getUndoHistory()[-1] == "Add node(s)", "the undo step of the clone: %r" % app.getUndoHistory()[-1:])
gen.getParam("par").setValue(0.5)
wait_idle()
check_close(clone.getParam("par").getValue(), 0.5, 1e-9, "the clone does not follow the original")
app.setSelection([clone])
NatronGuiTest.sendKey("NodeGraph", "Alt+Shift+K")
wait_idle()
gen.getParam("par").setValue(0.125)
wait_idle()
check_close(clone.getParam("par").getValue(), 0.5, 1e-9, "the decloned node still follows the original")
undo()  # the declone
gen.getParam("par").setValue(0.375)
wait_idle()
check_close(clone.getParam("par").getValue(),
            0.375, 1e-9, "undo of the declone: the clone does not follow the original")


def is_clone():
    original = clone.getCloneOf()
    return original is not None and same_node(original, gen)


# deleting the original makes the clone independent, and the undo makes it a clone again
check(is_clone(), "Alt+K, then the undo of the declone: not a clone of the original")
app.setSelection([gen])
NatronGuiTest.setDialogAnswers(["Yes"])  # Delete a node that others are linked to?
NatronGuiTest.sendKey("NodeGraph", "Backspace")
wait_idle()
NatronGuiTest.setDialogAnswers([])
check(app.getNode(gen.getScriptName()) is None, "Backspace didn't delete the original")
check(clone.getCloneOf() is None, "the original is deleted, and the clone is still its clone")
check_close(clone.getParam("par").getValue(), 0.375, 1e-9, "the value of the clone once the original is deleted")
undo()  # the deletion
check(is_clone(), "undo of the deletion of the original: the clone is independent")
gen.getParam("par").setValue(0.75)
check_close(clone.getParam("par").getValue(), 0.75, 1e-9, "undo of the deletion: the clone does not follow the original")
undo()  # the clone
check(app.getNode(clone.getScriptName()) is None, "undo did not remove the clone")

# A single-instance node can't be cloned: createNode() refuses the clone and says why, Alt+K leaves it out and
# clones the other selected nodes, in one undo step; with nothing else selected, it does nothing (#2702: it crashed)
single = app.createNode(SINGLE)
check(single is not None, "createNode(%s) failed" % SINGLE)
single.setPosition(-200, 0)
wait_idle()


def answer_refusals(n):
    """Answers the n error dialogs of createNode() that refuse a second instance of SINGLE."""
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["ok"] * n)


def check_refusals(n, what):
    log = NatronGuiTest.getDialogLog()
    NatronGuiTest.setDialogAnswers([])
    check(len(log) == n and all(d["type"] == "dialog" and "only one instance" in d["text"] for d in log),
          "%s: the dialogs %r" % (what, log))


history = app.getUndoHistory()
app.setSelection([single])
known = app.getChildren()
answer_refusals(1)
NatronGuiTest.sendKey("NodeGraph", "Alt+K")
wait_idle()
check_refusals(1, "Alt+K of a single-instance node")
check(new_nodes(known) == [], "Alt+K cloned a single-instance node: %r" % [n.getScriptName() for n in new_nodes(known)])
check(app.getUndoHistory() == history, "Alt+K that cloned nothing added an undo step: %r" % app.getUndoHistory()[-1:])

app.setSelection([single, gen])
answer_refusals(1)
NatronGuiTest.sendKey("NodeGraph", "Alt+K")
wait_idle()
check_refusals(1, "Alt+K of a single-instance node and the generator")
clones = new_nodes(known)
check(len(clones) == 1 and clones[0].getPluginID() == GENERATOR, "Alt+K: %r" % [n.getScriptName() for n in clones])
gen.getParam("par").setValue(0.625)
wait_idle()
check_close(clones[0].getParam("par").getValue(), 0.625, 1e-9, "the clone does not follow the original")
check(app.getUndoHistory()[-1] == "Add node(s)", "the undo step of the clone: %r" % app.getUndoHistory()[-1:])
undo()
check(app.getNode(clones[0].getScriptName()) is None, "undo did not remove the clone")

# Ctrl+V of a single-instance node: only createNode()'s refusal is shown, not "plugins are missing" (#2795); with
# another node, that one is pasted, in one undo step
for selection in ([single], [single, gen]):
    app.setSelection(selection)
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+C")
    known = app.getChildren()
    history = app.getUndoHistory()
    answer_refusals(1)
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
    wait_idle()
    what = "Ctrl+V of %r" % [n.getScriptName() for n in selection]
    check_refusals(1, what)
    pasted = new_nodes(known)
    check([n.getPluginID() for n in pasted] == [GENERATOR] * (len(selection) - 1), "%s: %r" % (what, [n.getScriptName() for n in pasted]))
    if pasted:
        check(app.getUndoHistory()[-1] == "Add node(s)", "%s: the undo step: %r" % (what, app.getUndoHistory()[-1:]))
        undo()
        check(app.getNode(pasted[0].getScriptName()) is None, "%s: undo did not remove the pasted node" % what)
    else:
        check(app.getUndoHistory() == history, "%s: an undo step: %r" % (what, app.getUndoHistory()[-1:]))

# The single-instance node inside a group, connected to its output: a paste or a clone of the group has the
# group's other nodes, connected as in the original (#2702: an assertion failed). Its input is left unconnected, so
# that without the fix a build without assertions fails too: the Dot, created after it, got its inputs (none).
single.destroy()
wait_until(lambda: test_plugin_counter("SingleInstance.live") == 0, 30)
grp = app.createNode(GROUP)
check(grp is not None, "createNode(Group) failed")
grp.setPosition(-400, 300)
single = app.createNode(SINGLE, -1, grp)
check(single is not None, "createNode(%s) in the group failed" % SINGLE)
grp_inputs = nodes_of(grp, "fr.inria.built-in.Input")
grp_outputs = nodes_of(grp, "fr.inria.built-in.Output")
check(len(grp_inputs) == 1 and len(grp_outputs) == 1, "the group's nodes: %r" % [n.getScriptName() for n in grp.getChildren()])
grp_outputs[0].disconnectInput(0)  # a new group's Output is connected to its Input
check(grp_outputs[0].connectInput(0, single), "the group's Output is not connected to %s" % single.getScriptName())
grp_dot = app.createNode(DOT, -1, grp)
check(grp_dot is not None and grp_dot.connectInput(0, grp_inputs[0]), "the group's Dot is not connected to its Input")
wait_idle()


def check_group_copy(copy, what):
    """copy is a copy of grp without its single-instance node, its Dot still connected to its Input."""
    check(copy.getPluginID() == GROUP, "%s: %r" % (what, copy.getPluginID()))
    check(nodes_of(copy, SINGLE) == [], "%s: has a single-instance node" % what)
    dots, inputs = nodes_of(copy, DOT), nodes_of(copy, "fr.inria.built-in.Input")
    check(len(dots) == 1 and len(inputs) == 1, "%s: %r" % (what, [n.getScriptName() for n in copy.getChildren()]))
    check(same_node(dots[0].getInput(0), inputs[0]), "%s: its Dot is connected to %r" % (what, input_name(dots[0], 0)))


for key, what in (("Ctrl+V", "the pasted group"), ("Alt+K", "the clone of the group")):
    app.setSelection([grp])
    if key == "Ctrl+V":
        NatronGuiTest.sendKey("NodeGraph", "Ctrl+C")
    known = app.getChildren()
    answer_refusals(1)
    NatronGuiTest.sendKey("NodeGraph", key)
    wait_idle()
    check_refusals(1, what)
    copies = new_nodes(known)
    check(len(copies) == 1, "%s: %r" % (what, [n.getScriptName() for n in copies]))
    check_group_copy(copies[0], what)
    check(test_plugin_counter("SingleInstance.live") == 1, "%s: %d live instances" % (what, test_plugin_counter("SingleInstance.live")))
    undo()
    check(app.getNode(copies[0].getScriptName()) is None, "%s: undo did not remove it" % what)
