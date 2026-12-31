# Regression test: the undo and the redo of a plug-in's edit that set keys of several 2D parameters report each
# parameter's change to the plug-in once, after the whole edit is undone or redone. They reported each dimension of each
# parameter as soon as it was undone, so that the plug-in's kOfxActionInstanceChanged saw a point with x back to its old
# value and y still keyed, and points already undone next to points not undone yet: a warp grid then took the undo
# for an edit of its points. In the viewer, the overlay of net.natron.test.ManyKeys
# (Tests/OfxTestPlugin/NatronTestPluginManyKeys.cpp) sets a key of its first "count" parameters to (1, 1) when K is
# pressed, and deletes their keys when L is pressed, each in one edit block; with "check" set, its instanceChanged
# counts the changes it sees, and those where a parameter's two dimensions differ ("ManyKeys.mixed") or where the
# parameters differ from each other ("ManyKeys.partial").
import NatronGuiTest
from natrontest import *

MANY = "net.natron.test.ManyKeys"
COUNT = 20
require_plugin(GENERATOR)
require_plugin(MANY)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
node = app.createNode(MANY)
check(node is not None, "createNode(%s) failed" % MANY)
node.connectInput(0, gen)
viewer.connectInput(0, node)
# from Python: not on the undo stack
node.getParam("count").setValue(COUNT)
node.getParam("check").setValue(1)
open_settings_panel(node)
fit_viewer()
params = [node.getParam("p%d" % i) for i in range(COUNT)]
# the mouse over the viewer gives it the keyboard focus, and the overlay its GainFocus
cx, cy = rod_center(gen)
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
wait_idle()
v = app.getViewer("Viewer1")
v.seek(1)
wait_idle()


def values():
    """The set of the values of the parameters at frame 1."""
    return set(p.getValueAtTime(1, d) for p in params for d in range(2))


def step(what, run, expected):
    """Runs the edit what (run()), checks the values that it gives, and that the plug-in saw the change of each
    parameter, always the whole edit made."""
    for name in ("ManyKeys.changed", "ManyKeys.mixed", "ManyKeys.partial"):
        set_test_plugin_counter(name, 0)
    run()
    changed = test_plugin_counter("ManyKeys.changed")
    mixed = test_plugin_counter("ManyKeys.mixed")
    partial = test_plugin_counter("ManyKeys.partial")
    print("%s: values %r, %d changes reported, %d with a parameter half changed, %d with the parameters partly changed"
          % (what, values(), changed, mixed, partial))
    check(values() == {expected}, "%s: the values at frame 1 are %r, not %r" % (what, values(), expected))
    check(mixed == 0, "%s: in %d of %d changes, the plug-in saw a parameter with one dimension changed and not the other"
          % (what, mixed, changed))
    check(partial == 0, "%s: in %d of %d changes, the plug-in saw some parameters changed and others not"
          % (what, partial, changed))
    check(changed == COUNT, "%s: the plug-in saw %d changes, not one for each of the %d parameters"
          % (what, changed, COUNT))


def press(key):
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()


press("K")
check(values() == {1.0}, "K set %r" % (values(),))
step("the undo of K", lambda: undo("Viewer1"), 0.0)
step("its redo", lambda: redo("Viewer1"), 1.0)
press("L")
check(values() == {0.0}, "L left %r" % (values(),))
step("the undo of L", lambda: undo("Viewer1"), 1.0)
step("its redo", lambda: redo("Viewer1"), 0.0)
