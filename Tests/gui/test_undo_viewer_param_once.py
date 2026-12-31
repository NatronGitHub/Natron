# Regression test: a plug-in's change of a parameter that is also shown in the viewer's toolbar makes one undo command,
# as for any other parameter. The parameter has two KnobGuis, one in the settings panel and one in the viewer, and
# both pushed an undo command for each change that the plug-in made from its overlay: an edit block that sets keys made
# two undo steps, the second with the same parameter listed twice (once for each KnobGui), and an overlay's setValue
# outside an edit block made twice as many steps as for a parameter shown only in the panel. The overlay of
# net.natron.test.ManyKeysViewer (Tests/OfxTestPlugin/NatronTestPluginManyKeys.cpp), whose "p0" is in the viewer's
# toolbar, sets a key of its first "count" parameters when K is pressed and deletes them when L is pressed, each in one
# edit block, and sets "p0" to (2, 3) outside an edit block when J is pressed; net.natron.test.ManyKeysSmall, the same
# plug-in without a parameter in the viewer, gives the number of undo steps expected for J.
import NatronGuiTest
from natrontest import *

VIEWER = "net.natron.test.ManyKeysViewer"
SMALL = "net.natron.test.ManyKeysSmall"
COUNT = 3
require_plugin(GENERATOR)
require_plugin(VIEWER)
require_plugin(SMALL)


def stack(node):
    """The index and the commands of the undo stack of the settings panel of node."""
    s = NatronGuiTest.getUndoStack(node)
    return s["index"], s["commands"]


def press(key):
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()


viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
v = app.getViewer("Viewer1")


def show(plugin):
    """A node of plugin after the Generator, in the viewer, with its settings panel open and its overlay focused."""
    node = app.createNode(plugin)
    check(node is not None, "createNode(%s) failed" % plugin)
    check(node.connectInput(0, gen), "the input of %s was connected already" % plugin)
    # connectInput() returns False if the input is connected already: the viewer would show another node
    viewer.disconnectInput(0)
    check(viewer.connectInput(0, node), "the viewer's input was connected already")
    node.getParam("count").setValue(COUNT)  # from Python: not on the undo stack
    open_settings_panel(node)
    fit_viewer()
    # the mouse over the viewer gives it the keyboard focus, and the overlay its GainFocus
    cx, cy = rod_center(gen)
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
    wait_idle()
    v.seek(1)
    wait_idle()
    return node


def steps(node, key):
    """The number of undo steps that the key makes."""
    index0 = stack(node)[0]
    press(key)
    return stack(node)[0] - index0


# the number of steps of an overlay's setValue of a parameter shown only in the panel
small = show(SMALL)
expected_j = steps(small, "J")
check(expected_j == 1, "J on %s made %d undo steps, not 1" % (SMALL, expected_j))
sp0 = small.getParam("p0")
check((sp0.getValue(0), sp0.getValue(1)) == (2.0, 3.0), "J set %r" % ((sp0.getValue(0), sp0.getValue(1)),))
print("J on %s: %d steps" % (SMALL, expected_j))
close_settings_panel(small)

node = show(VIEWER)
p0 = node.getParam("p0")
# the panel's two fields of p0 and the viewer's two
fields = len(param_widgets("p0", "SpinBox"))
print("p0 has %d fields" % fields)
check(fields == 4, "p0 has %d fields, not 2 in the panel and 2 in the viewer's toolbar" % fields)
params = [node.getParam("p%d" % i) for i in range(COUNT)]


def values():
    """The set of the values of the parameters at frame 1."""
    return set(p.getValueAtTime(1, d) for p in params for d in range(2))


n = steps(node, "K")
print("K: %d steps, panel %r" % (n, stack(node)))
check(values() == {1.0}, "K set %r" % (values(),))
check(n == 1, "K, one edit block, made %d undo steps, not 1" % n)
undo("Viewer1")
check(values() == {0.0}, "one undo of K left %r" % (values(),))
redo("Viewer1")
check(values() == {1.0}, "the redo of K gave %r" % (values(),))
n = steps(node, "L")
print("L: %d steps, panel %r" % (n, stack(node)))
check(all(p.getNumKeys(d) == 0 for p in params for d in range(2)), "L left keys")
check(n == 1, "L, one edit block, made %d undo steps, not 1" % n)
undo("Viewer1")
check(values() == {1.0} and all(p.getNumKeys(d) == 1 for p in params for d in range(2)),
      "one undo of L left %r" % (values(),))
redo("Viewer1")

v.seek(5)  # no key there
wait_idle()
before = (p0.getValueAtTime(5, 0), p0.getValueAtTime(5, 1))
n = steps(node, "J")
print("J: %d steps, panel %r" % (n, stack(node)))
after = (p0.getValueAtTime(5, 0), p0.getValueAtTime(5, 1))
check(after == (2.0, 3.0), "J set %r" % (after,))
check(n == expected_j, "J made %d undo steps, not %d as for a parameter shown only in the panel" % (n, expected_j))
for _ in range(n):
    undo("Viewer1")
after = (p0.getValueAtTime(5, 0), p0.getValueAtTime(5, 1))
check(after == before, "the undo of J left %r, not %r" % (after, before))
