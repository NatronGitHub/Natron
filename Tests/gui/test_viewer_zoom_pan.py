# Viewer zoom, pan and fit (#2316): the keys + and - zoom in and out by 10%, Ctrl+1 zooms to 100%, the zoom menu of
# the viewer sets a zoom level, the mouse wheel zooms around the pointer (the image point under the pointer stays
# there), a middle-button drag pans the image with the pointer, and F fits the image again.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
gen = app.createNode(GENERATOR)
viewer.connectInput(0, gen)
give_viewer_room()  # room for the image and the overlays on a small screen
fit_viewer()
x, y = rod_center(gen)
EXPECTED = srgb8(0.5)


def center():
    c = v.getCenter()
    return (c[0], c[1])


def check_shows_image(what):
    """The image is still displayed at its centre (it was rendered again for the new zoom)."""
    r, g, b, a = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)
    check_close(r, EXPECTED, 3, "%s: displayed red at the image centre" % what)


fitted = v.getZoom()
fitted_center = center()
print("fit: zoom %g, centre %r" % (fitted, fitted_center))
check_close(fitted_center[0], x, 1.0, "the fitted image centre x")
check_close(fitted_center[1], y, 1.0, "the fitted image centre y")

NatronGuiTest.sendKey("Viewer1", "Ctrl+1")
wait_idle()
check_close(v.getZoom(), 1.0, 1e-6, "zoom after Ctrl+1")
check_shows_image("Ctrl+1")

NatronGuiTest.sendKey("Viewer1", "+")
wait_idle()
check_close(v.getZoom(), 1.1, 0.01, "zoom after + from 100%")
NatronGuiTest.sendKey("Viewer1", "-")
wait_idle()
check_close(v.getZoom(), 1.1 * 0.9, 0.01, "zoom after + then -")

choose("viewerZoom", "200%")
check_close(v.getZoom(), 2.0, 1e-6, "zoom after choosing 200% in the zoom menu")
check_shows_image("200%")
choose("viewerZoom", "25%")
check_close(v.getZoom(), 0.25, 1e-6, "zoom after choosing 25% in the zoom menu")
check_shows_image("25%")

# the wheel zooms around the pointer: the image point under the pointer stays under it
v.setZoom(1.0)
wait_idle()
px, py = x + 200, y + 100
z0, c0 = v.getZoom(), center()
NatronGuiTest.wheelEvent("Viewer1", px, py, 120)
wait_idle()
z1, c1 = v.getZoom(), center()
print("wheel: zoom %g -> %g, centre %r -> %r" % (z0, z1, c0, c1))
check(z1 > z0 * 1.05, "a wheel notch away from the user did not zoom in: %g -> %g" % (z0, z1))
for i, p in enumerate((px, py)):
    # the widget position of p is (p - centre) * zoom from the widget centre
    check_close((p - c1[i]) * z1, (p - c0[i]) * z0, 1.5, "the pointer position (dimension %d) after the wheel zoom" % i)
NatronGuiTest.wheelEvent("Viewer1", px, py, -120)
wait_idle()
check_close(v.getZoom(), z0, 0.01 * z0, "a wheel notch back")

# a middle-button drag pans: the image moves with the pointer (one motion event: the canvas coordinates of the
# following events would be converted with the panned view)
c0 = center()
NatronGuiTest.drag("Viewer1", x, y, x + 120, y - 80, steps=1, button="middle")
wait_idle()
c1 = center()
print("pan: centre %r -> %r" % (c0, c1))
check_close(c1[0], c0[0] - 120, 1.5, "centre x after a middle-button drag")
check_close(c1[1], c0[1] + 80, 1.5, "centre y after a middle-button drag")
check_close(v.getZoom(), z0, 0.01 * z0, "the zoom after a pan")
check_shows_image("the pan")

# F fits the image again
NatronGuiTest.sendKey("Viewer1", "F")
wait_idle()
check_close(v.getZoom(), fitted, 1e-6, "zoom after F")
check_close(center()[0], fitted_center[0], 1.0, "centre x after F")
check_close(center()[1], fitted_center[1], 1.0, "centre y after F")
# and so does the Fit item of the zoom menu
v.setZoom(3.0)
wait_idle()
choose("viewerZoom", "Fit")
check_close(v.getZoom(), fitted, 1e-6, "zoom after Fit in the zoom menu")
