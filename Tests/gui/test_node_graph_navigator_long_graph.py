# Regression test for #2516 (https://github.com/NatronGitHub/Natron/issues/2516): the navigator of the node graph
# (the thumbnail of the whole graph in the bottom-right corner, shown when some nodes are out of the view) of a graph
# much taller than wide. A lower bound on the scale of the thumbnail made it less than a pixel wide: QPainter can't
# paint on an empty image, and each item of the graph then printed "QPainter::... Painter not active" warnings at each
# refresh (about 600,000 lines in gui.deep_graph_walks, a chain of 10000 nodes). Two nodes 900000 apart, with the view
# zoomed in on the first one, make the same thumbnail. A click in the navigator centres the view on the point of the
# graph under it: the thumbnail is centred in the navigator, and the click used to ignore that offset.
import math

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

top = dot("top", 0, 0)
bottom = dot("bottom", 0, 900000)
wait_idle()

# zoom in on the top node, so that the view is narrow in the graph: the bottom node is out of the view (the
# navigator is refreshed at each step)
NatronGuiTest.clearMessageLog()
x, y = node_center(top)
for _ in range(40):
    if NatronGuiTest.getVisibleRect()[2] < 300:
        break
    NatronGuiTest.wheelEvent("NodeGraph", x, y, 120)
    wait_idle()
width = NatronGuiTest.getVisibleRect()[2]
check(width < 300, "the view is still %g wide in the graph after zooming in" % width)
vx, vy, vw, vh = NatronGuiTest.getVisibleRect()
bx, by = node_center(bottom)
check(not (vy <= by <= vy + vh), "the bottom node is in the view %r: the navigator is not shown" % ((vx, vy, vw, vh),))

NatronGuiTest.penEvent("NodeGraph", "move", x, y, button="none")  # refreshes the navigator
wait_idle()
warnings = [m for m in NatronGuiTest.getMessageLog() if "QPainter" in m]
check(not warnings, "the navigator logged %d QPainter warnings, e.g. %r" % (len(warnings), warnings[:3]))

# A click in the navigator (the bottom-right fifth of the view each way, NATRON_NAVIGATOR_BASE_WIDTH/HEIGHT), at the
# middle of its width and 5% above its bottom: the thumbnail is the whole height of the navigator and one pixel wide
# at its centre, so the click is on the graph's column of nodes, near the bottom node. The view is then centred there.
nav = 0.2
click("NodeGraph", vx + vw * (1 - nav / 2), vy + vh * (1 - nav * 0.05))
vx, vy, vw, vh = NatronGuiTest.getVisibleRect()
cx, cy = vx + vw / 2, vy + vh / 2
tx, _ = node_center(top)
# A pixel of the thumbnail is the height of the graph (and of the view) over the navigator's height, a fifth of the
# view's: thousands of units, more on a smaller screen. Allow three pixels (the click is at the middle of the
# navigator, the column of nodes at the middle pixel of the thumbnail): ignoring the centring offset put the view half
# a navigator width (tens of pixels) to the right.
graph = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph" and w.isVisible())[0]
pixel = (by + vh) / math.ceil(graph.height() * nav)
tolerance = 3 * pixel
check(abs(cx - tx) < tolerance,
      "a click at the middle of the navigator centred the view at x=%g, the nodes are at x=%g (a pixel of the "
      "navigator is %g)" % (cx, tx, pixel))
check(cy > by / 2,
      "a click near the bottom of the navigator centred the view at y=%g, the bottom node is at y=%g" % (cy, by))

# The thumbnail is drawn where the navigator takes the clicks: a click on its first column (and row) is in the
# navigator, one a pixel left of it (or above it) is not. The size of the navigator is a fifth of the view's: drawn
# rounded down and clicked rounded up, the thumbnail was a pixel down and to the right of the clickable area, when a
# fifth of the size of the view was not a whole number of pixels. The view is made a size where it isn't, each way.
splitters = {}
child = graph
while child is not None and not child.isWindow():
    if isinstance(child.parentWidget(), QtWidgets.QSplitter):
        splitters.setdefault(child.parentWidget().orientation(), (child.parentWidget(), child))
    child = child.parentWidget()
for orientation, size in ((QtCore.Qt.Horizontal, graph.width), (QtCore.Qt.Vertical, graph.height)):
    check(orientation in splitters, "the node graph is in no %r splitter" % orientation)
    splitter, child = splitters[orientation]
    for _ in range(5):
        if size() % 5:
            break
        sizes = splitter.sizes()
        index = splitter.indexOf(child)
        sizes[index] += 1
        sizes[index - 1 if index else 1] -= 1  # a neighbour, whatever the number of panes in the splitter
        splitter.setSizes(sizes)
        wait_idle()
check(graph.width() % 5 and graph.height() % 5, "the node graph is %dx%d, a multiple of 5 pixels"
      % (graph.width(), graph.height()))
x, y = node_center(top)
NatronGuiTest.penEvent("NodeGraph", "move", x, y, button="none")  # refreshes the navigator
wait_idle()
items = [i for i in graph.scene().items() if isinstance(i, QtWidgets.QGraphicsPixmapItem) and i.isVisible()
         and i.flags() & QtWidgets.QGraphicsItem.ItemIgnoresTransformations]
check(len(items) == 1, "%d navigators shown" % len(items))
corner = graph.mapFromScene(items[0].scenePos())  # in the viewport, as the pen events
size = items[0].pixmap().size()
print("navigator at %r, %dx%d, in a %dx%d view" % (corner, size.width(), size.height(), graph.width(), graph.height()))
# the graph coordinates of a pixel of the viewport (NodeGraph pen events take those of the root group, and
# getWidgetPosition() gives the coordinates in the view, around its viewport)
frame = graph.viewport().mapTo(graph, QtCore.QPoint(0, 0))


def click_pixel(px, py):
    """Click at the pixel (px, py) of the viewport, with the top node selected; whether the click was in the navigator,
    which keeps the selection (a click on the background deselects the nodes; one in the navigator moves the view,
    but not at the edge of the scene)."""
    # from the corners of the view: two points far away (whole pixels) would give a scale off by thousands of pixels
    vx, vy, vw, vh = NatronGuiTest.getVisibleRect()
    x0, y0 = NatronGuiTest.getWidgetPosition("NodeGraph", vx, vy)[:2]
    x1, y1 = NatronGuiTest.getWidgetPosition("NodeGraph", vx + vw, vy + vh)[:2]
    app.selectNode(top, True)
    wait_idle()
    click("NodeGraph", vx + (px + frame.x() - x0) * vw / (x1 - x0), vy + (py + frame.y() - y0) * vh / (y1 - y0))
    return selected_names() == ["top"]


inside = (corner.x() + size.width() // 2, corner.y() + size.height() // 2)
for what, (px, py), expected in (("its first column", (corner.x(), inside[1]), True),
                                 ("left of it", (corner.x() - 1, inside[1]), False),
                                 ("its first row", (inside[0], corner.y()), True),
                                 ("above it", (inside[0], corner.y() - 1), False)):
    check(click_pixel(px, py) == expected, "a click at (%d, %d), %s, is %sin the navigator drawn at %r, %dx%d"
          % (px, py, what, "not " if expected else "", corner, size.width(), size.height()))
