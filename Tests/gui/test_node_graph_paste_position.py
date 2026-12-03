"""Pasted nodes are centered under the mouse (node graph, #2316).

Edit > Paste (Ctrl+V) puts the pasted nodes so that the center of their bounding box is under the mouse. Up to
Natron 2.5, the bounding box ended at the left and top edges of the rightmost and lowest nodes instead of their right
and bottom edges, so the nodes landed off centre, by half the size of a single pasted node.

The test pastes, at the same mouse position, a small and a large backdrop: the centers of the pasted nodes must be
the same point (they differed by half the difference of their sizes). The positions of the nodes are in the
coordinates of the graph's root, which the test does not need to know.
"""
from natrontest import *

import NatronGuiTest

QtCore, QtGui, QtWidgets = qt_modules()

graphs = [w for w in QtWidgets.QApplication.allWidgets() if w.metaObject().className() == "Natron::NodeGraph"]
check(len(graphs) == 1, "found %d node graphs" % len(graphs))
graph_name = graphs[0].objectName()


def pasted_center(width, height, mouse):
    """Copies a backdrop of size width x height, pastes it with the mouse at mouse (in the graph); returns the center
    of the pasted backdrop, and deletes both."""
    node = app.createNode("fr.inria.built-in.BackDrop")
    check(node is not None, "cannot create a backdrop")
    node.setSize(width, height)
    node.setPosition(0, 0)
    wait_idle()
    app.clearSelection()
    app.selectNode(node, True)
    app.copySelectedNodes()
    before = set(n.getScriptName() for n in app.getChildren())
    NatronGuiTest.penEvent(graph_name, "move", mouse[0], mouse[1], "none")  # the mouse position of the paste
    app.pasteNodes()
    wait_idle()
    new = [n for n in app.getChildren() if n.getScriptName() not in before]
    check(len(new) == 1, "the paste created %d nodes" % len(new))
    x, y = new[0].getPosition()
    w, h = new[0].getSize()
    check(abs(w - width) < 1 and abs(h - height) < 1, "the pasted backdrop is %gx%g, not %gx%g" % (w, h, width, height))
    for n in (node, new[0]):
        n.destroy()
    wait_idle()
    return (x + w / 2., y + h / 2.)


g = graphs[0]
mouse = (g.width() // 2, g.height() // 2)
small = pasted_center(100, 50, mouse)
large = pasted_center(400, 200, mouse)
print("centers of the pasted nodes: %r (100x50) and %r (400x200)" % (small, large))
check(abs(small[0] - large[0]) < 2 and abs(small[1] - large[1]) < 2,
      "the pasted nodes are not centered on the same point under the mouse: %r and %r" % (small, large))
print("pasted nodes are centered under the mouse")
