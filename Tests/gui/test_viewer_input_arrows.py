# Node Graph (#2980, https://github.com/NatronGitHub/Natron/issues/2980): the arrows of the Viewer's inputs that it
# doesn't show are dashed. The first input connected becomes both A and B, and B is only shown with a compositing
# operator (wipe...): without one, its arrow must be dashed when another input is shown as A. Checked with three nodes
# connected one after the other, the number keys (in the viewer, they turn the wipe on when A and B differ: the
# Preferences' "Automatically enable wipe", on by default), the wipe (W), Shift+number and the A and B menus. The solid arrows are
# not faded as those of optional inputs.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
nodes = [app.createNode(GENERATOR) for _ in range(3)]
x, y = viewer.getPosition()
for i, node in enumerate(nodes):
    node.setPosition(x + (i - 1) * 200, y - 200)


def check_solid(expected, what):
    """Record a failure unless the solid arrows of the connected inputs are those of expected, and none is faded."""
    wait_idle()
    got = [i for i in range(len(nodes))
           if viewer.getInput(i) is not None and not NatronGuiTest.isEdgeDashed("Viewer1", i)]
    print("%s: A %d, B %d, solid arrows %r" % (what, v.getAInput(), v.getBInput(), got))
    faded = [i for i in got if NatronGuiTest.isEdgeFaded("Viewer1", i)]
    if faded:
        failures.append("%s: the arrows of inputs %r are faded" % (what, faded))
    if got != expected:
        failures.append("%s: the solid arrows are those of inputs %r, expected %r" % (what, got, expected))


failures = []

# each node connected is shown as A
for i, node in enumerate(nodes):
    viewer.connectInput(i, node)
    check_solid([i], "input %d connected" % (i + 1))

# the number keys change A (with a node selected, they connect it)
app.clearSelection()
# B stays the first input connected: the 2 key turns the wipe on, which shows B too
for i, expected in ((1, [0, 1]), (0, [0]), (2, [0, 2])):
    NatronGuiTest.sendKey("Viewer1", str(i + 1))
    check_solid(expected, "the %d key" % (i + 1))

# W: the wipe off, A only; W again: B (the first input connected) too
NatronGuiTest.sendKey("Viewer1", "W")
check_solid([2], "W (turns the wipe off)")
NatronGuiTest.sendKey("Viewer1", "W")
check_solid([0, 2], "W (turns it on)")

# Shift+2: input 2 as B, with a wipe
NatronGuiTest.sendKey("Viewer1", "Shift+2")
check_solid([1, 2], "Shift+2")

# the menus of the viewer
choose("viewerInputB", nodes[0].getScriptName())
check_solid([0, 2], "the B menu")
choose("viewerCompositing", " - ")
check_solid([2], "' - ' in the compositing menu")
choose("viewerInputA", nodes[1].getScriptName())
check_solid([1], "the A menu")

check(not failures, "; ".join(failures))
