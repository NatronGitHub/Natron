# Node Graph: a Ctrl+Shift+click on a node (#97, https://github.com/NatronGitHub/Natron/issues/97) selects it and all the
# nodes upstream of it, through all its inputs, instead of the current selection; a drag of one of them then moves them
# all, in one undo step. It opens no settings panel. A Ctrl+Shift+drag still moves only the node (it is the drag that
# shows the merge hint).
import NatronGuiTest
from natrontest import *

MERGE = "net.sf.openfx.MergePlugin"
require_plugin(GENERATOR)
require_plugin(MERGE)

# gen -> top -> left  -> merge -> below, and top -> right -> merge; other is alone, side is another output of top
gen = app.createNode(GENERATOR)
gen.setPosition(0, -200)
top = dot("Top", 0, 0)
left = dot("Left", -150, 150)
right = dot("Right", 150, 150)
side = dot("Side", 400, 150)
merge = app.createNode(MERGE)
merge.setPosition(0, 300)
below = dot("Below", 0, 500)
other = dot("Other", 400, 400)
top.connectInput(0, gen)
for n in (left, right, side):
    n.connectInput(0, top)
merge.connectInput(0, left)
merge.connectInput(1, right)
below.connectInput(0, merge)
app.clearSelection()
wait_idle()

nodes = [gen, top, left, right, side, merge, below, other]
tree = sorted(n.getScriptName() for n in (gen, top, left, right, merge))


def panels():
    return set(w.objectName() for w in find_widgets(lambda w: w.metaObject().className() == "Natron::NodeSettingsPanel")
               if w.isVisible())


def positions():
    return dict((n.getScriptName(), n.getPosition()) for n in nodes)


def select_upstream(node):
    click("NodeGraph", *node_center(node), modifiers="Ctrl+Shift")
    wait_idle()
    return sorted(selected_names())


# the nodes upstream, each of them once, and not the nodes downstream or beside; the selection is replaced
opened = panels()
click("NodeGraph", *node_center(other))
got = select_upstream(merge)
check(got == tree, "Ctrl+Shift+click on the Merge: %r, not %r" % (got, tree))
check(panels() == opened, "Ctrl+Shift+click opened a panel: %r" % sorted(panels() - opened))

# a drag of a node of the tree moves the tree, in one undo step
before = positions()
steps = len(app.getUndoHistory())
x, y = node_center(left)
NatronGuiTest.drag("NodeGraph", x, y, x + 60, y + 40)
wait_idle()
after = positions()
for name in before:
    want = (60, 40) if name in tree else (0, 0)
    for i in (0, 1):
        check_close(after[name][i] - before[name][i], want[i], 1, "%s moved in %s" % (name, "xy"[i]))
check(len(app.getUndoHistory()) == steps + 1, "the move of the tree is not one undo step: %r" % app.getUndoHistory())
undo()
check(positions() == before, "undo did not move the tree back: %r, not %r" % (positions(), before))

# on a selected node, and on a node without input
got = select_upstream(top)
want = sorted([gen.getScriptName(), "Top"])
check(got == want, "Ctrl+Shift+click on the selected Top: %r, not %r" % (got, want))
got = select_upstream(other)
check(got == ["Other"], "Ctrl+Shift+click on a node without input: %r" % got)

# a Ctrl+Shift+drag, away from the other nodes, moves only the node
click("NodeGraph", 1000, 1000)
before = positions()
x, y = node_center(below)
NatronGuiTest.drag("NodeGraph", x, y, x + 60, y + 200, modifiers="Ctrl+Shift")
wait_idle()
after = positions()
moved = sorted(name for name in before if after[name] != before[name])
check(moved == ["Below"], "Ctrl+Shift+drag of Below moved %r" % moved)
check(selected_names() == ["Below"], "Ctrl+Shift+drag of Below selected %r" % selected_names())
