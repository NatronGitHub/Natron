# Node Graph: a press on arrows that are all within the click tolerance drags the nearest one. The unconnected A
# input of a Merge is a short arrow that starts at its centre; with B connected to a node in nearly the same
# direction, both arrows pass within the tolerance of points of the A arrow. The arrow dragged was the first of a
# set ordered by address, any of them: dragging A sometimes reconnected B. Each of several Merges (their arrows at
# other addresses) gets its A dragged from such a point onto a node: A is connected, B is unchanged.
# Needs openfx-misc (Rectangle, Merge).
import math

import NatronGuiTest
from natrontest import *

RECTANGLE = "net.sf.openfx.Rectangle"
MERGE = "net.sf.openfx.MergePlugin"
for p in (RECTANGLE, MERGE):
    require_plugin(p)

TOLERANCE = 10.0  # the click tolerance of an arrow, in node graph units (kGraphicalContainerOffset in Edge.cpp)
COUNT = 6


def input_index(node, label):
    for i in range(node.getMaxInputCount()):
        if node.getInputLabel(i) == label:
            return i
    raise AssertionError("%s has no input %s" % (node.getScriptName(), label))


def distance_to_segment(p, line):
    (x1, y1), (x2, y2) = line
    dx, dy = x2 - x1, y2 - y1
    length2 = dx * dx + dy * dy
    t = 0.0 if length2 == 0 else max(0.0, min(1.0, ((p[0] - x1) * dx + (p[1] - y1) * dy) / length2))
    return math.hypot(p[0] - (x1 + t * dx), p[1] - (y1 + t * dy))


def inside(node, p, margin=2.0):
    x, y = node.getPosition()
    w, h = node.getSize()
    return x - margin <= p[0] <= x + w + margin and y - margin <= p[1] <= y + h + margin


def point_near_both(merge, a, b):
    """A point of the A arrow of merge, outside of the node, within the tolerance of the B arrow too."""
    line_a = NatronGuiTest.getEdgeLine(merge.getScriptName(), a)
    line_b = NatronGuiTest.getEdgeLine(merge.getScriptName(), b)
    check(line_a is not None and line_b is not None, "the arrows of %s are hidden" % merge.getScriptName())
    (x1, y1), (x2, y2) = line_a
    for i in range(100, 0, -1):
        t = i / 100.0
        p = (x1 + (x2 - x1) * t, y1 + (y2 - y1) * t)
        if not inside(merge, p) and distance_to_segment(p, line_b) < TOLERANCE - 2:
            return p
    raise AssertionError("no point of the A arrow of %s is near its B arrow: A %r, B %r"
                         % (merge.getScriptName(), line_a, line_b))


merges = []
for k in range(COUNT):
    merge = app.createNode(MERGE)
    merge.setPosition(600 * k, 400)
    merge.setScriptName("NearestMerge%d" % k)
    merges.append(merge)
a = input_index(merges[0], "A")
b = input_index(merges[0], "B")
wait_idle()
for k, merge in enumerate(merges):
    # the B source, 5 degrees from the direction of the unconnected A arrow
    app.selectNode(merge, True)
    wait_idle()
    (x1, y1), (x2, y2) = NatronGuiTest.getEdgeLine(merge.getScriptName(), a)
    angle = math.atan2(y2 - y1, x2 - x1) + math.radians(5)
    source = app.createNode(RECTANGLE)
    w, h = source.getSize()
    source.setPosition(x1 + 400 * math.cos(angle) - w / 2, y1 + 400 * math.sin(angle) - h / 2)
    check(merge.connectInput(b, source), "could not connect B of %s" % merge.getScriptName())
    target = app.createNode(RECTANGLE)
    target.setPosition(600 * k + 300, 700)
    wait_idle()

    app.selectNode(merge, True)  # its unconnected inputs show only when it is selected
    wait_idle()
    x0, y0 = point_near_both(merge, a, b)
    NatronGuiTest.drag("NodeGraph", x0, y0, *node_center(target))
    wait_idle()
    check(input_name(merge, b) == source.getScriptName(),
          "%s: the drag from A (%g, %g) moved B: B is %r, A is %r" % (merge.getScriptName(), x0, y0,
                                                                         input_name(merge, b), input_name(merge, a)))
    check(input_name(merge, a) == target.getScriptName(),
          "%s: the drag from A (%g, %g) did not connect A: %r" % (merge.getScriptName(), x0, y0, input_name(merge, a)))
