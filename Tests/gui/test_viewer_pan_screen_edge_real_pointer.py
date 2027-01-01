# NatronGuiTest: interactive
# test_viewer_pan_screen_edge.py with the real pointer (#154, https://github.com/NatronGitHub/Natron/issues/154): a
# middle-button drag made with XTest, by relative motions as a mouse sends them, that goes past the edge of the screen
# pans the image by the whole way of the mouse, and the X server moves the cursor to the opposite edge. With absolute
# motions, as the pointer of a virtual machine or of a remote desktop sends them, the image stops with the mouse at the
# edge. X11 only.
import ctypes

import NatronGuiTest
from natrontest import *

NatronGuiTest.requireInteractive("moves the real pointer")
QtGui = qt_modules()[1]
if QtGui.QGuiApplication.platformName() != "xcb":
    NatronGuiTest.skip("XTest needs X11")
require_plugin(GENERATOR)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
gen = app.createNode(GENERATOR)
viewer.connectInput(0, gen)
fit_viewer()
gl = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerGL" and w.isVisible()][0]
xt = XTest()
relative = xt.xtst.XTestFakeRelativeMotionEvent
relative.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_ulong]


def button(down):
    xt.xtst.XTestFakeButtonEvent(xt.display, 2, down, 0)
    xt.x11.XSync(xt.display, 0)
    process(0.2)


def pointer():
    return tuple(xt.query_pointer()[:2])


def drag(motion, count):
    """A middle-button drag from the middle of the viewer, motion(i) for i < count; gives the motion of the image, in
    screen pixels, and the number of moves of the cursor to the left edge."""
    xt.move(gl, gl.width() // 2, gl.height() // 2)
    process(0.3)
    button(True)
    c, z = v.getCenter(), v.getZoom()
    jumps = 0
    for i in range(count):
        x = pointer()[0]
        motion(i)
        xt.x11.XSync(xt.display, 0)
        process(0.02)
        # Natron moves the cursor when it gets a motion at the edge: until then, the next ones would be lost there
        wait_until(lambda: pointer()[0] < RIGHT - 1, EDGE_WAIT, step=lambda: process(0.02))
        jumps += pointer()[0] < x
    wait_idle()
    d = v.getCenter()
    button(False)
    return ((c[0] - d[0]) * z, (d[1] - c[1]) * z), jumps


the_screen = gl.screen() if hasattr(gl, "screen") else gl.window().windowHandle().screen()
RIGHT = the_screen.geometry().right()
if len(QtGui.QGuiApplication.screens()) > 1 or the_screen.devicePixelRatio() != 1:
    NatronGuiTest.skip("one screen, without scaling")
STEP, COUNT = 40, 100  # 4000 pixels to the right: past the edge of the screen of CI more than once
try:
    EDGE_WAIT = 10.0
    (moved, across), jumps = drag(lambda i: relative(xt.display, STEP, 0, 0), COUNT)
    # a device that gives positions: at each motion the cursor is back at the edge, a pixel lower
    EDGE_WAIT = 0.0
    xt.move(gl, gl.width() // 2, gl.height() // 2)
    start = pointer()
    (ahead, down), _ = drag(lambda i: xt.move_to(RIGHT, start[1] + i), 20)
finally:
    xt.close()
print("motions: the mouse went %d pixels to the right, the image %.1f, with %d moves of the cursor to the left edge" % (
    STEP * COUNT, moved, jumps))
check(jumps >= 1, "the cursor never came back from the edge of the screen")
# the last step before each edge is cut by the edge
check(STEP * COUNT - (jumps + 1) * STEP <= moved <= STEP * COUNT + 2,
      "the image moved by %.1f pixels, the mouse by %d" % (moved, STEP * COUNT))
check_close(across, 0, 1.0, "the vertical motion of a horizontal pan")
print("positions: the mouse went from %r to (%d, %d), the image by (%.1f, %.1f)" % (
    start, RIGHT, start[1] + 19, ahead, down))
check_close(ahead, RIGHT - start[0], 2.0, "the horizontal motion of the image, with a device that gives positions")
check_close(down, 19, 2.0, "the vertical motion of the image, with a device that gives positions")
