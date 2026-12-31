# Viewer display options (#2316): the checkerboard button draws a checkerboard under a transparent image instead of
# black, and the clip-to-format button (and Shift+C) shows the image only inside the project format, or also outside
# of it. Checked on the displayed pixels of a transparent constant and of a constant moved half out of the format.
import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
TRANSFORM = "net.sf.openfx.TransformPlugin"
require_plugin(CONSTANT)
require_plugin(TRANSFORM)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
const = app.createNode(CONSTANT)
color = const.getParam("color")
color.set(0.0, 0.0, 0.0, 0.0)
move = app.createNode(TRANSFORM)
move.connectInput(0, const)
viewer.connectInput(0, move)
give_viewer_room(width_share=0.8)  # room for the image and outside of it (zoom 0.25, below) on a small screen
fit_viewer()
cx, cy = rod_center(const)


def displayed(px, py):
    v.redraw()
    wait_idle()
    return NatronGuiTest.getDisplayedPixel("Viewer1", px, py)[:3]


def colors_around(px, py):
    """The colours displayed on a grid of 9x9 points 4 canvas units apart around (px, py)."""
    v.redraw()
    wait_idle()
    return set(tuple(NatronGuiTest.getDisplayedPixel("Viewer1", px + 4 * i, py + 4 * j)[:3])
               for i in range(-4, 5) for j in range(-4, 5))


# the checkerboard, under a transparent image
check(colors_around(cx, cy) == {(0, 0, 0)}, "a transparent image without checkerboard: %r" % colors_around(cx, cy))
click_widget("viewerCheckerboard")
wait_idle()
got = colors_around(cx, cy)
print("with the checkerboard: %r" % (got,))
check(len(got) == 2, "the checkerboard (two colours) is not drawn under the transparent image: %r" % got)
click_widget("viewerCheckerboard")
wait_idle()
check(colors_around(cx, cy) == {(0, 0, 0)}, "the checkerboard is still drawn after the second click")

# clip to format: an opaque grey moved 800 pixels to the right, half out of the 1920x1080 format
color.set(0.5, 0.5, 0.5, 1.0)
move.getParam("translate").set(800, 0)
v.setZoom(0.25)
wait_idle()
GREY = srgb8(0.5)
inside, outside = (cx + 500, cy), (cx + 1300, cy)  # x = 1460 and 2260
check(displayed(*inside)[0] == GREY, "inside the format: %r" % (displayed(*inside),))
check(displayed(*outside) == (0, 0, 0), "outside the format, clipped (the default): %r" % (displayed(*outside),))
click_widget("viewerClipToFormat")
wait_idle()
v.renderCurrentFrame(False)
wait_idle()
check(displayed(*outside)[0] == GREY, "outside the format, not clipped: %r" % (displayed(*outside),))
NatronGuiTest.sendKey("Viewer1", "Shift+C")
wait_idle()
v.renderCurrentFrame(False)
wait_idle()
check(displayed(*outside) == (0, 0, 0), "outside the format, clipped again by Shift+C: %r" % (displayed(*outside),))
check(displayed(*inside)[0] == GREY, "inside the format, clipped again: %r" % (displayed(*inside),))
