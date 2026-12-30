# Node Graph: Edit > Select All Upstream Nodes (Ctrl+Shift+Up), Select All Downstream Nodes (Ctrl+Shift+Down) and Select
# Connected Nodes (Ctrl+Alt+A, both ways at each node) add to the selection all the nodes that the links reach from the
# selected nodes (#3385, https://github.com/NatronGitHub/Natron/issues/3385), masks included. They follow no expression
# and no clone link, stay in their graph around the Groups, go through the disabled nodes, don't reach the deleted ones,
# and include the Viewers. The last selected node stays the last one, so that Shift+Up and Shift+Down, which still move
# one step, go on from it.
import NatronGuiTest
from natrontest import *

MERGE = "net.sf.openfx.MergePlugin"
GROUP = "fr.inria.built-in.Group"
VIEWER = "fr.inria.built-in.Viewer"
require_plugin(GENERATOR)
require_plugin(MERGE)

UP, DOWN, CONNECTED = "Ctrl+Shift+Up", "Ctrl+Shift+Down", "Ctrl+Alt+A"
ITEMS = {UP: "Select All Upstream Nodes", DOWN: "Select All Downstream Nodes", CONNECTED: "Select Connected Nodes"}

# gen -> top -> left -> merge -> group -> below -> viewer; top -> right -> merge; mask -> merge's mask input;
# side is another output of top; other -> last is another graph
gen = app.createNode(GENERATOR)
gen.setPosition(0, -200)
top = dot("Top", 0, 0)
left = dot("Left", -150, 150)
right = dot("Right", 150, 150)
side = dot("Side", 400, 150)
mask = dot("Mask", 300, 300)
merge = app.createNode(MERGE)
merge.setPosition(0, 300)
group = app.createNode(GROUP)
group.setPosition(0, 450)
below = dot("Below", 0, 600)
viewer = app.createNode(VIEWER)
viewer.setPosition(0, 750)
other = dot("Other", 600, 0)
last = dot("Last", 600, 150)
mask_inputs = [i for i in range(merge.getMaxInputCount()) if merge.getInputLabel(i) == "Mask"]
check(len(mask_inputs) == 1, "the Merge has no Mask input")
for node, i, source in ((top, 0, gen), (left, 0, top), (right, 0, top), (side, 0, top), (merge, 0, left),
                        (merge, 1, right), (merge, mask_inputs[0], mask), (group, 0, merge), (below, 0, group),
                        (viewer, 0, below), (last, 0, other)):
    check(node.connectInput(i, source), "cannot connect %s to %s" % (source.getScriptName(), node.getScriptName()))
wait_idle()


def names(*ns):
    return sorted(n.getScriptName() for n in ns)


def select(*ns):
    """Selects ns, the last one last."""
    app.clearSelection()
    for n in ns:
        app.selectNode(n, False)
    wait_idle()
    check(selected_names() == names(*ns), "selected %r, not %r" % (selected_names(), names(*ns)))


def last_selected():
    return app.getSelectedNodes()[-1].getScriptName()


def by_key(key):
    NatronGuiTest.sendKey("NodeGraph", key)
    wait_idle()


def by_menu(key):
    NatronGuiTest.setDialogAnswers(["Edit/" + ITEMS[key]])
    click("NodeGraph", *node_center(app.getSelectedNodes()[-1]), button="right")
    wait_idle()


def check_tree(key, start, want, what):
    """key, then its menu item, from the selected nodes start: want is selected, and the last of start is still last."""
    for run, how in ((by_key, "key"), (by_menu, "menu")):
        select(*start)
        run(key)
        got = selected_names()
        check(got == names(*want), "%s (%s), %s: %r, not %r" % (key, how, what, got, names(*want)))
        check(last_selected() == start[-1].getScriptName(),
              "%s (%s), %s: the last selected node is %r" % (key, how, what, last_selected()))


# one starting node: masks count, each node once, neither the other direction nor the sibling branch
check_tree(UP, [merge], [gen, top, left, right, mask, merge], "from the Merge")
check_tree(DOWN, [mask], [mask, merge, group, below, viewer], "from Mask, through the mask input")
check_tree(DOWN, [top], [top, left, right, side, merge, group, below, viewer], "from Top")
# through the Group, to the nodes on its other side, without its own nodes
app.clearSelection(group)  # a new Group has a selected node
check_tree(UP, [below], [gen, top, left, right, mask, merge, group, below], "from Below, through the Group")
check(not app.getSelectedNodes(group), "nodes of the Group are selected: %r" % app.getSelectedNodes(group))
# several starting nodes: the selected nodes stay selected, those that are in no walk too
check_tree(UP, [last, left], [gen, top, left, last, other], "from Last and Left")
check_tree(DOWN, [other, side, right], [other, last, side, right, merge, group, below, viewer],
           "from Other, Side and Right")
# both ways: the sibling branch and what only another branch reaches too, but not the graph that isn't connected
whole = [gen, top, left, right, side, mask, merge, group, below, viewer]
for start in (left, side, mask, viewer):
    check_tree(CONNECTED, [start], whole, "from %s" % start.getScriptName())
check_tree(CONNECTED, [last, side], whole + [other, last], "from Last and Side")
# nothing to add
check_tree(UP, [gen], [gen], "from the generator")
check_tree(DOWN, [viewer], [viewer], "from the Viewer")

# Shift+Up and Shift+Down still move one step, from the node that was selected last, also after a walk the other way
for start, first, step, want in ((below, None, "Shift+Up", [below, group]), (top, None, "Shift+Up", [top, gen]),
                                 (mask, None, "Shift+Down", [mask, merge]),
                                 (merge, UP, "Shift+Down", [gen, top, left, right, mask, merge, group]),
                                 (top, DOWN, "Shift+Up", [gen, top, left, right, side, merge, group, below, viewer])):
    select(start)
    if first:
        by_key(first)
    by_key(step)
    check(selected_names() == names(*want), "%s then %s from %s: %r, not %r" %
          (first, step, start.getScriptName(), selected_names(), names(*want)))

# nothing selected: the keys do nothing, and the menu items are disabled
app.clearSelection()
for key in ITEMS:
    by_key(key)
    check(selected_names() == [], "%s without a selection selected %r" % (key, selected_names()))
menu = graph_menu_items(-350, -100)
for item in ITEMS.values():
    check(menu.get(item) is False, "without a selection, %s is not disabled: %r" % (item, menu))

# in the graph of a Group, the walk stops at its Output and at its Input
grp_input = nodes_of(group, "fr.inria.built-in.Input")[0]
grp_output = nodes_of(group, "fr.inria.built-in.Output")[0]
inside = app.createNode(DOT, -1, group)
check(inside.connectInput(0, grp_input), "cannot connect the Group's Input")
grp_output.disconnectInput(0)
check(grp_output.connectInput(0, inside), "cannot connect the Group's Output")
wait_idle()
graphs = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph"
          and w.objectName() != "nodeGraph"]
check(len(graphs) == 1, "the graphs of Groups: %r" % [w.objectName() for w in graphs])
for key, want in ((UP, [inside, grp_input]), (DOWN, [inside, grp_output]),
                  (CONNECTED, [inside, grp_input, grp_output])):
    app.clearSelection(group)
    app.selectNode(inside, True)
    NatronGuiTest.sendKey(graphs[0].objectName(), key)
    wait_idle()
    got = names(*app.getSelectedNodes(group))
    check(got == names(*want), "%s in the Group: %r, not %r" % (key, got, names(*want)))

click("NodeGraph", -350, -100)  # back to the graph of the project, which selected_names() reads

# an expression is not a link; a disabled node is one of the nodes, and the walk goes through it
merge.getParam("disableNode").setValue(True)
gen2 = app.createNode(GENERATOR)
gen2.setPosition(-400, 300)
gen2.getParam("disableNode").setExpression("%s.disableNode.get()" % merge.getScriptName(), False)
wait_idle()
check_tree(UP, [group], [gen, top, left, right, mask, merge, group], "through the disabled Merge")
check_tree(DOWN, [left], [left, merge, group, below, viewer], "through the disabled Merge")
check_tree(DOWN, [gen2], [gen2], "from a node with an expression")
check_tree(CONNECTED, [gen2], [gen2], "from a node with an expression")
# a clone (Alt+K) follows its original's values, but that is not a link either
app.setSelection([gen2])
known = set(n.getScriptName() for n in app.getChildren())
NatronGuiTest.sendKey("NodeGraph", "Alt+K")
wait_idle()
clones = [n for n in app.getChildren() if n.getScriptName() not in known]
check(len(clones) == 1 and clones[0].getPluginID() == GENERATOR, "Alt+K: %r" % [n.getScriptName() for n in clones])
clone = clones[0]
clone.setPosition(-400, 450)
wait_idle()
for key in ITEMS:
    check_tree(key, [gen2], [gen2], "from a cloned node")
    check_tree(key, [clone], [clone], "from a clone")

# a deleted node (it stays in the undo history) is disconnected, so the walk doesn't reach it, and still reaches its
# neighbours
select(right)
by_key("Backspace")
check(app.getNode("Right") is None, "Right is not deleted")
app.clearSelection()
app.selectNode(top, True)
by_key(DOWN)
check("Right" not in selected_names() and "Side" in selected_names(), "with Right deleted: %r" % selected_names())
