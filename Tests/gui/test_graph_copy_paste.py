# Node Graph (#2316, https://github.com/NatronGitHub/Natron/issues/2316): copy (Ctrl+C), paste (Ctrl+V), cut
# (Ctrl+X), duplicate (Alt+C), clone (Alt+K) and declone (Alt+Shift+K) with the keyboard, and the undo and redo
# of each: a copy keeps the values and the links between the copied nodes, but not the links to other nodes; a
# clone follows the values of its original until it is decloned.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)


def input_name(node, i):
    inp = node.getInput(i)
    return None if inp is None else inp.getScriptName()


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
undo()  # the clone
check(app.getNode(clone.getScriptName()) is None, "undo did not remove the clone")
