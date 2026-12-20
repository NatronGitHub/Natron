# Node Graph, OFX image effects 3.8: connecting an input whose pixel aspect ratio differs from the other inputs of
# a node that doesn't support it (a Merge) asks what to do. "Insert a Reformat" (the default) inserts a Reformat
# that resamples the input to the PAR of the other inputs, between the two nodes, with the connections, as one
# undo step; "Connect anyway" connects it directly; "Cancel" leaves the input as it was. The same question comes
# when an input arrow is dragged onto a node (also an input that is already connected), when an output arrow is
# dragged onto a node, when a node is dropped onto an arrow (Ctrl+drag; for its own input and for the node below) or
# next to an output arrow, and for the connections that Natron makes: a node dropped onto another one
# (Ctrl+Shift+drag), which creates a Merge, and a node created with another one selected (also a PyPlug), which
# connects it (a Tracker or a Write too).
# Needs openfx-misc (Rectangle, Merge, Reformat, NoOp), and NatronTestPassThrough (Tests/data/pyplugs); the Tracker case
# also needs openfx-misc's Transform and CornerPin, which the Tracker creates inside it.
# NatronGuiTest: timeout 240 (about 70 s on Linux under Xvfb: many drags, dialogs and node creations)
import NatronGuiTest
from natrontest import *

RECTANGLE = "net.sf.openfx.Rectangle"
MERGE = "net.sf.openfx.MergePlugin"
REFORMAT = "net.sf.openfx.Reformat"
NOOP = "net.sf.openfx.NoOpPlugin"
PYPLUG = "fr.natron.test.PassThrough"
for p in (RECTANGLE, MERGE, REFORMAT, NOOP, PYPLUG):
    require_plugin(p)

QtCore, QtGui, QtWidgets = qt_modules()


def anamorphic_reformat(x, y, source):
    """A Reformat of source to PAR 2 (the box keeps its displayed size), at (x, y); source may be None."""
    node = app.createNode(REFORMAT)
    node.setPosition(x, y)
    set_option(node, "reformatType", "box")
    set_option(node, "resize", "distort")
    fmt = rect.getOutputFormat()
    node.getParam("boxSize").set((fmt.x2 - fmt.x1) // 2, fmt.y2 - fmt.y1)
    node.getParam("boxPar").set(2.)
    node.getParam("boxFixed").set(True)
    if source is not None:
        check(node.connectInput(0, source), "could not connect the Reformat")
    return node


rect = app.createNode(RECTANGLE)
rect.setPosition(0, 0)
anamorphic = anamorphic_reformat(300, 0, rect)
# another square-pixel source, far from the others, so that its arrow to the Merge is apart from theirs
left = app.createNode(RECTANGLE)
left.setPosition(-400, 0)
merge = app.createNode(MERGE)
merge.setPosition(150, 400)
a = input_index(merge, "A")
b = input_index(merge, "B")
check(merge.connectInput(b, rect), "could not connect B")
wait_idle()
check(anamorphic.getPixelAspectRatio() == 2., "the anamorphic Reformat has PAR %g" % anamorphic.getPixelAspectRatio())


def answer_checking_default(answer):
    """A dialog answer that checks that the default button is "Insert a Reformat", then answers answer."""
    def handler(title, text, class_name):
        box = QtWidgets.QApplication.activeModalWidget()
        default = box.defaultButton() if box is not None and hasattr(box, "defaultButton") else None
        default_text = default.text().replace("&", "") if default is not None else None
        check(default_text == "Insert a Reformat", "the default button is %r" % default_text)
        return answer
    return handler


def check_question(node, dst=None, pars=(2, 1), index=0, count=1):
    """Of the count dialogs shown, the one at index asked about node on dst (the Merge), with the PARs (node's, then
    the other inputs'); returns it."""
    dst = merge if dst is None else dst
    log = NatronGuiTest.getDialogLog()
    check(len(log) == count and log[index]["type"] == "dialog", "dialogs: %r" % log)
    text = log[index]["text"]
    for part in ("%s has a pixel aspect ratio of %g" % (node.getLabel(), pars[0]),
                 "other inputs of %s have %g" % (dst.getLabel(), pars[1]), "Insert a Reformat"):
        check(part in text, "the question does not say %r: %r" % (part, text))
    return log[index]


def drag(x0, y0, x1, y1, answer, **kwargs):
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([answer])
    NatronGuiTest.drag("NodeGraph", x0, y0, x1, y1, **kwargs)
    wait_idle()


def drag_a_onto_anamorphic(answer, t=0.9):
    """Drags the A arrow of the Merge (from its point at t) onto the anamorphic Reformat, and answers the question;
    returns the dialog."""
    # the unconnected optional inputs of a node show only when it is selected
    app.selectNode(merge, True)
    wait_idle()
    x0, y0 = edge_point(merge, a, t)
    tx, ty = node_center(anamorphic)
    drag(x0, y0, tx, ty, answer)
    return check_question(anamorphic)


def check_reformat_between(reformat, src, what, dst=None, pars=(2, 1)):
    """reformat is a Reformat of src from PAR pars[0] to pars[1], labelled so, placed between src and dst (the
    Merge)."""
    dst = merge if dst is None else dst
    check(reformat is not None and reformat.getPluginID() == REFORMAT, "%s: %r is not a Reformat"
          % (what, reformat.getScriptName() if reformat is not None else None))
    check(input_name(reformat, 0) == src.getScriptName(), "%s: the Reformat's input is %r" % (what, input_name(reformat, 0)))
    check(reformat.getPixelAspectRatio() == pars[1], "%s: the Reformat has PAR %g" % (what, reformat.getPixelAspectRatio()))
    check("PAR %g to %g" % pars in reformat.getLabel(), "%s: the Reformat's label: %r" % (what, reformat.getLabel()))
    ry = node_center(reformat)[1]
    sy, my = node_center(src)[1], node_center(dst)[1]
    check(min(sy, my) < ry < max(sy, my), "%s: the Reformat is not between the nodes: %g, %g, %g" % (what, sy, ry, my))


# Cancel: A stays unconnected, nothing is created
count = len(app.getChildren())
drag_a_onto_anamorphic("cancel")
check(merge.getInput(a) is None, "Cancel connected A: %r" % input_name(merge, a))
check(len(app.getChildren()) == count, "Cancel created a node")

# Insert a Reformat, the default button
drag_a_onto_anamorphic(answer_checking_default("yes"))
reformat = merge.getInput(a)
check_reformat_between(reformat, anamorphic, "Insert a Reformat")
name = reformat.getScriptName()
check(app.getUndoHistory()[-1] == "Insert Reformat", "the undo step: %r" % app.getUndoHistory()[-1:])
undo()
check(merge.getInput(a) is None, "undo did not disconnect A: %r" % input_name(merge, a))
check(app.getNode(name) is None, "undo did not remove the Reformat")
redo()
check(input_name(merge, a) == name, "redo did not reconnect A to the Reformat: %r" % input_name(merge, a))
check(input_name(app.getNode(name), 0) == anamorphic.getScriptName(), "redo did not reconnect the Reformat")
undo()

# Connect anyway: A is the anamorphic Reformat itself
drag_a_onto_anamorphic("no")
check(input_name(merge, a) == anamorphic.getScriptName(), "Connect anyway: A is %r" % input_name(merge, a))
undo()
check(merge.getInput(a) is None, "undo did not disconnect A: %r" % input_name(merge, a))

# A reconnected input (A is the left Rectangle): the same question, and Cancel keeps A connected to it
check(merge.connectInput(a, left), "could not connect A to the left Rectangle")
wait_idle()
count = len(app.getChildren())
drag_a_onto_anamorphic("cancel", t=0.5)
check(input_name(merge, a) == left.getScriptName(), "Cancel of a reconnection changed A: %r" % input_name(merge, a))
check(len(app.getChildren()) == count, "Cancel of a reconnection created a node")
drag_a_onto_anamorphic("yes", t=0.5)
check_reformat_between(merge.getInput(a), anamorphic, "Insert a Reformat on a reconnection")
undo()
check(input_name(merge, a) == left.getScriptName(), "undo of the reconnection: A is %r" % input_name(merge, a))
merge.disconnectInput(a)
wait_idle()

# The output arrow of the anamorphic Reformat dragged onto the Merge connects its preferred input, A: the same
# question
app.selectNode(anamorphic, True)
wait_idle()
# near the tip of the arrow (its other end is the centre of the node)
x0, y0 = edge_point(anamorphic, -1, 0.1)
drag(x0, y0, *node_center(merge), answer="yes")
check(len(NatronGuiTest.getDialogLog()) == 1, "the output arrow %r, dragged from (%g, %g), asked nothing; A is %r"
      % (NatronGuiTest.getEdgeLine(anamorphic.getScriptName(), -1), x0, y0, input_name(merge, a)))
check_question(anamorphic)
check_reformat_between(merge.getInput(a), anamorphic, "the output arrow")
undo()
check(merge.getInput(a) is None, "undo of the output arrow drag: A is %r" % input_name(merge, a))

# Python: Effect.connectInputWithReformat() in an undo group, undone and redone as one step
with app.undoGroup("Connect with Reformat"):
    reformat = merge.connectInputWithReformat(a, anamorphic)
check(reformat is not None, "connectInputWithReformat() returned None")
name = reformat.getScriptName()
wait_idle()
app.undo()
wait_idle()
check(merge.getInput(a) is None, "undo of the group did not disconnect A: %r" % input_name(merge, a))
check(app.getNode(name) is None, "undo of the group did not remove the Reformat")
app.redo()
wait_idle()
check(input_name(merge, a) == name, "redo of the group did not reconnect A to the Reformat: %r" % input_name(merge, a))
check(input_name(app.getNode(name), 0) == anamorphic.getScriptName(), "redo of the group did not reconnect the Reformat")
app.undo()
wait_idle()

def new_nodes(before):
    return [n for n in app.getChildren() if n.getScriptName() not in before]


# A node dropped onto an arrow (Ctrl+drag): the anamorphic Reformat connected anyway to Merge.A, and a NoOp without
# input dropped onto that arrow, whose PAR comes from its input once it is inserted: the same question for the NoOp
drag_a_onto_anamorphic("no")
check(input_name(merge, a) == anamorphic.getScriptName(), "Connect anyway: A is %r" % input_name(merge, a))
dropped = app.createNode(NOOP)
dropped.setPosition(-400, 700)
app.clearSelection()
wait_idle()


def drop_onto_arrow(node, src, dst, answers):
    """Drops node onto the arrow from src to dst (Ctrl+drag) and answers the questions."""
    (x1, y1), (x2, y2) = node_center(src), node_center(dst)  # the connection goes from centre to centre
    x0, y0 = node_center(node)
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(answers)
    NatronGuiTest.drag("NodeGraph", x0, y0, (x1 + x2) / 2.0, (y1 + y2) / 2.0, steps=20, modifiers="Ctrl")
    wait_idle()


def drop_onto_a(answer):
    drop_onto_arrow(dropped, anamorphic, merge, [answer])
    return check_question(dropped)


start = dropped.getPosition()
count = len(app.getChildren())
drop_onto_a("cancel")
check(input_name(merge, a) == anamorphic.getScriptName() and dropped.getInput(0) is None,
      "Cancel of the drop: A is %r, the dropped node's input %r" % (input_name(merge, a), input_name(dropped, 0)))
check(len(app.getChildren()) == count, "Cancel of the drop created a node")
dropped.setPosition(*start)
wait_idle()
drop_onto_a("yes")
check(input_name(dropped, 0) == anamorphic.getScriptName(), "the dropped node's input is %r" % input_name(dropped, 0))
check(dropped.getPixelAspectRatio() == 2., "the dropped NoOp has PAR %g" % dropped.getPixelAspectRatio())
check_reformat_between(merge.getInput(a), dropped, "the drop")
name = input_name(merge, a)
undo()
check(input_name(merge, a) == anamorphic.getScriptName() and dropped.getInput(0) is None,
      "undo of the drop: A is %r, the dropped node's input %r" % (input_name(merge, a), input_name(dropped, 0)))
check(app.getNode(name) is None, "undo of the drop did not remove the Reformat")
redo()
check(input_name(merge, a) == name and input_name(dropped, 0) == anamorphic.getScriptName(),
      "redo of the drop: A is %r, the dropped node's input %r" % (input_name(merge, a), input_name(dropped, 0)))
undo()
dropped.setPosition(*start)
wait_idle()
drop_onto_a("no")
check(input_name(merge, a) == dropped.getScriptName(), "Connect anyway of the drop: A is %r" % input_name(merge, a))
undo()
check(input_name(merge, a) == anamorphic.getScriptName(), "undo of Connect anyway of the drop: A is %r" % input_name(merge, a))
merge.disconnectInput(a)
dropped.setPosition(*start)
wait_idle()

# The input of the dropped node asks too: a Merge whose A is the anamorphic Reformat, dropped onto the arrow from the
# left Rectangle to Merge.A, gets the left Rectangle on B (PAR 1 against 2), then gives Merge.A PAR 2 (against 1)
check(merge.connectInput(a, left), "could not connect A to the left Rectangle")
dropped_merge = app.createNode(MERGE)
dropped_merge.setPosition(-700, 700)
dma, dmb = input_index(dropped_merge, "A"), input_index(dropped_merge, "B")
check(dropped_merge.connectInput(dma, anamorphic), "could not connect A of the dropped Merge")
app.clearSelection()
wait_idle()
start = dropped_merge.getPosition()
count = len(app.getChildren())
drop_onto_arrow(dropped_merge, left, merge, ["cancel"])
check_question(left, dropped_merge, pars=(1, 2))
check(input_name(merge, a) == left.getScriptName() and dropped_merge.getInput(dmb) is None and len(app.getChildren()) == count,
      "Cancel of the dropped node's input: A is %r, its B %r" % (input_name(merge, a), input_name(dropped_merge, dmb)))
for answers in (["yes", "cancel"], ["yes", "yes"]):
    dropped_merge.setPosition(*start)
    wait_idle()
    before = set(n.getScriptName() for n in app.getChildren())
    drop_onto_arrow(dropped_merge, left, merge, answers)
    check_question(left, dropped_merge, pars=(1, 2), index=0, count=2)
    check_question(dropped_merge, merge, pars=(2, 1), index=1, count=2)
    if answers[1] == "cancel":
        check(input_name(merge, a) == left.getScriptName() and dropped_merge.getInput(dmb) is None and not new_nodes(before),
              "Cancel for the node below: A is %r, the dropped Merge's B %r, created %r"
              % (input_name(merge, a), input_name(dropped_merge, dmb), [n.getScriptName() for n in new_nodes(before)]))
check_reformat_between(dropped_merge.getInput(dmb), left, "the dropped node's input", dropped_merge, pars=(1, 2))
check_reformat_between(merge.getInput(a), dropped_merge, "the node below the dropped node")
names = [n.getScriptName() for n in new_nodes(before)]
check(len(names) == 2, "the drop created %r" % names)
undo()
check(input_name(merge, a) == left.getScriptName() and dropped_merge.getInput(dmb) is None and not new_nodes(before),
      "one undo of the drop: A is %r, the dropped Merge's B %r, left %r"
      % (input_name(merge, a), input_name(dropped_merge, dmb), [n.getScriptName() for n in new_nodes(before)]))
dropped_merge.setPosition(*start)
merge.disconnectInput(a)
wait_idle()

# A reconnection that would close a cycle (B of the Merge dragged onto a node below it) is refused and leaves B as
# it was
below = app.createNode(NOOP)
below.setPosition(150, 700)
check(below.connectInput(0, merge), "could not connect the node below the Merge")
wait_idle()
count = len(app.getChildren())
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["cancel"])
x0, y0 = edge_point(merge, b, 0.5)
NatronGuiTest.drag("NodeGraph", x0, y0, *node_center(below))
wait_idle()
check(input_name(merge, b) == rect.getScriptName() and len(app.getChildren()) == count,
      "the cyclic reconnection: B is %r" % input_name(merge, b))
cycle_dialogs = NatronGuiTest.getDialogLog()
print("the cyclic reconnection: dialogs %r" % cycle_dialogs)
below.disconnectInput(0)
wait_idle()


# A node dropped onto another one (Ctrl+Shift+drag) creates a Merge: the dropped node on A, the other on B. A
# square-pixel Rectangle dropped onto the anamorphic Reformat: the same question for B
square = app.createNode(RECTANGLE)
square.setPosition(700, 0)
app.clearSelection()
wait_idle()


def drop_onto_anamorphic(answer):
    before = set(n.getScriptName() for n in app.getChildren())
    x0, y0 = node_center(square)
    drag(x0, y0, *node_center(anamorphic), answer=answer, steps=20, modifiers="Ctrl+Shift")
    created = new_nodes(before)
    merges = [n for n in created if n.getPluginID() == MERGE]
    check(len(merges) <= 1, "the drop created %r" % [n.getScriptName() for n in created])
    return created, (merges[0] if merges else None)


start = (square.getPosition(), len(app.getChildren()))
created, made = drop_onto_anamorphic("cancel")
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and anamorphic.getLabel() in log[0]["text"], "Cancel of the merge: dialogs %r" % log)
check(not created, "Cancel of the merge created %r" % [n.getScriptName() for n in created])
square.setPosition(*start[0])
wait_idle()
created, made = drop_onto_anamorphic("yes")
check(made is not None, "the drop created no Merge: %r" % [n.getScriptName() for n in created])
check_question(anamorphic, made)
ma, mb = input_index(made, "A"), input_index(made, "B")
check(input_name(made, ma) == square.getScriptName(), "the new Merge's A is %r" % input_name(made, ma))
reformat = made.getInput(mb)
check(reformat is not None and reformat.getPluginID() == REFORMAT and input_name(reformat, 0) == anamorphic.getScriptName(),
      "the new Merge's B is %r, not a Reformat of the anamorphic node" % input_name(made, mb))
check(reformat.getPixelAspectRatio() == 1., "the Reformat has PAR %g" % reformat.getPixelAspectRatio())
names = [n.getScriptName() for n in created]
check(len(created) == 2, "the drop created %r" % names)
undo()
check(all(app.getNode(n) is None for n in names), "one undo did not remove %r" % names)
redo()
made = app.getNode(made.getScriptName())
check(made is not None and input_name(made, mb) == reformat.getScriptName() and input_name(made, ma) == square.getScriptName(),
      "redo of the merge: %r" % ([input_name(made, i) for i in (ma, mb)] if made else None))
undo()
square.setPosition(*start[0])
wait_idle()

# A node created with another one selected (Tab) is inserted below it, and the outputs of the selected node are
# connected to it: X (a Reformat of the left Rectangle to PAR 2) on A of two Merges whose B is the anamorphic node,
# and a Reformat created with X selected, whose output has the project's PAR (1), goes to both: the same question for
# each, and Insert is in the creation's undo step
merge2 = app.createNode(MERGE)
merge2.setPosition(700, 400)
merge3 = app.createNode(MERGE)
merge3.setPosition(1000, 400)
check(merge2.connectInput(input_index(merge2, "B"), anamorphic), "could not connect B of the second Merge")
check(merge3.connectInput(input_index(merge3, "B"), anamorphic), "could not connect B of the third Merge")
a2 = input_index(merge2, "A")
a3 = input_index(merge3, "A")
x_node = merge2.connectInputWithReformat(a2, left)
check(x_node is not None and x_node.getPixelAspectRatio() == 2., "the Reformat of the left Rectangle: %r" % x_node)
x_name = x_node.getScriptName()
check(merge3.connectInput(a3, x_node), "could not connect A of the third Merge")
wait_idle()


def create_with_tab(selected, keys=None, text=None):
    """Selects selected, creates a node with Tab and the keys typed (or the text set) in the dialog, and returns the
    nodes created."""
    app.selectNode(selected, True)
    wait_idle()
    before = set(n.getScriptName() for n in app.getChildren())
    NatronGuiTest.sendKey("NodeGraph", "Tab")
    wait_idle()
    if keys is not None:
        NatronGuiTest.sendKey("NodeCreationDialogLineEdit", keys)
    else:
        edits = [w for w in all_widgets() if w.objectName() == "NodeCreationDialogLineEdit" and w.isVisible()]
        check(len(edits) == 1, "Tab did not open the node creation dialog")
        edits[0].setText(text)
        wait_idle()
    NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Return")
    wait_idle()
    return new_nodes(before)


def check_questions_for(node, merges, pars):
    """One question for each of merges, about node."""
    log = NatronGuiTest.getDialogLog()
    check(len(log) == len(merges), "dialogs: %r" % log)
    for m in merges:
        found = [i for i, d in enumerate(log) if ("other inputs of %s have" % m.getLabel()) in d["text"]]
        check(len(found) == 1, "no question for %s: %r" % (m.getScriptName(), log))
        check_question(node, m, pars=pars, index=found[0], count=len(merges))


def create_reformat_below_x(answer):
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([answer, answer])
    created = create_with_tab(x_node, "R, E, F, O, R, M, A, T")
    check(len(created) >= 1 and created[0].getPluginID() == REFORMAT,
          "Tab created %r" % [(n.getScriptName(), n.getPluginID()) for n in created])
    new = [n for n in created if input_name(n, 0) == x_name]
    check(len(new) == 1, "the created Reformat is not below X: %r" % [(n.getScriptName(), input_name(n, 0)) for n in created])
    check_questions_for(new[0], (merge2, merge3), (1, 2))
    return created, new[0]


created, new_node = create_reformat_below_x("cancel")
check(input_name(merge2, a2) == x_name and input_name(merge3, a3) == x_name and len(created) == 1,
      "Cancel of the connections: A is %r and %r, created %r"
      % (input_name(merge2, a2), input_name(merge3, a3), [n.getScriptName() for n in created]))
undo()
check(app.getNode(new_node.getScriptName()) is None, "undo did not remove the created Reformat")
created, new_node = create_reformat_below_x("yes")
reformats = [m.getInput(i) for m, i in ((merge2, a2), (merge3, a3))]
for m, r in zip((merge2, merge3), reformats):
    check_reformat_between(r, new_node, "the connection of the created node to %s" % m.getScriptName(), m, pars=(1, 2))
check(selected_names() == [new_node.getScriptName()], "selected after the creation: %r" % selected_names())
names = [new_node.getScriptName()] + [r.getScriptName() for r in reformats]
undo()
check(all(app.getNode(n) is None for n in names) and input_name(merge2, a2) == x_name and input_name(merge3, a3) == x_name,
      "one undo did not remove %r: A is %r and %r" % (names, input_name(merge2, a2), input_name(merge3, a3)))
redo()
check(input_name(merge2, a2) == names[1] and input_name(merge3, a3) == names[2] and input_name(app.getNode(names[1]), 0) == names[0],
      "redo of the creation: A is %r and %r" % (input_name(merge2, a2), input_name(merge3, a3)))
# the redo selects the created node, as the creation did, not the Reformats inserted for it: with them, the next node
# created from the Tab menu would not be connected
check(selected_names() == [names[0]], "selected after the redo of the creation: %r" % selected_names())
undo()

# A PyPlug created with a node selected is connected once the nodes inside it exist, with the PAR of its input:
# NatronTestPassThrough below an anamorphic node whose output goes to A of two Merges whose B has PAR 2 asks nothing
# (it asked with the project's PAR, 1, when it was connected as soon as it was created); one undo removes it and
# reconnects the Merges
src = anamorphic_reformat(1400, 0, rect)
merge4 = app.createNode(MERGE)
merge4.setPosition(1400, 500)
merge5 = app.createNode(MERGE)
merge5.setPosition(1800, 500)
for m in (merge4, merge5):
    check(m.connectInput(input_index(m, "B"), anamorphic) and m.connectInput(input_index(m, "A"), src),
          "could not connect %s" % m.getScriptName())
a4, a5 = input_index(merge4, "A"), input_index(merge5, "A")
wait_idle()
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["cancel", "cancel"])
created = create_with_tab(src, text="NatronTestPassThrough")
pyplugs = [n for n in created if n.getPluginID() == PYPLUG]
check(len(pyplugs) == 1, "Tab created %r" % [(n.getScriptName(), n.getPluginID()) for n in created])
pyplug = pyplugs[0]
check(not NatronGuiTest.getDialogLog(), "the PyPlug's connections asked: %r" % NatronGuiTest.getDialogLog())
check(input_name(pyplug, 0) == src.getScriptName() and pyplug.getPixelAspectRatio() == 2.,
      "the PyPlug: input %r, PAR %g" % (input_name(pyplug, 0), pyplug.getPixelAspectRatio()))
check(input_name(merge4, a4) == pyplug.getScriptName() and input_name(merge5, a5) == pyplug.getScriptName(),
      "the PyPlug's connections: A is %r and %r" % (input_name(merge4, a4), input_name(merge5, a5)))
check(node_center(src)[1] < node_center(pyplug)[1] < node_center(merge4)[1], "the PyPlug is not below its input")
name = pyplug.getScriptName()
undo()
check(app.getNode(name) is None and input_name(merge4, a4) == src.getScriptName()
      and input_name(merge5, a5) == src.getScriptName(),
      "one undo of the PyPlug: A is %r and %r" % (input_name(merge4, a4), input_name(merge5, a5)))

tracked = app.createNode(RECTANGLE)
tracked.setPosition(2200, 0)
wait_idle()

# A node dropped next to the output arrow of a node without outputs (Ctrl+drag) gets it on its preferred input: a
# Merge whose B is a Rectangle, dropped next to the output arrow of an anamorphic Reformat, gets the question for A
# (the Node Graph looks for the arrow among the nodes in its view: a free place in it)
ana_src = app.createNode(RECTANGLE)  # right above it: its arrow stays away from the drop
ana_src.setPosition(850, -150)
ana_out = anamorphic_reformat(850, 100, ana_src)
out_merge = app.createNode(MERGE)
out_merge.setPosition(330, 470)  # not under the navigator, at the lower right of the view
oa, ob = input_index(out_merge, "A"), input_index(out_merge, "B")
# its B (PAR 1), placed once the drop is known (below)
b_src = app.createNode(RECTANGLE)
check(out_merge.connectInput(ob, b_src), "could not connect B of the Merge")
app.selectNode(ana_out, True)
wait_idle()
out_line = NatronGuiTest.getEdgeLine(ana_out.getScriptName(), -1)
check(out_line is not None, "the output arrow of %s is hidden" % ana_out.getScriptName())


def merge_arrow_lines():
    """The lines of the unconnected input arrows of the Merge (B excluded), which show while it is selected, as while
    it is dragged."""
    lines = []
    for i in range(out_merge.getMaxInputCount()):
        line = NatronGuiTest.getEdgeLine(out_merge.getScriptName(), i)
        if i != ob and line is not None:
            lines.append(line)
    return lines


# the top of the arrows of the Merge (the unconnected inputs show while it is dragged), above its centre
app.selectNode(out_merge, True)
wait_idle()
merge_center_y = node_center(out_merge)[1]
merge_top = min([merge_center_y - out_merge.getSize()[1] / 2.] + [p[1] for line in merge_arrow_lines() for p in line])
above = merge_center_y - merge_top
# the outline of the Merge and its arrows (10 px around them) is dropped so that its top crosses the middle of the
# output arrow, which goes from its tip (tx, ty) up to the centre of the Reformat
(tx, ty), (cx, cy) = out_line
drop_y = (ty + cy) / 2. + 10 + above
# B next to the drop: connected, so that its arrow is not part of the outline, which must not enclose the output
# arrow; the Merge snaps to the line of its B input when it comes within 20 px of it, times the DPI ratio
# (Preferences, "Snap to node"), and the height of the nodes depends on the platform's fonts: the B source is 60 px
# above the line of the drop, which the drag comes to from below
b_src.setPosition(1000, drop_y - 60 - b_src.getSize()[1] / 2.)
# The Node Graph takes the arrow that crosses the outline of the dropped node nearest to its centre, an input arrow
# before an output arrow: no other arrow may cross that outline (the Merge, its unconnected arrows and 10 px around
# them), or the drop may go to it. The B arrows from the first anamorphic Reformat down to the Merges of the PyPlug
# step (above) cross the place of the drop, nearer to its centre than the output arrow or not, depending on the size
# of the nodes (the platform's fonts): those Merges are removed first. The unconnected arrows of the Merge show while
# it is selected, as while it is dragged.
for m in (merge4, merge5):
    m.destroy()
app.selectNode(out_merge, True)
wait_idle()
# The outline, from the end points of the arrows, is a little smaller than the one of the Node Graph, which unites the
# bounding rectangles of the arrows (their heads and the width of their pens, a few pixels): the check uses 15 px
# around it instead of the Node Graph's 10, so that it is at least as strict as the Node Graph.
(mx, my), (mw, mh) = node_center(out_merge), out_merge.getSize()
arrow_points = [p for line in merge_arrow_lines() for p in line]
xs = [mx - mw / 2., mx + mw / 2.] + [p[0] for p in arrow_points]
ys = [my - mh / 2., my + mh / 2.] + [p[1] for p in arrow_points]
margin = 15
drop_rect = (min(xs) - mx + tx - margin, min(ys) - my + drop_y - margin,
             max(xs) - mx + tx + margin, max(ys) - my + drop_y + margin)


def segment_crosses_rect(p, q, rect):
    """Whether the segment pq crosses or touches the rectangle (x1, y1, x2, y2) (Liang-Barsky clipping)."""
    t0, t1 = 0., 1.
    dx, dy = q[0] - p[0], q[1] - p[1]
    for pk, qk in ((-dx, p[0] - rect[0]), (dx, rect[2] - p[0]), (-dy, p[1] - rect[1]), (dy, rect[3] - p[1])):
        if pk == 0:
            if qk < 0:
                return False
        else:
            t = qk / pk
            if pk < 0:
                t0 = max(t0, t)
            else:
                t1 = min(t1, t)
            if t0 > t1:
                return False
    return True


def arrows_across_drop():
    """The visible arrows, other than the output arrow of ana_out and the arrows of the Merge, that cross the outline
    of the Merge at the drop."""
    found = []
    for n in app.getChildren():
        if n.getScriptName() in (out_merge.getScriptName(), b_src.getScriptName()):
            continue
        for i in range(-1, n.getMaxInputCount()):
            if n.getScriptName() == ana_out.getScriptName() and i == -1:
                continue
            line = NatronGuiTest.getEdgeLine(n.getScriptName(), i)
            if line is not None and segment_crosses_rect(line[0], line[1], drop_rect):
                found.append((n.getScriptName(), i, line, input_name(n, i) if i >= 0 else None))
    return found


crossing = arrows_across_drop()
check(not crossing, "other arrows cross the outline %r of the drop next to the output arrow: %r" % (drop_rect, crossing))
app.clearSelection()
wait_idle()
start = out_merge.getPosition()
for answer in ("cancel", "yes"):
    out_merge.setPosition(*start)
    wait_idle()
    # below the input arrow of the Reformat, which the Node Graph would take first; pressed left of the centre, away
    # from the arrow of its B input
    x0, y0 = node_center(out_merge)
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([answer])
    NatronGuiTest.drag("NodeGraph", x0 - 30, y0 + 5, tx - 30, drop_y + 5, steps=20, modifiers="Ctrl")
    wait_idle()
    dropped = node_center(out_merge)
    check(abs(dropped[0] - tx) <= 1 and abs(dropped[1] - drop_y) <= 1,
          "the Merge was dropped at %r, not at %r" % (dropped, (tx, drop_y)))
    check(len(NatronGuiTest.getDialogLog()) == 1, "the drop next to the output arrow %r at %r (%g above) asked nothing; A is %r"
          % (out_line, node_center(out_merge), above, input_name(out_merge, oa)))
    check_question(ana_out, out_merge)
    if answer == "cancel":
        check(out_merge.getInput(oa) is None, "Cancel of the output arrow drop: A is %r" % input_name(out_merge, oa))
check_reformat_between(out_merge.getInput(oa), ana_out, "the output arrow drop", out_merge)
name = input_name(out_merge, oa)
undo()
check(out_merge.getInput(oa) is None and app.getNode(name) is None,
      "undo of the output arrow drop: A is %r" % input_name(out_merge, oa))

# The NodeGroups that are not Groups (a Tracker, a Write) are connected and placed when they are created, as before:
# created with Tab and a Rectangle selected, each one gets it as its input and sits below it
created_groups = []
if all(p in natron.getPluginIDs() for p in ("net.sf.openfx.TransformPlugin", "net.sf.openfx.CornerPinPlugin")):
    created_groups.append(("fr.inria.built-in.Tracker", "Tracker"))
else:
    print("no Transform or CornerPin plug-in (openfx-misc), which the Tracker needs: the Tracker case is left out")
if any(natron.getPluginIDs(w) for w in ("fr.inria.openfx.WriteOIIO", "fr.inria.openfx.WritePNG")):
    created_groups.append(("fr.inria.built-in.Write", "Write"))
else:
    print("no writer plug-in (WriteOIIO, WritePNG): the Write case is left out")
write_dialog = natron.getSettings().getParam("writeUseDialog")
use_dialog = write_dialog.getValue()
write_dialog.set(False)
try:
    for plugin_id, label in created_groups:
        NatronGuiTest.clearDialogLog()
        created = create_with_tab(tracked, text=label)
        nodes = [n for n in created if n.getPluginID() == plugin_id]
        check(len(nodes) == 1, "Tab %r created %r" % (label, [(n.getScriptName(), n.getPluginID()) for n in created]))
        node = nodes[0]
        check(input_name(node, 0) == tracked.getScriptName(), "the %s's input is %r" % (label, input_name(node, 0)))
        check(node_center(tracked)[1] < node_center(node)[1], "the %s is not below its input" % label)
        undo()
        check(app.getNode(node.getScriptName()) is None, "undo did not remove the %s" % label)
finally:
    write_dialog.set(use_dialog)
