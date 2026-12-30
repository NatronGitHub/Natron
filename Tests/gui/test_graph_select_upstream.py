# Node Graph: a Ctrl+Shift+click on a node (#97, https://github.com/NatronGitHub/Natron/issues/97) adds it and all the
# nodes upstream of it, through all its inputs, masks included, to the selection; on a node that is already selected,
# it removes the node and the nodes upstream of it from the selection. The clicked node ends up last in the selection.
# It opens no settings panel. A drag of one of the selected nodes then moves them all, in one undo step. A
# Ctrl+Shift+drag still moves only the node (it is the drag that shows the merge hint) and selects nothing upstream.
import NatronGuiTest
from natrontest import *

MERGE = "net.sf.openfx.MergePlugin"
require_plugin(GENERATOR)
require_plugin(MERGE)

# gen -> top -> left  -> merge -> below, top -> right -> merge, mask -> merge's mask input; other is alone, side is
# another output of top
gen = app.createNode(GENERATOR)
gen.setPosition(0, -200)
top = dot("Top", 0, 0)
left = dot("Left", -150, 150)
right = dot("Right", 150, 150)
side = dot("Side", 400, 150)
mask = dot("Mask", 300, 300)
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
mask_inputs = [i for i in range(merge.getMaxInputCount()) if merge.getInputLabel(i) == "Mask"]
check(len(mask_inputs) == 1, "the Merge has no Mask input: %r" %
      [merge.getInputLabel(i) for i in range(merge.getMaxInputCount())])
check(merge.connectInput(mask_inputs[0], mask), "cannot connect the Mask input of the Merge")
app.clearSelection()
wait_idle()

nodes = [gen, top, left, right, side, mask, merge, below, other]


def names(*ns):
    return sorted(n.getScriptName() for n in ns)


def panels():
    return set(w.objectName() for w in find_widgets(lambda w: w.metaObject().className() == "Natron::NodeSettingsPanel")
               if w.isVisible())


def positions():
    return {n.getScriptName(): n.getPosition() for n in nodes}


def last_selected():
    selection = app.getSelectedNodes()
    return selection[-1].getScriptName() if selection else None


def toggle_upstream(node):
    click("NodeGraph", *node_center(node), modifiers="Ctrl+Shift")
    wait_idle()
    return selected_names()


# added to the selection: the nodes upstream, through the mask input too, each of them once, and not the nodes
# downstream or beside; the node already selected stays selected, and the clicked node is the last selected
opened = panels()
click("NodeGraph", *node_center(other))
got = toggle_upstream(merge)
added = names(gen, top, left, right, mask, merge, other)
check(got == added, "Ctrl+Shift+click on the Merge, with Other selected: %r, not %r" % (got, added))
check(last_selected() == merge.getScriptName(), "the last selected node is %r, not the Merge" % last_selected())
check(panels() == opened, "Ctrl+Shift+click opened a panel: %r" % sorted(panels() - opened))

# a drag of one of the selected nodes moves them all, in one undo step
before = positions()
steps = len(app.getUndoHistory())
x, y = node_center(left)
NatronGuiTest.drag("NodeGraph", x, y, x + 60, y + 40)
wait_idle()
after = positions()
for name in before:
    want_delta = (60, 40) if name in added else (0, 0)
    for i in (0, 1):
        check_close(after[name][i] - before[name][i], want_delta[i], 1, "%s moved in %s" % (name, "xy"[i]))
check(len(app.getUndoHistory()) == steps + 1,
      "the move of the selection is not one undo step: %r" % app.getUndoHistory())
undo()
check(positions() == before, "undo did not move the selection back: %r, not %r" % (positions(), before))

# removed from the selection, on a selected node: the node and the nodes upstream of it, not the other selected nodes
got = toggle_upstream(left)
want = names(right, mask, merge, other)
check(got == want, "Ctrl+Shift+click on the selected Left: %r, not %r" % (got, want))
got = toggle_upstream(merge)
check(got == ["Other"], "Ctrl+Shift+click on the selected Merge: %r, not ['Other']" % got)

# a node without input is added alone; a click on it again removes it
got = toggle_upstream(mask)
check(got == names(mask, other), "Ctrl+Shift+click on Mask, which has no input: %r" % got)
got = toggle_upstream(mask)
check(got == ["Other"], "Ctrl+Shift+click on the selected Mask: %r" % got)

# the release decides, from the selection before the press: a press with Ctrl, then Shift added before the release,
# adds and removes as a Ctrl+Shift+click does
for want in (names(mask, other), ["Other"]):
    x, y = node_center(mask)
    NatronGuiTest.penEvent("NodeGraph", "move", x, y, button="none", modifiers="Ctrl")
    NatronGuiTest.penEvent("NodeGraph", "press", x, y, button="left", modifiers="Ctrl")
    NatronGuiTest.penEvent("NodeGraph", "release", x, y, button="left", modifiers="Ctrl+Shift")
    wait_idle()
    check(selected_names() == want, "Ctrl press, Ctrl+Shift release on Mask: %r, not %r" % (selected_names(), want))

# a Ctrl+Shift+drag, away from the other nodes, moves only the node and selects only it, not the nodes upstream
before = positions()
x, y = node_center(below)
NatronGuiTest.drag("NodeGraph", x, y, x + 60, y + 200, modifiers="Ctrl+Shift")
wait_idle()
after = positions()
moved = sorted(name for name in before if after[name] != before[name])
check(moved == ["Below"], "Ctrl+Shift+drag of Below moved %r" % moved)
check(selected_names() == ["Below"], "Ctrl+Shift+drag of Below selected %r" % selected_names())
