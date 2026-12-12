# The layer menu and the Full Frame button of the viewer (#2316).
# The layer menu lists the layers of the viewed image: choosing a layer of a Shuffle that writes the green of a
# Constant to a project layer shows that layer, and choosing the colour layer shows the colour again.
# Full Frame: zoomed in, the viewer renders only the part of the image it shows; with Full Frame on, it renders the
# whole image, so that a pan shows the image without rendering again; off again, it renders what it shows only.
# Checked on the displayed pixels and on the render windows of the test plug-in's generator.
import NatronEngine
import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
SHUFFLE = "net.sf.openfx.ShufflePlugin"
COLOUR = "uk.co.thefoundry.OfxImagePlaneColour"
require_plugin(CONSTANT)
require_plugin(SHUFFLE)
require_plugin(GENERATOR)


def set_option(node, name, option):
    param = node.getParam(name)
    check(param is not None, "%s has no parameter %s" % (node.getScriptName(), name))
    options = list(param.getOptions())
    check(option in options, "%s: no option %s in %s" % (name, option, options))
    param.set(options.index(option))


viewer = viewer_node(app)
v = app.getViewer("Viewer1")

# --- the layer menu
app.addProjectLayer(NatronEngine.ImageLayer("testLayer", "testLayer", ["matte"]))
constant = app.createNode(CONSTANT)
constant.getParam("color").set(0.2, 0.4, 0.6, 1.0)
to_layer = app.createNode(SHUFFLE)
to_layer.connectInput(0, constant)
set_option(to_layer, "outputLayer", "testLayer")
set_option(to_layer, "outputA", "B.%s.G" % COLOUR)
viewer.connectInput(0, to_layer)
fit_viewer()
cx, cy = rod_center(constant)


def displayed():
    v.redraw()
    wait_idle()
    return NatronGuiTest.getDisplayedPixel("Viewer1", cx, cy)[:3]


colour = displayed()
print("the colour layer: %r" % (colour,))
check(all(abs(a - srgb8(b)) <= 2 for a, b in zip(colour, (0.2, 0.4, 0.6))), "the colour layer shows %r" % (colour,))
items = menu_items("viewerLayer")
print("the layer menu: %r" % items)
layer_items = [i for i in items if i.startswith("testLayer")]
check(len(layer_items) == 1, "the layer menu has no item for testLayer: %r" % items)
choose("viewerLayer", layer_items[0])
matte = displayed()
print("the layer %s: %r" % (layer_items[0], matte))
# the only channel of the layer, the green of the constant, displayed in grey
check(all(abs(a - srgb8(0.4)) <= 2 for a in matte), "the layer testLayer shows %r, not the grey of 0.4" % (matte,))
colour_items = [i for i in items if i.startswith("RGBA") or i.startswith("Color")]
check(len(colour_items) == 1, "the layer menu has no colour layer: %r" % items)
choose("viewerLayer", colour_items[0])
again = displayed()
check(all(abs(a - srgb8(b)) <= 2 for a, b in zip(again, (0.2, 0.4, 0.6))),
      "back to the colour layer, the viewer shows %r" % (again,))

# --- Full Frame, on the test plug-in's generator (it counts the pixels it renders)
gen = app.createNode(GENERATOR)
viewer.disconnectInput(0)
viewer.connectInput(0, gen)
fit_viewer()
rod = gen.getRegionOfDefinition(1, 0)
area = (rod.right() - rod.left()) * (rod.top() - rod.bottom())
gx, gy = rod_center(gen)
button = find_widget("viewerFullFrame")
check(not button.isChecked(), "Full Frame is on in a new viewer")


def zoom_on(x, y):
    """Zoom 4 around (x, y), and wait for the render of the new view."""
    set_test_plugin_counter("Generator.renderedPixels", 0)
    v.setZoom(4.0)
    v.setCenter(x, y)
    v.redraw()
    check(app.waitForRenders(30), "waitForRenders() after zooming in")
    wait_idle()
    return test_plugin_counter("Generator.renderedPixels")


shown = zoom_on(gx, gy)
print("zoomed in without Full Frame: %d of the %d pixels rendered" % (shown, area))
check(0 < shown < area / 4, "zoomed in, the viewer rendered %d of the %d pixels" % (shown, area))

set_test_plugin_counter("Generator.renderedPixels", 0)
click_widget("viewerFullFrame")
check(app.waitForRenders(30), "waitForRenders() after Full Frame")
wait_idle()
check(button.isChecked(), "the Full Frame button is not on after a click")
whole = test_plugin_counter("Generator.renderedPixels")
print("with Full Frame: %d more pixels rendered" % whole)
# the rest of the image at least (the part shown may come from the cache)
check(whole >= area - shown, "with Full Frame, the viewer rendered %d more pixels, less than the %d not shown"
      % (whole, area - shown))
# a pan to the bottom left corner renders nothing more
set_test_plugin_counter("Generator.renderedPixels", 0)
renders = test_plugin_counter("Generator.render")
corner = (rod.left() + 50, rod.bottom() + 50)
v.setCenter(*corner)
v.redraw()
check(app.waitForRenders(30), "waitForRenders() after the pan")
wait_idle()
check(test_plugin_counter("Generator.render") == renders,
      "with Full Frame, a pan rendered %d more times" % (test_plugin_counter("Generator.render") - renders))
check_close(displayed_red(*corner), srgb8(0.5), 3, "the corner shown after the pan with Full Frame")

# off again: zoomed in on another part, only what is shown is rendered (the image changed: a new render)
click_widget("viewerFullFrame")
wait_idle()
check(not button.isChecked(), "the Full Frame button is still on after a second click")
gen.getParam("opaque").set(True)
shown = zoom_on(gx, gy)
print("Full Frame off again: %d of the %d pixels rendered" % (shown, area))
check(0 < shown < area / 4, "Full Frame off, zoomed in, the viewer rendered %d of the %d pixels" % (shown, area))
# the control of the pan with Full Frame: without it, the same pan renders the corner
renders = test_plugin_counter("Generator.render")
v.setCenter(*corner)
v.redraw()
check(app.waitForRenders(30), "waitForRenders() after the pan without Full Frame")
wait_idle()
check(test_plugin_counter("Generator.render") > renders, "without Full Frame, the pan rendered nothing")
