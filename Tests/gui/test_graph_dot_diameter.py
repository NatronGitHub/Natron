# Node Graph: the diameter of the Dots is a preference (#242, https://github.com/NatronGitHub/Natron/issues/242: some
# want them smaller, some bigger, for example to grab them when zoomed out), 15 pixels by default (the old size). A
# change redraws the existing Dots at once, and the new ones, around the centre that a Dot has with the standard
# diameter (15): the position and the size (getSize()) stay those of a standard Dot, so that position + size / 2 stays
# the centre. That the drawn disk is around that centre is checked through the link ends (on its circle, whatever
# their direction) and through clicks on both sides of the centre, inside the bigger disk but outside the old one
# (a disk drawn from the top left corner fails both). Whether a Dot is inside a Backdrop, and moves with it, is
# decided with its standard box too: a Dot 3 pixels inside the edge of a Backdrop moves with it at diameter 30,
# although its drawn disk crosses the edge.
import math

import NatronGuiTest
from natrontest import *

pref = natron.getSettings().getParam("dotDiameter")
check(pref is not None, "no dotDiameter preference")
check(pref.getDefaultValue() == 15, "the default Dot diameter is %r, not 15" % pref.getDefaultValue())

a = dot("A", 0, 0)
b = dot("B", 0, 300)
b.connectInput(0, a)
f = dot("F", 300, 0)
d = dot("D", 600, 300)  # its link from F is at 45 degrees
d.connectInput(0, f)
app.clearSelection()
wait_idle()
w15, h15 = a.getSize()
bd = app.createNode("fr.inria.built-in.BackDrop")
check(bd is not None, "createNode(BackDrop) failed")
bd.setPosition(2000, 0)
bd.setSize(400, 300)
inside = dot("Inside", 2000 + 400 - w15 - 3, 100)  # its standard box 3 pixels inside the right edge
app.clearSelection()
wait_idle()
check(w15 > 0 and w15 == h15, "a Dot is %r x %r" % (w15, h15))


def link_end(node):
    """The end of the link of node at node (its own end: the arrow head on its border)."""
    return NatronGuiTest.getEdgeLine(node.getScriptName(), 0)[0]


try:
    pref.set(30)
    wait_idle()
    for n in (a, b, d, dot("C", 300, 600)):
        check(n.getSize() == (w15, h15), "%s is %r with a diameter of 30, not the standard size" %
              (n.getScriptName(), n.getSize()))
    check(a.getPosition() == (0.0, 0.0), "A moved: %r" % (a.getPosition(),))
    # the links end on the circle of the bigger Dots (radius about w15), vertically and at 45 degrees
    for n, what in ((b, "vertical"), (d, "45-degree")):
        x, y = link_end(n)
        cx, cy = node_center(n)
        r = math.hypot(x - cx, y - cy)
        check(abs(r - w15) <= 1.5, "the %s link ends at %r, %.1f from the centre %r of %s, not on its circle (%r)" %
              (what, (x, y), r, (cx, cy), n.getScriptName(), w15))
    x, y = link_end(b)
    check(abs(x - node_center(b)[0]) < 1, "the vertical link end at B is %r" % ((x, y),))
    # a click inside the bigger Dot but outside the old one selects it, on both sides of the centre
    cx, cy = node_center(a)
    for side in (1, -1):
        app.clearSelection()
        wait_idle()
        click("NodeGraph", cx + side * 0.8 * w15, cy)
        wait_idle()
        check(selected_names() == ["A"], "a click inside the bigger A, at %+.1f from its centre: %r"
              % (side * 0.8 * w15, selected_names()))
    # a drag of the Backdrop by its header moves the Dot inside it, whatever the diameter
    app.clearSelection()
    wait_idle()
    bx, by = bd.getPosition()
    ix, iy = inside.getPosition()
    NatronGuiTest.drag("NodeGraph", bx + 200, by + 5, bx + 200, by + 55, steps=10)
    wait_idle()
    check(bd.getPosition() == (bx, by + 50), "the Backdrop drag moved it to %r, from %r" % (bd.getPosition(), (bx, by)))
    check(inside.getPosition() == (ix, iy + 50), "the Dot inside the Backdrop is at %r after the drag, not %r"
          % (inside.getPosition(), (ix, iy + 50)))
finally:
    pref.set(15)
wait_idle()
check(a.getSize() == (w15, h15), "A is %r after the default is back" % (a.getSize(),))
x, y = link_end(d)
r = math.hypot(x - node_center(d)[0], y - node_center(d)[1])
check(abs(r - w15 / 2.0) <= 1.5, "the 45-degree link ends %.1f from the centre of D at the default diameter" % r)
