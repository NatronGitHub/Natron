# A Smear stroke drawn in the viewer (#2396): over an edge between a dark region (left) and a bright one (right), a
# drag with the Smear tool (X selects the effect tools: Blur, then Smear) from the dark side into the bright one drags
# the dark colour along the drag: right of the edge, under the stroke, the image is darker; away from the stroke, the
# edge is unchanged. The smear was rendered, but its dots moved the image by a fraction of a pixel, rounded to none.
import NatronGuiTest
from natrontest import *

ROTOPAINT = "fr.inria.built-in.RotoPaint"
CONSTANT = "net.sf.openfx.ConstantPlugin"
RECTANGLE = "net.sf.openfx.Rectangle"
# the background and the strokes are made of openfx-misc nodes (RotoDrawableItem::createNodes()); X selects the Blur
# tool first, whose stroke needs CImgBlur (#2457)
for plugin in (CONSTANT, RECTANGLE, "net.sf.openfx.MergePlugin", "net.sf.openfx.RotoPlugin", "net.sf.cimg.CImgBlur"):
    require_plugin(plugin)

viewer = viewer_node(app)
dark = app.createNode(CONSTANT)
dark.getParam("color").set(0.1, 0.1, 0.1, 1.)
cx, cy = rod_center(dark)
bright = app.createNode(RECTANGLE)  # the right half of the format
bright.connectInput(0, dark)
bright.getParam("bottomLeft").set(cx, 0.)
bright.getParam("size").set(4. * cx, 4. * cy)
bright.getParam("softness").set(0.)
bright.getParam("color1").set(0.9, 0.9, 0.9, 1.)
roto = app.createNode(ROTOPAINT)
roto.connectInput(0, bright)
viewer.connectInput(0, roto)
open_settings_panel(roto)
give_viewer_room()  # room for the smear across the edge on a small screen
fit_viewer()
context = roto.getRotoContext()
DARK = srgb8(0.1)
BRIGHT = srgb8(0.9)


def effect_tool():
    """The tool of the effect tool button of the viewer toolbar (its current action), if that button is down."""
    QtWidgets = qt_modules()[2]
    for w in all_widgets():
        if w.metaObject().className() == "Natron::ViewerToolButton" and w.isVisible():
            if "Smear Tool" in [a.text() for a in w.actions()]:
                return w.defaultAction().text() if w.isDown() else None
    return None


check_close(displayed_red(cx - 10, cy), DARK, 3, "the dark side before painting")
check_close(displayed_red(cx + 10, cy), BRIGHT, 3, "the bright side before painting")

for _ in range(4):
    if effect_tool() == "Smear Tool":
        break
    NatronGuiTest.sendKey("Viewer1", "X")
    wait_idle()
check(effect_tool() == "Smear Tool", "X does not select the Smear tool: %r" % effect_tool())
size = roto.getParam("brushSize").get()
print("brush size %g" % size)

# a horizontal smear from 4 brush sizes left of the edge to 4 right of it
NatronGuiTest.drag("Viewer1", cx - 4 * size, cy, cx + 4 * size, cy, steps=40)
wait_idle()
smears = [i for i in roto_items(context) if i.getScriptName().startswith("Smear")]
check(len(smears) == 1, "a Smear drag made %r" % [i.getScriptName() for i in roto_items(context)])
smeared = displayed_red(cx + size / 4., cy)
print("displayed right of the edge, on the stroke: %d (dark %d, bright %d)" % (smeared, DARK, BRIGHT))
check(smeared < BRIGHT - 20, "the smear did not drag the dark colour: %d right of the edge" % smeared)
check_close(displayed_red(cx - size, cy), DARK, 3, "the dark side, on the stroke")
check_close(displayed_red(cx + 6 * size, cy), BRIGHT, 3, "the bright side, past the end of the stroke")
check_close(displayed_red(cx + size / 4., cy + 2 * size), BRIGHT, 3, "the bright side, away from the stroke")

# A second drag continues the stroke (multi-stroke, on by default) with a second sub-stroke, along the edge, from 2 to
# 5 brush sizes below the first one. Its dots move the image along the edge, which stays as it was, and its first dot,
# at its first point, moves nothing: while painting, as in the final render, a sub-stroke starts at its first point,
# not from the last dot of the previous sub-stroke (#2513). The viewer shows the same image while the pen is down
# (the render of each tick of the painting) and once it is released (the final render of the stroke). This passes
# without that fix too: the final render of the previous sub-stroke, after its pen-up, resets the walk.
x0, y0, y1 = cx, cy + 2 * size, cy + 5 * size
probes = [(x0 + dx, y) for y in (y0, (y0 + y1) / 2.) for dx in (-2, -1, 0, 1, 2)]
before = [displayed_red(x, y) for x, y in probes]
NatronGuiTest.penEvent("Viewer1", "move", x0, y0, "none")
NatronGuiTest.penEvent("Viewer1", "press", x0, y0, "left")
for i in range(1, 31):
    NatronGuiTest.penEvent("Viewer1", "move", x0, y0 + (y1 - y0) * i / 30., "none")
wait_idle()
painting = [displayed_red(x, y) for x, y in probes]
NatronGuiTest.penEvent("Viewer1", "release", x0, y1, "left")
wait_idle()
final = [displayed_red(x, y) for x, y in probes]
print("along the edge, before / while painting / final: %r / %r / %r" % (before, painting, final))
smears = [i for i in roto_items(context) if i.getScriptName().startswith("Smear")]
check(len(smears) == 1, "the second drag made %r" % [i.getScriptName() for i in roto_items(context)])
for (x, y), b, p, f in zip(probes, before, painting, final):
    check_close(f, b, 3, "the edge under the second sub-stroke, at (%g, %g)" % (x, y))
    check_close(p, f, 3, "the second sub-stroke while painting and in the final render, at (%g, %g)" % (x, y))
