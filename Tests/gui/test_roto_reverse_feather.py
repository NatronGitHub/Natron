# Reverse Selected Item(s) Feather, in the right-click menu of a Roto shape (#91): every feather point of the selected
# shapes goes to the other side of its control point, at each keyframe and at the same distance: an outward feather
# becomes an inward one, and the reverse; the shape itself does not move. One undo step (Ctrl+Z), which is redone, and the
# rendered alpha follows. The Feather parameter, 0 in the first part, is negated in the same undo step: a feather w + d
# pixels wide outside, w from the feather points and d from Feather, becomes one w + d pixels wide inside.
import NatronGuiTest
from natrontest import *

ROTO = "fr.inria.built-in.Roto"
REVERSE = "Reverse Selected Item(s) Feather"
require_plugin(GENERATOR)
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTO)
roto.connectInput(0, gen)
viewer.connectInput(0, roto)
open_settings_panel(roto)
give_viewer_room()  # room for the image and the overlays on a small screen
fit_viewer()
v = app.getViewer("Viewer1")
context = roto.getRotoContext()
cx, cy = rod_center(gen)


def seek(frame):
    v.seek(frame)
    wait_idle()
    check(app.timelineGetTime() == frame, "seek(%d): the current frame is %d" % (frame, app.timelineGetTime()))


def points(curve, frame):
    """The control points of curve at frame, with their tangents: x, y, left x, left y, right x, right y."""
    return [tuple(curve.getControlPointPosition(i, frame)) for i in range(curve.getNumControlPoints())]


def offsets(curve, frame):
    """What each feather point of curve, and its tangents, are off its control point at frame."""
    return [tuple(f - p for f, p in zip(curve.getFeatherPointPosition(i, frame), point))
            for i, point in enumerate(points(curve, frame))]


def state():
    return [(points(square, f), offsets(square, f)) for f in FRAMES]


def flat(s):
    return [x for frame in s for part in frame for point in part for x in point]


def same_state(a, b):
    a, b = flat(a), flat(b)
    return len(a) == len(b) and all(abs(x - y) < 1e-6 for x, y in zip(a, b))


def reversed_state(s):
    """The state s with the feather reversed."""
    return [(p, [tuple(-x for x in o) for o in offs]) for p, offs in s]


def choose_reverse(x, y):
    """A right click on the outline of a shape at (x, y), and the item of its menu."""
    NatronGuiTest.setDialogAnswers([REVERSE])
    NatronGuiTest.penEvent("Viewer1", "move", x, y, "none")
    NatronGuiTest.penEvent("Viewer1", "press", x, y, "right")
    NatronGuiTest.penEvent("Viewer1", "release", x, y, "right")
    wait_idle()
    NatronGuiTest.setDialogAnswers([])


FRAMES = (1, 10, 20)  # keyframes at 1 and 20
seek(1)
NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
outside = displayed_red(cx, cy)

# a square of 200 pixels around the centre
select_roto_tool("V", "Rectangle Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
square = roto_items(context)[0]
square.setFeatherDistance(0, 1)
# feather points 40 pixels out of the corners, 60 at frame 20, where the square is 30 pixels higher
for frame, dy, width in ((1, 0, 40), (20, 30, 60)):
    seek(frame)
    for i, p in enumerate(points(square, 1)):
        p = [c + (dy if k % 2 else 0) for k, c in enumerate(p)]
        square.setPointAtIndex(i, frame, *p)
        sx, sy = (width if p[0] > cx else -width), (width if p[1] > cy + dy else -width)
        square.setFeatherPointAtIndex(i, frame, *[c + (sy if k % 2 else sx) for k, c in enumerate(p)])
seek(1)
check(sorted(square.getKeyframes()) == [1, 20], "the keyframes of the square: %r" % sorted(square.getKeyframes()))
before = state()
for frame, width in ((1, 40), (20, 60)):
    for o in offsets(square, frame):
        check(all(abs(abs(c) - width) < 1e-6 for c in o), "the feather at frame %d: %r" % (frame, o))

# 20 pixels out of and into the right edge, and inside the inward feather: not the centre, which the bars of the inward
# feather points reach in a viewer zoomed out (they are drawn on the diagonals, 20 screen pixels past the feather points)
OUT, IN, INSIDE = (cx + 120, cy), (cx + 80, cy), (cx + 30, cy)
check(outside < displayed_red(*OUT) < 255, "20 pixels out of the edge, outward feather: %d" % displayed_red(*OUT))
check(displayed_red(*IN) == 255, "20 pixels into the edge, outward feather: %d" % displayed_red(*IN))

# the menu of the outline; the point is far from the control points
choose_reverse(cx - 100, cy + 40)
after = reversed_state(before)
check(same_state(state(), after), "the reversed feather: %r, expected %r" % (state(), after))
check(sorted(square.getKeyframes()) == [1, 20], "the keyframes after: %r" % sorted(square.getKeyframes()))
print("alpha out %d, in %d" % (displayed_red(*OUT), displayed_red(*IN)))
check(displayed_red(*OUT) == outside, "20 pixels out of the edge, inward feather: %d" % displayed_red(*OUT))
check(outside < displayed_red(*IN) < 255, "20 pixels into the edge, inward feather: %d" % displayed_red(*IN))
check(displayed_red(*INSIDE) == 255, "70 pixels into the edge, inward feather: %d" % displayed_red(*INSIDE))
check_undo_redo(state, before, after, "Reverse Feather", "Viewer1", stack=roto, same=same_state)
check(outside < displayed_red(*IN) < 255, "the inward feather is not rendered after the redo")

# several points of the shape selected: it is reversed once, back to where it was
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
wait_idle()
roto.getParam("reverseItemsFeatherAction").trigger()
wait_idle()
check(same_state(state(), before), "reversed twice, with all the points selected: %r" % (state(),))
check(displayed_red(*IN) == 255, "20 pixels into the edge, reversed twice: %d" % displayed_red(*IN))

# the Feather parameter, 20, adds to the 40 pixels of the feather points: 60 pixels outside, then 60 inside; without the
# overlays (the O key), which draw the transform handle of the selected points there
NatronGuiTest.sendKey("Viewer1", "O")
square.setFeatherDistance(20, 1)
wait_idle()


def whole_state():
    return state(), square.getFeatherDistance(1)


def same_whole_state(a, b):
    return same_state(a[0], b[0]) and abs(a[1] - b[1]) < 1e-9


def check_width(inside):
    for d in (50, 70):
        out, into = displayed_red(cx + 100 + d, cy), displayed_red(cx + 100 - d, cy)
        what = "Feather %g, %d pixels" % (square.getFeatherDistance(1), d)
        check((out == outside) if inside or d > 60 else (outside < out < 255), "%s out of the edge: %d" % (what, out))
        check((into == 255) if not inside or d > 60 else (outside < into < 255), "%s into the edge: %d" % (what, into))


wide = whole_state()
check_width(inside=False)
roto.getParam("reverseItemsFeatherAction").trigger()
wait_idle()
wide_reversed = (reversed_state(before), -20)
check(same_whole_state(whole_state(), wide_reversed), "reversed, Feather 20: %r" % (whole_state(),))
check(roto.getParam("feather").getValue() == -20, "the panel shows Feather %g" % roto.getParam("feather").getValue())
check_width(inside=True)
undo("Viewer1")
check(same_whole_state(whole_state(), wide), "undone, Feather 20: %r" % (whole_state(),))
check_width(inside=False)
redo("Viewer1")
check(same_whole_state(whole_state(), wide_reversed), "redone, Feather 20: %r" % (whole_state(),))
check_width(inside=True)

# a new shape has the default Feather and no feather point off its outline
NatronGuiTest.sendKey("Viewer1", "O")
known = [i.getScriptName() for i in roto_items(context)]
select_roto_tool("V", "Rectangle Tool")
NatronGuiTest.drag("Viewer1", cx + 180, cy - 40, cx + 260, cy + 40, steps=6)
wait_idle()
new = [i for i in roto_items(context) if i.getScriptName() not in known]
check(len(new) == 1, "the second Rectangle drag made %d items" % len(new))
default = new[0].getFeatherDistance(1)
check(default > 0, "the default Feather: %g" % default)
roto.getParam("reverseItemsFeatherAction").trigger()
wait_idle()
check(new[0].getFeatherDistance(1) == -default, "a new shape, reversed: Feather %g" % new[0].getFeatherDistance(1))
undo("Viewer1")
check(new[0].getFeatherDistance(1) == default, "a new shape, undone: Feather %g" % new[0].getFeatherDistance(1))
redo("Viewer1")
check(new[0].getFeatherDistance(1) == -default, "a new shape, redone: Feather %g" % new[0].getFeatherDistance(1))
check(same_whole_state(whole_state(), wide_reversed), "the other shape changed: %r" % (whole_state(),))
