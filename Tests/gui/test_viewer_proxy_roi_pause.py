# Viewer proxy mode, region of interest and pause (#2316): Ctrl+P and the proxy button turn the proxy mode on and
# off, Alt+1..Alt+5 and the proxy menu set its level, and the image is still displayed; Alt+W and a drag from any
# corner draw a region of interest, whose edges then follow the pointer, outside of which the viewer renders
# nothing, and Shift+W turns it off and on; P pauses the viewer, which then keeps showing the old image when the
# input changes, until P again; the pause button does the same.
import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
require_plugin(CONSTANT)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
const = app.createNode(CONSTANT)
color = const.getParam("color")
color.set(0.5, 0.5, 0.5, 1.0)
viewer.connectInput(0, const)
fit_viewer()
cx, cy = rod_center(const)
TOL = 3


def red_at(px, py):
    v.redraw()
    wait_idle()
    return NatronGuiTest.getDisplayedPixel("Viewer1", px, py)[0]


def check_red(px, py, expected, what):
    got = red_at(px, py)
    print("%s: displayed red %d at (%g, %g), expected %d" % (what, got, px, py, expected))
    check_close(got, expected, TOL, what)


GREY = srgb8(0.5)
check_red(cx, cy, GREY, "the image")

# proxy mode
check(not v.isProxyModeEnabled(), "a new viewer is in proxy mode")
NatronGuiTest.sendKey("Viewer1", "Ctrl+P")
wait_idle()
check(v.isProxyModeEnabled(), "Ctrl+P did not turn the proxy mode on")
check_red(cx, cy, GREY, "the image in proxy mode")
for key, index in (("Alt+2", 1), ("Alt+3", 2), ("Alt+4", 3), ("Alt+5", 4), ("Alt+1", 0)):
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()
    check(v.getProxyIndex() == index, "%s set the proxy level index %d, not %d" % (key, v.getProxyIndex(), index))
    check_red(cx, cy, GREY, "the image with proxy level %s" % key)
choose("viewerProxyLevel", "16")
check(v.getProxyIndex() == 3, "16 in the proxy menu set the proxy level index %d" % v.getProxyIndex())
check_red(cx, cy, GREY, "the image with proxy level 16")
click_widget("viewerProxy")
wait_idle()
check(not v.isProxyModeEnabled(), "the proxy button did not turn the proxy mode off")
click_widget("viewerProxy")
wait_idle()
check(v.isProxyModeEnabled(), "the proxy button did not turn the proxy mode on")
NatronGuiTest.sendKey("Viewer1", "Ctrl+P")
wait_idle()
check(not v.isProxyModeEnabled(), "Ctrl+P did not turn the proxy mode off")

# a region of interest of 200x200 around the centre, drawn from each of its corners to the opposite one (a drag in
# any direction draws it): outside of it, nothing is rendered
for (sx, sy), what in (((-1, 1), "top-left"), ((1, -1), "bottom-right"), ((1, 1), "top-right"),
                       ((-1, -1), "bottom-left")):
    NatronGuiTest.sendKey("Viewer1", "Alt+W")
    NatronGuiTest.drag("Viewer1", cx + sx * 100, cy + sy * 100, cx - sx * 100, cy - sy * 100, steps=5)
    wait_idle()
    app.getViewer("Viewer1").renderCurrentFrame(False)
    wait_idle()
    # away from the centre handle of the region
    check_red(cx + 50, cy + 30, GREY, "inside the region of interest drawn from its %s corner" % what)
    check_red(cx - 50, cy - 30, GREY, "inside the region of interest drawn from its %s corner (2)" % what)
    for ox, oy in ((300, 0), (-300, 0), (0, 300), (0, -300)):
        check_red(cx + ox, cy + oy, 0, "outside the region of interest drawn from its %s corner, at (%+d, %+d)"
                  % (what, ox, oy))
# an edge of the region follows the pointer: dragged past the opposite edge, it stops there, and when the pointer
# comes back, the edge is under it again (the right edge, from x = cx + 100, to cx - 200, then to cx + 150)
NatronGuiTest.penEvent("Viewer1", "move", cx + 100, cy + 40, "none")
NatronGuiTest.penEvent("Viewer1", "press", cx + 100, cy + 40, "left")
for i in range(1, 7):
    NatronGuiTest.penEvent("Viewer1", "move", cx + 100 - 50 * i, cy + 40, "none")
for i in range(1, 8):
    NatronGuiTest.penEvent("Viewer1", "move", cx - 200 + 50 * i, cy + 40, "none")
NatronGuiTest.penEvent("Viewer1", "release", cx + 150, cy + 40, "left")
wait_idle()
app.getViewer("Viewer1").renderCurrentFrame(False)
wait_idle()
check_red(cx + 125, cy - 30, GREY, "inside the region whose right edge was dragged to cx + 150")
check_red(cx + 185, cy - 30, 0, "right of the region whose right edge was dragged to cx + 150")
check_red(cx - 125, cy - 30, 0, "left of the region whose right edge was dragged")

NatronGuiTest.sendKey("Viewer1", "Shift+W")
wait_idle()
check_red(cx + 300, cy, GREY, "with the region of interest turned off")
NatronGuiTest.sendKey("Viewer1", "Shift+W")
wait_idle()
check_red(cx + 300, cy, 0, "with the region of interest turned on again")
check_red(cx + 50, cy + 30, GREY, "inside the region of interest turned on again")
NatronGuiTest.sendKey("Viewer1", "Shift+W")
wait_idle()
check_red(cx + 300, cy, GREY, "with the region of interest turned off again")

# pause
NatronGuiTest.sendKey("Viewer1", "P")
wait_idle()
color.set(0.2, 0.2, 0.2, 1.0)
wait_idle()
check_red(cx, cy, GREY, "paused, after a change of the input")
NatronGuiTest.sendKey("Viewer1", "P")
wait_idle()
check_red(cx, cy, srgb8(0.2), "after the pause")
# the pause button does the same
click_widget("viewerPause")
wait_idle()
color.set(0.8, 0.8, 0.8, 1.0)
wait_idle()
check_red(cx, cy, srgb8(0.2), "paused by the button, after a change of the input")
click_widget("viewerPause")
wait_idle()
check_red(cx, cy, srgb8(0.8), "after the pause button")
