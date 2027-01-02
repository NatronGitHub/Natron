# A pan of the viewer (middle-button drag) that reaches the edge of the screen goes on: Natron moves the cursor to the
# opposite edge, and the pan follows it from there (#154, https://github.com/NatronGitHub/Natron/issues/154). The window
# system may move the cursor late, after mouse events that have the old position, or never (Xwayland), or put it back (a
# device that gives positions: the pointer of a virtual machine or of a remote desktop): the image never jumps, and the
# pan goes on from the old position. An edge shared with another screen moves nothing. With the synthetic focus, Natron
# moves only the cursor position of the tests (NatronGuiTest.cursorPos()); test_viewer_pan_screen_edge_real_pointer.py
# moves the real one.
import sys

import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
gen = app.createNode(GENERATOR)
viewer.connectInput(0, gen)
fit_viewer()
gl = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerGL" and w.isVisible()][0]
the_screen = gl.screen() if hasattr(gl, "screen") else gl.window().windowHandle().screen()
screen = the_screen.geometry()
LEFT, TOP, RIGHT, BOTTOM = screen.left(), screen.top(), screen.right(), screen.bottom()
MX, MY = (LEFT + RIGHT) // 2, (TOP + BOTTOM) // 2


def pen(kind, x, y, button="middle"):
    """A pen event at the global position x, y."""
    p = gl.mapFromGlobal(qt_modules()[0].QPoint(x, y))
    c, z = v.getCenter(), v.getZoom()
    NatronGuiTest.penEvent("Viewer1", kind, c[0] + (p.x() - gl.width() / 2.0) / z,
                           c[1] - (p.y() - gl.height() / 2.0) / z, button)


def pan(points, what, start=None):
    """Drags from start (the middle of the screen by default) through points, a list of (x, y, the expected motion of
    the image since the last point, in screen pixels); gives the positions of the cursor after each."""
    x, y = start or (MX, MY)
    pen("move", x, y, "none")
    pen("press", x, y)
    cursors = []
    for i, (x, y, dx, dy) in enumerate(points):
        c, z = v.getCenter(), v.getZoom()
        pen("move", x, y)
        d = v.getCenter()
        got = ((c[0] - d[0]) * z, (d[1] - c[1]) * z)
        print("%s, %d: at %r, the image moved by (%.2f, %.2f)" % (what, i, (x, y), got[0], got[1]))
        check_close(got[0], dx, 1.1, "%s, point %d: motion of the image in x" % (what, i))
        check_close(got[1], dy, 1.1, "%s, point %d: motion of the image in y" % (what, i))
        cursors.append(NatronGuiTest.cursorPos())
    pen("release", x, y)
    return cursors


# away from the edges, the cursor isn't moved
got = pan([(MX + 100, MY - 50, 100, -50)], "no edge")
check(got == [(MX + 100, MY - 50)], "the cursor moved without an edge: %r" % got)


def pixels(s):
    """The pixels of the screen s on the desktop: its position is in pixels, its size is divided by its scale (on macOS,
    both are in points)."""
    g, scale = s.geometry(), 1.0 if sys.platform == "darwin" else s.devicePixelRatio()
    return g.left(), g.top(), g.left() + int(round(g.width() * scale)), g.top() + int(round(g.height() * scale))


def is_shared(axis, sign):
    """Whether another screen is next to the middle of an edge of the screen of the viewer."""
    x0, y0, x1, y1 = pixels(the_screen)
    at = [(x0 + x1) // 2, (y0 + y1) // 2]
    at[axis] = (x1, y1)[axis] + 1 if sign > 0 else (x0, y0)[axis] - 2
    others = [pixels(s) for s in qt_modules()[1].QGuiApplication.screens() if s.name() != the_screen.name()]
    return any(l - 1 <= at[0] <= r + 1 and t - 1 <= at[1] <= b + 1 for l, t, r, b in others)


EDGES = [("right", RIGHT, 0, 1), ("left", LEFT, 0, -1), ("bottom", BOTTOM, 1, 1), ("top", TOP, 1, -1)]
shared = [what for what, _, axis, sign in EDGES if is_shared(axis, sign)]
print("screen %r, edges shared with another screen: %r" % ((LEFT, TOP, RIGHT, BOTTOM), shared))

# each edge: the cursor goes to the opposite one, and the pan goes on from there; or it may go to the next screen
for what, edge, axis, sign in EDGES:
    first = [MX, MY]
    first[axis] = edge
    there = [0, 0]
    there[axis] = edge - (MX, MY)[axis]
    target = pan([(first[0], first[1], there[0], there[1])], "%s edge" % what)[0]
    if what in shared:
        check(target == tuple(first), "the cursor moved to %r from the edge of the next screen" % (target,))
        continue
    size = (RIGHT - LEFT, BOTTOM - TOP)[axis]
    check(target[1 - axis] == first[1 - axis], "%s edge: the cursor left its line: %r" % (what, target))
    check((edge - target[axis]) * sign > 0.9 * size, "%s edge: the cursor isn't opposite: %r" % (what, target))
    # the event of the move itself, then the mouse goes on
    onward, motion = list(target), [0, 0]
    onward[axis] += 200 * sign
    motion[axis] = 200 * sign
    pan([(first[0], first[1], there[0], there[1]), (target[0], target[1], 0, 0),
         (onward[0], onward[1], motion[0], motion[1])], "%s edge and on" % what)

free = [(edge, sign) for what, edge, axis, sign in EDGES if axis == 0 and what not in shared]
check(free, "both the left and the right edges are shared with other screens: this test needs a free one")
EDGE, S = free[0]
TO_EDGE = (EDGE, MY, EDGE - MX, 0)
target = pan([TO_EDGE], "edge")[0]

# the cursor moves late: the events queued before have the old position; one jump of the cursor at a time
pan([TO_EDGE, (EDGE, MY + 20, 0, 20), (EDGE - 5 * S, MY + 20, -5 * S, 0),
     (target[0] + 30 * S, MY + 25, 30 * S, 25)], "late cursor")

# a fast motion, back to near the edge, isn't taken for a device that gives positions once the mouse moved after the jump
far = int(0.7 * (RIGHT - LEFT))
pan([TO_EDGE, (target[0], target[1], 0, 0), (target[0] + 50 * S, MY, 50 * S, 0),
     (target[0] + (50 + far) * S, MY, far * S, 0), (target[0] + (80 + far) * S, MY, 30 * S, 0)], "fast motion")

# the cursor never moves: the pan follows the mouse as before, to the edge and back, also past where it should have gone
for step in (60, 23):
    steps = [TO_EDGE, (EDGE, MY + 20, 0, 20)]
    for x in range(1, (RIGHT - LEFT) // step):
        steps.append((EDGE - x * step * S, MY + 20, -step * S, 0))
    got = pan(steps, "cursor not moved, steps of %d" % step)
    check(got[1:] == [(s[0], s[1]) for s in steps[1:]], "the cursor was moved again: %r" % got)

# a device that gives positions: the cursor moves, then goes back to the edge with the next motion. It isn't moved again
# during this pan, also when the mouse leaves the edge and comes back.
steps = [TO_EDGE, (target[0], target[1], 0, 0), (EDGE, MY + 1, 0, 1), (EDGE, MY + 2, 0, 1),
         (EDGE - 100 * S, MY + 2, -100 * S, 0), (EDGE, MY + 2, 100 * S, 0)]
got = pan(steps, "absolute device")
check(got[2:] == [(s[0], s[1]) for s in steps[2:]], "absolute device: the cursor was moved again: %r" % got)

# the preference, unchecked: the pan stops at the edge, and the cursor isn't moved, from the next pan on
pref = natron.getSettings().getParam("viewerPanPastScreenEdge")
check(pref.getValue(), "the preference isn't checked by default")
pref.setValue(False)
wait_idle()
for what, edge, axis, sign in EDGES:
    there, motion = [MX, MY], [0, 0]
    there[axis], motion[axis] = edge, edge - (MX, MY)[axis]
    back = list(there)
    back[axis] -= 50 * sign
    got = pan([tuple(there + motion), tuple(there + [0, 0]), (back[0], back[1], back[0] - there[0], back[1] - there[1])],
              "preference unchecked, %s edge" % what)
    check(got == [tuple(there), tuple(there), tuple(back)], "the cursor was moved with the preference unchecked: %r" % got)
pref.setValue(True)
wait_idle()

# and the next pan starts afresh
got = pan([(MX + 40 * S, MY, 40 * S, 0), (EDGE, MY, EDGE - MX - 40 * S, 0)], "next pan")
check(got[1] == target, "the next pan moved the cursor to %r, not %r" % (got[1], target))
