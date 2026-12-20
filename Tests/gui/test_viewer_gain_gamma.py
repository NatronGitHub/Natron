# Viewer process (#2316): the gain (in f-stops) and gamma fields of the viewer, their toggle buttons (back to the
# neutral value and to the previous setting), the Up key in a field, and the display curve menu (Linear, sRGB,
# Rec.709, BT1886), checked on the displayed pixels of a constant grey. The viewer displays
# (curve(gain * value)) ^ (1 / gamma), with gain = 2 ^ f-stops (Engine/ViewerInstance.cpp, Gui/Shaders.cpp).
import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
require_plugin(CONSTANT)

GREY = 0.25
TOL = 3  # 8-bit display codes

viewer = viewer_node(app)
const = app.createNode(CONSTANT)
const.getParam("color").set(GREY, GREY, GREY, 1.0)
viewer.connectInput(0, const)
fit_viewer()
x, y = rod_center(const)


def srgb(v):
    return 12.92 * v if v <= 0.0031308 else 1.055 * v ** (1.0 / 2.4) - 0.055


def rec709(v):
    return 4.5 * v if v < 0.0181 else 1.0993 * v ** 0.45 - 0.0993


def bt1886(v):
    return v ** (1.0 / 2.4)


def linear(v):
    return v


def expected(fstops=0.0, gamma=1.0, curve=srgb):
    return int(round(min(1.0, curve(GREY * 2.0 ** fstops)) ** (1.0 / gamma) * 255.0))


def check_displayed(value, what):
    app.getViewer("Viewer1").redraw()
    wait_idle()
    got = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)
    print("%s: displayed %r, expected %d" % (what, got, value))
    for i in range(3):
        check_close(got[i], value, TOL, "%s: displayed channel %d" % (what, i))


check_displayed(expected(), "the default viewer process")

# gain: +1 f-stop doubles the value
type_in_field("viewerGain", "1")
check_displayed(expected(fstops=1.0), "gain 1")
# the toggle goes back to a neutral gain, and again to the previous gain
click_widget("viewerGainToggle")
wait_idle()
check_displayed(expected(), "gain toggled off")
click_widget("viewerGainToggle")
wait_idle()
check_displayed(expected(fstops=1.0), "gain toggled on")
# Up in the field increments the digit before the text cursor (here the units: 1 -> 2)
NatronGuiTest.sendKey("viewerGain", "Up")
wait_idle()
gain = float(find_widget("viewerGain").text())
check_close(gain, 2.0, 1e-6, "the gain field after Up")
check_displayed(expected(fstops=gain), "gain 1 then Up")
type_in_field("viewerGain", "0")
check_displayed(expected(), "gain 0")

# gamma, applied after the display curve
type_in_field("viewerGamma", "2")
check_displayed(expected(gamma=2.0), "gamma 2")
click_widget("viewerGammaToggle")
wait_idle()
check_displayed(expected(), "gamma toggled off")
click_widget("viewerGammaToggle")
wait_idle()
check_displayed(expected(gamma=2.0), "gamma toggled on")
type_in_field("viewerGamma", "1")
check_displayed(expected(), "gamma 1")

# the display curve menu
for item, curve in (("Linear(None)", linear), ("Rec.709", rec709), ("BT1886", bt1886), ("sRGB", srgb)):
    choose("viewerColorSpace", item)
    check_displayed(expected(curve=curve), "display curve %s" % item)

# all together
choose("viewerColorSpace", "Linear(None)")
type_in_field("viewerGain", "1")
type_in_field("viewerGamma", "2")
check_displayed(expected(fstops=1.0, gamma=2.0, curve=linear), "gain 1, gamma 2, linear")
