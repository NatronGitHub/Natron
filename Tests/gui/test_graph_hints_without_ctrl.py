# Node Graph: with the "Connection hints without Ctrl" preference (#175,
# https://github.com/NatronGitHub/Natron/issues/175), a node dragged onto a connection shows the connection hint and
# is inserted into it when released, without Ctrl held. Off by default: the drag only moves the node (with Ctrl it is
# inserted, which gui.graph_insert_extract tests).
import NatronGuiTest
from natrontest import *

pref = natron.getSettings().getParam("connectionHintsWithoutModifier")
check(pref is not None, "no connectionHintsWithoutModifier preference")
check(pref.getDefaultValue() is False, "connectionHintsWithoutModifier is on by default")
give_graph_room()  # room for the nodes and the drags on a small screen
# the Viewer node is at the centre of the view when the project opens: on a small screen, where C1 is dropped
viewer_node(app).setPosition(200, 500)


def drop_on_connection(case):
    """Drag a new Dot C onto the middle of the connection A -> B, without Ctrl; return the input of B."""
    a = dot("A%d" % case, 400 * case, 0)
    b = dot("B%d" % case, 400 * case, 400)
    c = dot("C%d" % case, 400 * case + 200, 200)
    b.connectInput(0, a)
    app.clearSelection()
    wait_idle()
    (x1, y1), (x2, y2) = node_center(a), node_center(b)
    NatronGuiTest.drag("NodeGraph", *node_center(c), (x1 + x2) / 2.0, (y1 + y2) / 2.0, steps=20)
    wait_idle()
    return input_name(b, 0)


check(drop_on_connection(0) == "A0", "the preference off, the drop without Ctrl inserted C0")
try:
    pref.set(True)
    check(drop_on_connection(1) == "C1", "the preference on, the drop without Ctrl did not insert C1: B1 <- %r"
          % input_name(app.getNode("B1"), 0))
    check(input_name(app.getNode("C1"), 0) == "A1", "C1 <- %r" % input_name(app.getNode("C1"), 0))
finally:
    pref.set(False)
