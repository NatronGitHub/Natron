# Node Graph, right-click menu (#2981, https://github.com/NatronGitHub/Natron/issues/2981): a node created from the
# plug-in menus at its end goes where the menu was opened, as with the Tab dialog. It used to go to the centre of the
# view, as from the toolbar, which has the same menus. With a node selected, it is still placed below that node and
# connected to it.
import NatronGuiTest
from natrontest import *


def create_from_menu(x, y):
    """Right-click at (x, y) in the node graph and choose Other > Dot; return the node created."""
    before = set(n.getScriptName() for n in app.getChildren())
    NatronGuiTest.setDialogAnswers(["Other/Dot"])
    click("NodeGraph", x, y, button="right")
    created = [n for n in app.getChildren() if n.getScriptName() not in before]
    check([n.getPluginID() for n in created] == [DOT], "the menu created %r" % [n.getPluginID() for n in created])
    return created[0]


left, top, width, height = NatronGuiTest.getVisibleRect()
for fx, fy in ((0.2, 0.25), (0.8, 0.7)):
    x, y = left + width * fx, top + height * fy
    app.clearSelection()
    dot = create_from_menu(x, y)
    cx, cy = node_center(dot)
    check(abs(cx - x) < 50 and abs(cy - y) < 50,
          "the menu opened at (%g, %g) created the Dot at (%g, %g)" % (x, y, cx, cy))

# with a node selected: below it, connected to it
app.clearSelection()
app.selectNode(dot, True)
wait_idle()
below = create_from_menu(left + width * 0.2, top + height * 0.6)
check(input_name(below, 0) == dot.getScriptName(), "the new Dot is connected to %r" % input_name(below, 0))
check(abs(node_center(below)[0] - node_center(dot)[0]) < 50 and node_center(below)[1] > node_center(dot)[1],
      "the new Dot is at %r, not below %r" % (node_center(below), node_center(dot)))
