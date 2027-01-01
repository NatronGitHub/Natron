# The colour pickers, and the colour and the position of the information bar, are those of the image pixel that the viewer
# displays under the pointer, in x and in y: at 100 %, whether or not the pixels of the image are aligned with those of
# the screen, zoomed in, zoomed out, and with a pixel aspect ratio of 2. So are those of the other viewer when the viewers
# are synchronized, also if their heights differ, as the pointer moves and after a render. A rectangle averages the pixels
# whose centre is inside it: at 100 %, those displayed there.
# The pickers took the corner of the screen's pixel instead of its centre: the row above in an aligned viewer at 100 %.
# The image has an edge in y (red is 0 below y = 100) and one in x (green is 0 on the left of x = 200).
# NatronGuiTest: timeout 300
# (1 to 2 minutes on a loaded machine: a few events for each pixel)
import re

import NatronGuiTest
from natrontest import *

RAMP = "net.sf.openfx.Ramp"
GRADE = "net.sf.openfx.GradePlugin"
REFORMAT = "net.sf.openfx.Reformat"
for plugin in (RAMP, GRADE, REFORMAT):
    require_plugin(plugin)

X, Y = 200, 100
viewer = viewer_node(app)


def add_edge(source, point0, point1):
    """A Ramp from black, up to point0, to white, from point1; if it has a source, only in green, over it."""
    node = app.createNode(RAMP)
    if source is not None:
        check(node.connectInput(0, source), "the Ramp is not connected")
        for channel in "RBA":
            node.getParam("NatronOfxParamProcess" + channel).setValue(False)
    node.getParam("rampInteractOpen").setValue(False)
    for name, value in (("Point0", point0), ("Point1", point1), ("Color0", (0, 0, 0, 1)), ("Color1", (1, 1, 1, 1))):
        # openfx-misc renamed them: point0 is now rampPoint0
        (node.getParam("ramp" + name) or node.getParam(name.lower())).set(*value)
    return node


edges = add_edge(None, (0, Y - 0.25), (0, Y - 0.249))
edges = add_edge(edges, (X - 0.25, 0), (X - 0.249, 0))
# Ctrl+Alt+click picks the input of the node shown
shown = app.createNode(GRADE)
check(shown.connectInput(0, edges), "the Grade is not connected")
viewer.disconnectInput(0)
check(viewer.connectInput(0, shown), "the viewer is not connected")
wait_idle()
failures = []


def compare(value, expected, what):
    print("%s: %r, expected %r" % (what, value, expected))
    if value != expected:
        failures.append("%s: %r, not %r" % (what, value, expected))


def info_text(name, label):
    """The text label of the information bar of the viewer name (the one that is shown)."""
    tabs = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerTab" and w.objectName() == name)
    check(len(tabs) == 1, "%d viewer tabs named %s" % (len(tabs), name))
    texts = [re.sub(r"<[^>]*>", "", w.text()).replace("~", " ").strip()
             for w in find_widgets(lambda w: w.objectName() == label) if tabs[0].isAncestorOf(w)]
    return next((t for t in texts if t), "")


def info_color(name="Viewer1"):
    """The red and the green of the information bar."""
    values = info_text(name, "infoRGBA").split()
    if len(values) != 4 or "?" in values:
        return -1.0, -1.0  # no colour
    return float(values[0]), float(values[1])


def sides(color):
    """On which side of each edge the color is: (right of x = X, above y = Y); None without a colour."""
    if min(color) < 0:
        return None
    return color[1] > 0.5, color[0] > 0.5


def place(zoom, dx, dy, name="Viewer1"):
    """Zoom, with the corner of a widget pixel at (X + dx, Y + dy). Returns the widget coordinates of that corner."""
    ui = app.getViewer(name)
    width, height = NatronGuiTest.getWidgetPosition(name, X, Y)[2:]
    i, j = width // 2, height // 2
    ui.setZoom(zoom)
    ui.setCenter(X + dx + (width / 2.0 - i) / zoom, Y + dy - (height / 2.0 - j) / zoom)
    wait_idle()
    pos = ui.canvasToWidget(X + dx, Y + dy)
    check(abs(pos[0] - i) < 1e-3 and abs(pos[1] - j) < 1e-3, "the corner (%d, %d) is at %r" % (i, j, pos))
    return i, j


def pen(action, i, j, button="none", modifiers="", wait=True):
    """A mouse event in the widget pixel (i, j): a position that is rounded to (i, j) as well as in this pixel."""
    x, y = app.getViewer("Viewer1").widgetToCanvas(i + 0.25, j + 0.25)
    NatronGuiTest.penEvent("Viewer1", action, x, y, button, modifiers)
    if wait:
        wait_idle()


def click(i, j, modifiers=""):
    """A click in the widget pixel (i, j); without modifiers, it ends the picking."""
    pen("press", i, j, "left", modifiers, wait=False)
    pen("release", i, j, "left", modifiers)


def displayed(i, j):
    """The sides that the viewer displays at the widget pixel (i, j)."""
    x, y = app.getViewer("Viewer1").widgetToCanvas(i + 0.25, j + 0.25)
    return sides([v / 255.0 for v in NatronGuiTest.getDisplayedPixel("Viewer1", x, y)])


def check_pixels(i, j, what, par=1, others=()):
    """The pointer and the picks in the 4 widget pixels on the diagonal around the corner (i, j), which crosses both
    edges, give what the viewer displays there, in the viewers others too."""
    app.getViewer("Viewer1").redraw()
    wait_idle()
    pixels = [(i + d, j - d) for d in range(-2, 2)]  # y goes up in the image, down in the widget
    expected = [displayed(*p) for p in pixels]  # before the picks, whose mark covers the pixel
    check(expected[0] == (False, False) and expected[-1] == (True, True), "%s: the viewer displays %r" % (what, expected))
    for d, pixel, side in zip(range(-2, 2), pixels, expected):
        where = "%s, pixel %+d" % (what, d)
        pen("move", *pixel)
        m = re.match(r"x=(-?\d+) y=(-?\d+)$", info_text("Viewer1", "infoMouse"))
        compare((int(m.group(1)) >= X // par, int(m.group(2)) >= Y), side, "%s: the position" % where)
        for name in ("Viewer1",) + others:
            compare(sides(info_color(name)), side, "%s: the pointer, %s" % (where, name))
        for modifiers in ("Ctrl", "Ctrl+Alt"):
            click(*pixel, modifiers=modifiers)
            for name in ("Viewer1",) + others:
                compare(sides(info_color(name)), side, "%s: %s+click, %s" % (where, modifiers, name))
            click(*pixel)


# dx and dy never put on an edge, where either side is right, the centre of a widget pixel, or that of the screen pixel
# that displayed() reads, the first of two with a scale factor of 2
for zoom, offsets in ((1.0, ((0, 0), (0.1, 0.1), (0.9, 0.9))), (4.0, ((0, 0),)), (0.5, ((0.03, 0.03),))):
    for dx, dy in offsets:
        i, j = place(zoom, dx, dy)
        check_pixels(i, j, "zoom %g, offset %g" % (zoom, dx))

# a rectangle over 5x5 widget pixels, 3 on the left of the corner and 2 below it
for offset in (0, 0.1, 0.9):
    i, j = place(1.0, offset, offset)
    app.getViewer("Viewer1").redraw()
    wait_idle()
    expected = (sum(displayed(i, j + d)[1] for d in range(-3, 2)) / 5.0,
                sum(displayed(i + d, j)[0] for d in range(-3, 2)) / 5.0)
    for modifiers in ("Ctrl+Shift", "Ctrl+Alt+Shift"):
        pen("move", i - 3, j - 3)
        pen("press", i - 3, j - 3, "left", modifiers, wait=False)
        pen("move", i + 2, j + 2, "left", modifiers, wait=False)
        pen("release", i + 2, j + 2, "left", modifiers)
        compare(tuple(round(c, 3) for c in info_color()), expected, "%s+drag over 5x5 pixels, offset %g" % (modifiers, offset))
        click(i, j)

# zoomed in, a rectangle inside a pixel picks it if its centre is in the rectangle, and nothing otherwise
i, j = place(8.0, 0, 0)
for end, expected in ((6, (True, True)), (3, None)):
    pen("move", i + 2, j - 2)
    pen("press", i + 2, j - 2, "left", "Ctrl+Shift", wait=False)
    pen("move", i + end, j - end, "left", "Ctrl+Shift", wait=False)
    pen("release", i + end, j - end, "left", "Ctrl+Shift")
    compare(sides(info_color()), expected, "a drag from 2/8 to %d/8 of a pixel" % end)
    click(i, j)

# two synchronized viewers, side by side: Viewer1 has no timeline, and is higher than Viewer2
second = app.createNode("fr.inria.built-in.Viewer")
check(second.getScriptName() == "Viewer2", "the viewer is named %s" % second.getScriptName())
second.disconnectInput(0)
check(second.connectInput(0, shown), "Viewer2 is not connected")
wait_idle()
pane = find_widget("Viewer1")
while pane.metaObject().className() != "Natron::TabWidget":
    pane = pane.parentWidget()
check(app.moveTab("Viewer2", app.getTabWidget(pane.objectName()).splitHorizontally()), "Viewer2 is not moved")
app.getViewer("Viewer1").setTimelineVisible(False)
wait_idle()
click_widget("viewerSync")
i, j = place(1.0, 0, 0)
heights = [NatronGuiTest.getWidgetPosition(name, X, Y)[3] for name in ("Viewer1", "Viewer2")]
print("heights: %r" % heights)
check(heights[0] > heights[1], "Viewer1 is not higher")
check_pixels(i, j, "synchronized", others=("Viewer2",))


def check_render(name, x, y):
    """After a render too, both viewers show the colour under the pointer, at (x, y) in the viewer name."""
    NatronGuiTest.penEvent(name, "move", x, y, "none")
    wait_idle()
    for when in ("the pointer moved", "after a render"):
        for viewer_name in ("Viewer1", "Viewer2"):
            compare(sides(info_color(viewer_name)), (x > X, y > Y),
                    "synchronized, the pointer in %s, %s: %s" % (name, when, viewer_name))
            if when == "the pointer moved":
                app.getViewer(viewer_name).renderCurrentFrame(False)
        wait_idle()


# the bottom of the image at the bottom of both viewers, and the pointer lower in Viewer1 than Viewer2 is high
app.getViewer("Viewer1").setCenter(X, heights[0] / 2.0)
wait_idle()
check_render("Viewer1", X + 2.25, 4.75)
check_render("Viewer2", X + 2.25, 4.75)
click_widget("viewerSync")

# a pixel aspect ratio of 2: the same image in half as many columns
anamorphic = app.createNode(REFORMAT)
check(anamorphic.connectInput(0, edges), "the Reformat is not connected")
for name, option in (("reformatType", "box"), ("resize", "distort")):
    param = anamorphic.getParam(name)
    param.set(next(o for o in range(param.getNumOptions()) if param.getOption(o).lower().startswith(option)))
fmt = edges.getOutputFormat()
anamorphic.getParam("boxSize").set((fmt.x2 - fmt.x1) // 2, fmt.y2 - fmt.y1)
anamorphic.getParam("boxPar").set(2.0)
anamorphic.getParam("boxFixed").set(True)
shown.disconnectInput(0)
check(shown.connectInput(0, anamorphic), "the Grade is not connected to the Reformat")
wait_idle()
check(shown.getPixelAspectRatio() == 2.0, "the pixel aspect ratio is %g" % shown.getPixelAspectRatio())
i, j = place(1.0, 0, 0)
check_pixels(i, j, "pixel aspect ratio 2", par=2)

# in the proxy mode too, the mark of a pick is on the pixel picked: here in the black part of the image
shown.disconnectInput(0)
check(shown.connectInput(0, edges), "the Grade is not connected to the edges")
ui = app.getViewer("Viewer1")
for proxy in (False, True):
    ui.setProxyModeEnabled(proxy)
    wait_idle()
    i, j = place(8.0, 0, 0)
    i, j = i - 12, j + 12
    app.getViewer("Viewer1").redraw()
    wait_idle()
    before = displayed(i, j)
    click(i, j, "Ctrl")
    ui.redraw()
    wait_idle()
    x, y = ui.widgetToCanvas(i + 0.25, j + 0.25)
    marked = NatronGuiTest.getDisplayedPixel("Viewer1", x, y)[0] > 127
    compare((before, marked), ((False, False), True), "the mark of the pick, %s" % ("proxy mode" if proxy else "no proxy"))
    click(i, j)
ui.setProxyModeEnabled(False)

check(not failures, "%d differences from the pixel displayed: %s" % (len(failures), "; ".join(failures)))
