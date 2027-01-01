# Properties panel: a slider made with an empty display range (1 to 1, e.g. First Frame of a Read node of a single
# image) works when its parameter gets a range later. Its zoom limits stayed at 0: the slider lost its scale, and a
# debug build stopped on an assertion.
import NatronGuiTest
from natrontest import *

node = app.createNode("fr.inria.built-in.Group")
param = node.createIntParam("tFrame", "Frame")
param.setDisplayMinimum(1)
param.setDisplayMaximum(1)
param.set(1)
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")
wait_idle()
for maximum in (5, 1000, 11):
    param.setDisplayMaximum(maximum)
    wait_idle()
    sliders = param_widgets("tFrame", "ScaleSliderQWidget")
    check(len(sliders) == 1, "range 1 to %d: %d sliders" % (maximum, len(sliders)))
    slider = sliders[0]
    # the slider shows its range with a margin of 5 % on each side
    mouse_click(slider, int(slider.width() * 0.75), slider.height() // 2)
    wait_idle()
    expected = 1 + (maximum - 1) * (0.75 * 1.1 - 0.05)
    print("range 1 to %d: a click at 3/4 of the slider sets %d" % (maximum, param.get()))
    check_close(param.get(), expected, 1 + 0.02 * maximum, "range 1 to %d, a click at 3/4 of the slider" % maximum)
