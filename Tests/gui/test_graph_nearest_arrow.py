# Node Graph: a press on arrows that are all within the click tolerance drags the nearest one. The unconnected A
# input of a Merge is a short arrow that starts at its centre; with B connected to a node in nearly the same
# direction, both arrows pass within the tolerance of points of the A arrow. The arrow dragged was the first of a
# set ordered by address, any of them: dragging A sometimes reconnected B. Each of several Merges (their arrows at
# other addresses) gets its A dragged from such a point onto a node: A is connected, B is unchanged.
# The same for a node dropped (Ctrl+drag) where two connections cross it: it was inserted into the connection of the
# first node by address that had one, not into the nearest one. A NoOp is dropped next to each of two parallel
# connections, both crossing it, and is inserted into the nearer one, whichever of the two was created first. A node
# dropped onto two overlapping nodes (Ctrl+Shift+drag), which creates a Merge, merges with the nearer one.
# Needs openfx-misc (Rectangle, Merge, NoOp).
import math

import NatronGuiTest
from natrontest import *

RECTANGLE = "net.sf.openfx.Rectangle"
MERGE = "net.sf.openfx.MergePlugin"
NOOP = "net.sf.openfx.NoOpPlugin"
for p in (RECTANGLE, MERGE, NOOP):
    require_plugin(p)

TOLERANCE = 10.0  # the click tolerance of an arrow, in node graph units (kGraphicalContainerOffset in Edge.cpp)
COUNT = 6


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


give_graph_room()  # room for the nodes and the drags on a small screen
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


# A node dropped between two parallel vertical connections (Dot to Dot), nearer to one of them, both within the
# rectangle of the node: it is inserted into the nearer one. Each order of creation of the two connections, each one
# the nearer.
for n in app.getChildren():
    n.destroy()
app.clearSelection()
wait_idle()
probe = app.createNode(NOOP)
w, h = probe.getSize()
probe.destroy()
SPACING = 0.4 * w  # the distance between the two connections; the node is dropped at SPACING / 4 from the nearer one
X0, Y0 = w, 50.0  # the left connection, its top
vx, vy, vw, vh = NatronGuiTest.getVisibleRect()
check(vx <= X0 - w and vy <= Y0 - h / 2 and vx + vw >= X0 + SPACING + 4 * w and vy + vh >= Y0 + 400 + h,
      "the node graph does not show the drop area: visible %r" % ((vx, vy, vw, vh),))
case = 0
for order in (("Left", "Right"), ("Right", "Left")):
    for nearer in ("Left", "Right"):
        case += 1
        what = "connections created %s first, dropped nearer to %s" % (order[0], nearer)
        tops, bottoms = {}, {}
        for side in order:
            x = X0 if side == "Left" else X0 + SPACING
            tops[side] = dot("Top%s%d" % (side, case), x, Y0)
            bottoms[side] = dot("Bottom%s%d" % (side, case), x, Y0 + 400)
            check(bottoms[side].connectInput(0, tops[side]), "%s: could not connect %s" % (what, side))
        dropped = app.createNode(NOOP)
        dropped.setScriptName("Dropped%d" % case)
        dropped.setPosition(X0 + SPACING + 2 * w, Y0 + 200)
        app.clearSelection()
        wait_idle()
        (xl, y1), (_, y2) = node_center(tops["Left"]), node_center(bottoms["Left"])
        xr = node_center(tops["Right"])[0]
        tx = xl + SPACING / 4 if nearer == "Left" else xr - SPACING / 4
        NatronGuiTest.drag("NodeGraph", *(node_center(dropped) + (tx, (y1 + y2) / 2.0)), steps=20, modifiers="Ctrl")
        wait_idle()
        other = "Right" if nearer == "Left" else "Left"
        check(input_name(bottoms[nearer], 0) == dropped.getScriptName() and
              input_name(dropped, 0) == tops[nearer].getScriptName(),
              "%s: not inserted into the nearer connection: %s<-%r, %s<-%r"
              % (what, bottoms[nearer].getScriptName(), input_name(bottoms[nearer], 0), dropped.getScriptName(),
                 input_name(dropped, 0)))
        check(input_name(bottoms[other], 0) == tops[other].getScriptName(),
              "%s: the other connection changed: %s<-%r" % (what, bottoms[other].getScriptName(),
                                                           input_name(bottoms[other], 0)))
        for n in [dropped] + list(tops.values()) + list(bottoms.values()):
            n.destroy()
        wait_idle()


# A node dropped onto two nodes (Ctrl+Shift+drag), both within its rectangle, nearer to one of them: the Merge that
# the drop creates has the dropped node on A and the nearer node on B. Each order of creation, each one the nearer.
OVERLAP_SHIFT = 0.6 * w  # the right node is this far right of the left one; the drop is 0.15 w from the nearer one
for order in (("Left", "Right"), ("Right", "Left")):
    for nearer in ("Left", "Right"):
        case += 1
        what = "Ctrl+Shift drop, nodes created %s first, nearer to %s" % (order[0], nearer)
        targets = {}
        for side in order:
            targets[side] = app.createNode(NOOP)
            targets[side].setScriptName("Target%s%d" % (side, case))
            targets[side].setPosition(X0 if side == "Left" else X0 + OVERLAP_SHIFT, Y0 + 200)
        dropped = app.createNode(NOOP)
        dropped.setScriptName("Dropped%d" % case)
        dropped.setPosition(X0 + OVERLAP_SHIFT + 2 * w, Y0)
        app.clearSelection()
        wait_idle()
        cx, cy = node_center(targets[nearer])
        tx = cx + 0.15 * w if nearer == "Left" else cx - 0.15 * w
        before = set(n.getScriptName() for n in app.getChildren())
        NatronGuiTest.drag("NodeGraph", *(node_center(dropped) + (tx, cy)), steps=20, modifiers="Ctrl+Shift")
        wait_idle()
        merges = [n for n in app.getChildren() if n.getScriptName() not in before and n.getPluginID() == MERGE]
        check(len(merges) == 1, "%s: the drop created the Merges %r" % (what, [n.getScriptName() for n in merges]))
        a_in, b_in = input_index(merges[0], "A"), input_index(merges[0], "B")
        check(input_name(merges[0], b_in) == targets[nearer].getScriptName() and
              input_name(merges[0], a_in) == dropped.getScriptName(),
              "%s: merged with the farther node: B<-%r, A<-%r" % (what, input_name(merges[0], b_in),
                                                                  input_name(merges[0], a_in)))
        for n in app.getChildren():
            n.destroy()
        wait_idle()
