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
# room for the image on a small screen (its height and width): a zoomed-out viewer reads its colours from a coarser
# mipmap level
give_viewer_room(width_share=0.9)
fit_viewer()
Y = 128.5
# the pen events are at whole screen pixels: the image point under the pointer is within a screen pixel of the point
POS_TOL = 1.0 + 1.0 / app.getViewer("Viewer1").getZoom()
TOL = 0.004  # the colour of a zoomed-out viewer is read from a mipmap level: the average of a few pixels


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
    NatronGuiTest.penEvent("Viewer1", "move", px, py, "none")
    wait_idle()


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
    hover(px, Y)
    mx, my = info_mouse()
    check(abs(mx - px) <= POS_TOL and abs(my - Y) <= POS_TOL,
          "the pointer at (%g, %g): the info bar shows (%d, %d)" % (px, Y, mx, my))
    check_info_color((mx + 0.5) / 512.0, "the pointer at pixel x=%d" % mx)

# Ctrl+click: the colour at x = 128 is picked, and kept while the pointer moves away
hover(128.5, Y)
picked = (info_mouse()[0] + 0.5) / 512.0
NatronGuiTest.penEvent("Viewer1", "press", 128.5, Y, "left", "Ctrl")
NatronGuiTest.penEvent("Viewer1", "release", 128.5, Y, "left", "Ctrl")
wait_idle()
check_info_color(picked, "Ctrl+click at x=128")
hover(400.5, Y)
check_info_color(picked, "the pointer moved away after a Ctrl+click")
check(abs(info_mouse()[0] - 400.5) <= POS_TOL, "the info bar does not follow the pointer: %r" % info_text("infoMouse"))

# a click ends the picking: the info bar follows the pointer again
NatronGuiTest.penEvent("Viewer1", "press", 400.5, Y, "left")
NatronGuiTest.penEvent("Viewer1", "release", 400.5, Y, "left")
hover(320.5, Y)
check_info_color((info_mouse()[0] + 0.5) / 512.0, "the pointer after the click that ends the picking")

# Ctrl+Shift+drag: the average of the rectangle x = 192..320, 0.5
NatronGuiTest.drag("Viewer1", 192, 64, 320, 192, steps=8, modifiers="Ctrl+Shift")
wait_idle()
hover(40.5, Y)
check_info_color(0.5, "Ctrl+Shift+drag over x = 192..320")
NatronGuiTest.penEvent("Viewer1", "press", 40.5, Y, "left")
NatronGuiTest.penEvent("Viewer1", "release", 40.5, Y, "left")
hover(40.5, Y)
check_info_color((info_mouse()[0] + 0.5) / 512.0, "the pointer after ending the rectangle picking")
