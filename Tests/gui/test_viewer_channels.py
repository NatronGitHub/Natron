# Viewer channels (#2316): the keys R, G, B, A and Y show one channel (Y: the luminance) of the image in grey, the
# same key again goes back to RGB, Shift and the same keys do it for input A only, the alpha channel menu chooses
# the channel that A shows, M shows the alpha as a red matte over the image, and the channels menu of the viewer
# does the same. Checked on the displayed pixels of a constant colour, with the default sRGB display.
import NatronEngine
import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
require_plugin(CONSTANT)

Channels = NatronEngine.Natron.DisplayChannelsEnum
COLOR = (0.2, 0.4, 0.6, 1.0)
TOL = 3  # 8-bit display codes

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
const = app.createNode(CONSTANT)
const.getParam("color").set(*COLOR)
viewer.connectInput(0, const)
fit_viewer()
x, y = rod_center(const)


def check_displayed(expected, what):
    got = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)
    print("%s: displayed %r, expected %r" % (what, got, expected))
    for i in range(3):
        check_close(got[i], expected[i], TOL, "%s: displayed channel %d" % (what, i))


def grey(value):
    return (srgb8(value),) * 3


RGB = tuple(srgb8(c) for c in COLOR[:3])
# Rec. 709 luminance (Engine/ViewerInstance.cpp)
LUMINANCE = 0.2126 * COLOR[0] + 0.7152 * COLOR[1] + 0.0722 * COLOR[2]

check(v.getChannels() == Channels.eDisplayChannelsRGB, "a new viewer shows %s, not RGB" % v.getChannels())
check_displayed(RGB, "RGB")

for key, channels, expected in (("R", Channels.eDisplayChannelsR, grey(COLOR[0])),
                                ("G", Channels.eDisplayChannelsG, grey(COLOR[1])),
                                ("B", Channels.eDisplayChannelsB, grey(COLOR[2])),
                                ("A", Channels.eDisplayChannelsA, grey(COLOR[3])),
                                ("Y", Channels.eDisplayChannelsY, grey(LUMINANCE))):
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()
    check(v.getChannels() == channels, "the %s key shows %s, not %s" % (key, v.getChannels(), channels))
    check_displayed(expected, "the %s key" % key)
    # the same key again goes back to RGB
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()
    check(v.getChannels() == Channels.eDisplayChannelsRGB, "%s twice shows %s, not RGB" % (key, v.getChannels()))
    check_displayed(RGB, "%s twice" % key)

# from one channel to another directly
NatronGuiTest.sendKey("Viewer1", "R")
NatronGuiTest.sendKey("Viewer1", "B")
wait_idle()
check(v.getChannels() == Channels.eDisplayChannelsB, "R then B shows %s" % v.getChannels())
check_displayed(grey(COLOR[2]), "R then B")

# Shift+R, G, B and A: the same for input A only (no input B here)
for key, channels, expected in (("Shift+R", Channels.eDisplayChannelsR, grey(COLOR[0])),
                                ("Shift+G", Channels.eDisplayChannelsG, grey(COLOR[1])),
                                ("Shift+B", Channels.eDisplayChannelsB, grey(COLOR[2])),
                                ("Shift+A", Channels.eDisplayChannelsA, grey(COLOR[3]))):
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()
    check(v.getChannels() == channels, "%s shows %s, not %s" % (key, v.getChannels(), channels))
    check_displayed(expected, key)
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()
    check(v.getChannels() == Channels.eDisplayChannelsRGB, "%s twice shows %s, not RGB" % (key, v.getChannels()))

# the alpha channel menu: the channel that A shows (the red one here)
items = menu_items("viewerAlphaChannel")
print("alpha channel menu: %r" % items)
reds = [t for t in items if t.endswith("R") and items[t]]
check(len(reds) == 1, "no single red channel in the alpha channel menu: %r" % items)
choose("viewerAlphaChannel", reds[0])
NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
check_displayed(grey(COLOR[0]), "A with the red channel as alpha")
NatronGuiTest.sendKey("Viewer1", "A")
alphas = [t for t in items if t.endswith("A") and items[t]]
check(len(alphas) == 1, "no single alpha channel in the alpha channel menu: %r" % items)
choose("viewerAlphaChannel", alphas[0])

# the channels menu of the viewer
for item, channels, expected in (("Green", Channels.eDisplayChannelsG, grey(COLOR[1])),
                                 ("Luminance", Channels.eDisplayChannelsY, grey(LUMINANCE)),
                                 ("RGB", Channels.eDisplayChannelsRGB, RGB)):
    choose("viewerChannels", item)
    check(v.getChannels() == channels, "the menu item %s shows %s" % (item, v.getChannels()))
    check_displayed(expected, "the menu item %s" % item)

# M: the alpha as a red matte over the image; an opaque image gets more red, green and blue unchanged
NatronGuiTest.sendKey("Viewer1", "M")
wait_idle()
check(v.getChannels() == Channels.eDisplayChannelsMatte, "M shows %s" % v.getChannels())
got = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)
print("the matte: displayed %r" % (got,))
check(got[0] > RGB[0] + 50, "the matte of an opaque image: red %d, image red %d" % (got[0], RGB[0]))
check_close(got[1], RGB[1], TOL, "the matte of an opaque image: green")
check_close(got[2], RGB[2], TOL, "the matte of an opaque image: blue")
NatronGuiTest.sendKey("Viewer1", "M")
wait_idle()
check(v.getChannels() == Channels.eDisplayChannelsRGB, "M twice shows %s" % v.getChannels())
