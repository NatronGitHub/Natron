# Regression test for #2296: the search of a node for its overlay visits each upstream node once, so that drawing
# the overlay and giving it a pen event take a time linear in the number of nodes, and still find the node (and
# apply its transform) whatever the order of the inputs. To draw the overlay of a node, or to give it a pen event,
# the viewer looks for the node upstream (to apply the transforms and the time offsets of the nodes in between).
# The search tried every path: a node whose inputs meet again upstream was searched once per path, so that each
# level of the ladder below doubled the time, even for a node that is not upstream at all (any node with an open
# settings panel). With 40 levels there are 2^40 paths: without the list of the nodes already visited, this test
# does not end (ctest stops it at its timeout).
import time

import NatronGuiTest
from natrontest import *

DRAG = "net.natron.test.OverlayDrag"
TWO_INPUTS = "net.natron.test.MultiPAR"  # inputs Source and B
LEVELS = 40
require_plugin(GENERATOR)
require_plugin(DRAG)
require_plugin(TWO_INPUTS)

viewer = viewer_node(app)


def two_inputs(a, b):
    n = app.createNode(TWO_INPUTS)
    check(n is not None, "createNode(%s) failed" % TWO_INPUTS)
    check(n.getMaxInputCount() >= 2, "%s has %d inputs" % (TWO_INPUTS, n.getMaxInputCount()))
    for i in range(n.getMaxInputCount()):
        n.disconnectInput(i)
    check(n.connectInput(0, a) and n.connectInput(1, b), "could not connect the inputs of %s" % n.getScriptName())
    return n


# a ladder: both inputs of each node come from the node above
ladder = app.createNode(GENERATOR)
for level in range(LEVELS):
    ladder = two_inputs(ladder, ladder)

# a node with an overlay, which is not upstream of the ladder
gen = app.createNode(GENERATOR)
node = app.createNode(DRAG)
check(node is not None, "createNode(%s) failed" % DRAG)
for i in range(node.getMaxInputCount()):
    node.disconnectInput(i)
node.connectInput(0, gen)
x = node.getParam("x")
cx, cy = rod_center(gen)

# the node behind the ladder, in the two orders of the inputs: it is found after the ladder was searched in vain
# (and remembered as such), or before the ladder is searched
first = two_inputs(node, ladder)
second = two_inputs(ladder, node)
both = two_inputs(first, second)


def drag_with_viewer_on(top, what, found):
    viewer.disconnectInput(0)  # connectInput() does nothing on a connected input
    check(viewer.connectInput(0, top), "could not connect the viewer, for %s" % what)
    wait_idle(120.0)
    fit_viewer()
    before = x.getValue()
    start = time.monotonic()
    NatronGuiTest.drag("Viewer1", cx, cy, cx + 200, cy, steps=10)
    wait_idle()
    print("%s: %.1f s, x = %r" % (what, time.monotonic() - start, x.getValue()))
    if found:
        check_close(x.getValue(), cx + 200, 10.0, "x after a drag of the overlay, with %s" % what)
        NatronGuiTest.sendKey("Viewer1", "Ctrl+Z")
        wait_idle()
        check(x.getValue() == before, "x after the undo of the drag, with %s: %r" % (what, x.getValue()))
    else:
        check(x.getValue() == before, "the overlay of a node that is not upstream of the viewer was dragged, with %s: x = %r" % (what, x.getValue()))


# the overlay of a node is searched, drawn and given the pen while its settings panel is open
open_settings_panel(node)

# the node is not upstream of the viewer: there is nothing to find, after one visit of each node of the ladder
drag_with_viewer_on(ladder, "the viewer on the ladder", False)
# the node is upstream
drag_with_viewer_on(node, "the viewer on the node", True)
drag_with_viewer_on(first, "the viewer on (node, ladder)", True)
drag_with_viewer_on(second, "the viewer on (ladder, node)", True)
drag_with_viewer_on(both, "the viewer on ((node, ladder), (ladder, node))", True)
drag_with_viewer_on(ladder, "the viewer on the ladder again", False)
