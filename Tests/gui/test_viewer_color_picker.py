# Viewer info bar and colour picker (#2316): the info bar of the viewer shows the image's bounding box, the pixel under
# the pointer and its colour as the pointer moves; Ctrl+click picks the colour of a pixel, which the info bar keeps
# while the pointer moves away, Ctrl+Shift+drag picks the average colour of a rectangle, and a click ends the picking.
# The image is net.natron.test.Ramp (Tests/OfxTestPlugin/NatronTestPluginDepth.cpp): 512x256, R = G = B = x / 512.
import re

import NatronGuiTest
from natrontest import *

RAMP = "net.natron.test.Ramp"
require_plugin(RAMP)

viewer = viewer_node(app)
ramp = app.createNode(RAMP)
viewer.connectInput(0, ramp)
PIXEL = 4  # the size of a pixel of the mipmap level that the viewer shows, from which it reads the colours
align_viewer("Viewer1", PIXEL, 256, 128)
Y = 128.5
TOL = 2e-5  # the information bar shows 5 decimals


def info_text(name):
    """The text of an info bar label, without its HTML markup."""
    return re.sub(r"<[^>]*>", "", find_widget(name).text()).strip()


def info_rgba():
    """The colour that the info bar shows, as 4 floats."""
    # "~" marks a colour read from a mipmap level (the viewer is zoomed out)
    values = [v for v in info_text("infoRGBA").split() if v != "~"]
    check(len(values) == 4, "the info bar shows %r, not 4 values" % info_text("infoRGBA"))
    return [float(v.strip("~")) for v in values]


def info_mouse():
    """The pixel (x, y) that the info bar shows under the pointer."""
    m = re.match(r"x=(-?\d+) y=(-?\d+)$", info_text("infoMouse"))
    check(m, "the info bar shows the pointer position %r" % info_text("infoMouse"))
    return int(m.group(1)), int(m.group(2))


def hover(px, py):
    """Move the pointer to (px, py). Returns the ramp's value there: that of the pixel of the mipmap level."""
    NatronGuiTest.penEvent("Viewer1", "move", px, py, "none")
    wait_idle()
    mx, my = info_mouse()
    check(pixel_center(mx, PIXEL) == pixel_center(px, PIXEL) and pixel_center(my, PIXEL) == pixel_center(py, PIXEL),
          "the pointer at (%g, %g): the info bar shows (%d, %d)" % (px, py, mx, my))
    return pixel_center(px, PIXEL) / 512.0


def check_info_color(expected, what):
    r, g, b, a = info_rgba()
    print("%s: info bar %r, expected %g" % (what, (r, g, b, a), expected))
    for c, name in ((r, "red"), (g, "green"), (b, "blue")):
        check_close(c, expected, TOL, "%s: the %s value of the info bar" % (what, name))
    check_close(a, 1.0, 1e-6, "%s: the alpha value of the info bar" % what)


bbox = info_text("infoBoundingBox")
print("bounding box: %r" % bbox)
check(bbox.split() == ["RoD:", "0", "0", "512", "256"], "the info bar shows the bounding box %r" % bbox)

# the pixel under the pointer and its colour
for px in (64.5, 256.5, 448.5):
    check_info_color(hover(px, Y), "the pointer at x = %g" % px)

# Ctrl+click: the colour at x = 128 is picked, and kept while the pointer moves away
picked = hover(128.5, Y)
NatronGuiTest.penEvent("Viewer1", "press", 128.5, Y, "left", "Ctrl")
NatronGuiTest.penEvent("Viewer1", "release", 128.5, Y, "left", "Ctrl")
wait_idle()
check_info_color(picked, "Ctrl+click at x=128")
hover(400.5, Y)
check_info_color(picked, "the pointer moved away after a Ctrl+click")

# a click ends the picking: the info bar follows the pointer again
NatronGuiTest.penEvent("Viewer1", "press", 400.5, Y, "left")
NatronGuiTest.penEvent("Viewer1", "release", 400.5, Y, "left")
check_info_color(hover(320.5, Y), "the pointer after the click that ends the picking")

# Ctrl+Shift+drag: the average of the rectangle x = 192..320, 0.5
NatronGuiTest.drag("Viewer1", 192, 64, 320, 192, steps=8, modifiers="Ctrl+Shift")
wait_idle()
hover(40.5, Y)
check_info_color(0.5, "Ctrl+Shift+drag over x = 192..320")
NatronGuiTest.penEvent("Viewer1", "press", 40.5, Y, "left")
NatronGuiTest.penEvent("Viewer1", "release", 40.5, Y, "left")
check_info_color(hover(40.5, Y), "the pointer after ending the rectangle picking")
