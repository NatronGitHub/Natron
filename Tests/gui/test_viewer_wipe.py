# Viewer inputs A and B and the wipe (#2316): the input connected last is shown as A, the A menu of the viewer
# chooses A, W toggles the wipe between A and B (W-Under), the B menu (enabled with any compositing operator)
# chooses B, the compositing menu sets the operator, a drag of the wipe centre moves the split, Shift+F centres the
# wipe under the pointer, the number keys show an input as A (Shift: as B) and, in the viewer, turn the wipe on when A
# and B differ (the Preferences' "Automatically enable wipe", on by default), and Switch Input A and B swaps them.
# Checked on the displayed pixels of a red and a blue constant on the viewer's inputs 1 and 2.
import NatronEngine
import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
require_plugin(CONSTANT)

Operator = NatronEngine.Natron.ViewerCompositingOperatorEnum

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
red = app.createNode(CONSTANT)
red.getParam("color").set(1.0, 0.0, 0.0, 1.0)
blue = app.createNode(CONSTANT)
blue.getParam("color").set(0.0, 0.0, 1.0, 1.0)
viewer.connectInput(0, red)
viewer.connectInput(1, blue)
give_viewer_room()  # room for the image and the overlays on a small screen
fit_viewer()
cx, cy = rod_center(red)
rod = red.getRegionOfDefinition(1, 0)
width = rod.right() - rod.left()


def color_at(px, py):
    """'red', 'blue' or the displayed colour at (px, py)."""
    r, g, b, a = NatronGuiTest.getDisplayedPixel("Viewer1", px, py)
    if r > 200 and b < 50:
        return "red"
    if b > 200 and r < 50:
        return "blue"
    return (r, g, b)


def check_colors(expected, what, offset=0.25):
    """The colours left and right of the centre (cx +/- offset * width), after a redraw."""
    v.redraw()
    wait_idle()
    got = (color_at(cx - offset * width, cy), color_at(cx + offset * width, cy))
    print("%s: %r" % (what, got))
    check(got == expected, "%s: displayed %r left and right of the centre, expected %r" % (what, got, expected))


# a viewer shows the input connected last as A, without wipe
check(v.getCompositingOperator() == Operator.eViewerCompositingOperatorNone, "a new viewer has a wipe")
check(v.getAInput() == 1, "input A is %d, not 1 (the last connected)" % v.getAInput())
check_colors(("blue", "blue"), "input A")

# the A menu: show the red constant as A
choose("viewerInputA", red.getScriptName())
check(v.getAInput() == 0, "A menu: input A is %d, not 0" % v.getAInput())
check_colors(("red", "red"), "input A set to the red constant")

# the B menu is disabled without a compositing operator
items = menu_items("viewerInputB")
print("B menu without wipe: %r" % items)
check(blue.getScriptName() in items and not any(items.values()), "the B menu without wipe: %r" % items)

# W: wipe under, then the B menu chooses B
NatronGuiTest.sendKey("Viewer1", "W")
wait_idle()
check(v.getCompositingOperator() == Operator.eViewerCompositingOperatorWipeUnder,
      "W set the operator %s, not WipeUnder" % v.getCompositingOperator())
choose("viewerInputB", blue.getScriptName())
check(v.getBInput() == 1, "B menu: input B is %d, not 1" % v.getBInput())
v.redraw()
wait_idle()
left, right = color_at(cx - 0.25 * width, cy), color_at(cx + 0.25 * width, cy)
print("wipe: left %r, right %r" % (left, right))
check({left, right} == {"blue", "red"}, "the wipe shows %r and %r, not red and blue" % (left, right))

# drag the wipe centre to the right: the point between the old and the new centre changes sides
NatronGuiTest.drag("Viewer1", cx, cy, cx + 0.375 * width, cy, steps=10)
wait_idle()
check_colors((left, left), "the wipe centre dragged to the right", offset=0.25)
# away from the wipe handle, drawn around the centre
far = (cx + 0.45 * width, cy + 0.3 * (rod.top() - rod.bottom()))
check(color_at(*far) == right, "right of the dragged wipe centre: %r" % (color_at(*far),))

# Shift+F: the wipe centre under the pointer (the last pen event), here the image centre again
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
NatronGuiTest.sendKey("Viewer1", "Shift+F")
wait_idle()
check_colors((left, right), "Shift+F at the image centre")

# W: no wipe, A only; W again: the wipe again
NatronGuiTest.sendKey("Viewer1", "W")
wait_idle()
check(v.getCompositingOperator() == Operator.eViewerCompositingOperatorNone,
      "W with a wipe: %s" % v.getCompositingOperator())
check_colors(("red", "red"), "W with a wipe")
NatronGuiTest.sendKey("Viewer1", "W")
wait_idle()
check(v.getCompositingOperator() == Operator.eViewerCompositingOperatorWipeUnder,
      "W without wipe: %s" % v.getCompositingOperator())
check_colors((left, right), "W without wipe")
NatronGuiTest.sendKey("Viewer1", "W")
wait_idle()

# the compositing menu: stack under shows B everywhere (A is under it)
choose("viewerCompositing", "S-Under")
check(v.getCompositingOperator() == Operator.eViewerCompositingOperatorStackUnder,
      "S-Under in the menu: %s" % v.getCompositingOperator())
check_colors(("blue", "blue"), "S-Under")
# the B menu is enabled with any compositing operator, a stack one too
items = menu_items("viewerInputB")
check(items.get(blue.getScriptName()), "the B menu with S-Under: %r" % items)
choose("viewerCompositing", " - ")
check(v.getCompositingOperator() == Operator.eViewerCompositingOperatorNone,
      "' - ' in the menu: %s" % v.getCompositingOperator())

# the number keys show that input of the viewer as A, Shift+number as B
NatronGuiTest.sendKey("Viewer1", "1")
wait_idle()
check(v.getAInput() == 0, "the 1 key: input A is %d, not 0" % v.getAInput())
check(v.getCompositingOperator() == Operator.eViewerCompositingOperatorWipeUnder,
      "the 1 key (A red, B blue): the operator is %s, not the wipe" % v.getCompositingOperator())
check_colors(("red", "blue"), "the 1 key")
NatronGuiTest.sendKey("Viewer1", "2")
wait_idle()
check(v.getAInput() == 1, "the 2 key: input A is %d, not 1" % v.getAInput())
check_colors(("blue", "blue"), "the 2 key")
NatronGuiTest.sendKey("Viewer1", "1")
NatronGuiTest.sendKey("Viewer1", "Shift+2")
wait_idle()
check(v.getBInput() == 1, "Shift+2: input B is %d, not 1" % v.getBInput())
check(v.getAInput() == 0, "Shift+2: input A is %d, not 0" % v.getAInput())

# Switch Input A and B, in the viewer's right-click menu (its key, Return, acts only while the viewer has the
# keyboard focus, which synthetic events don't give); twice, back to A red and B blue
for a, b in ((1, 0), (0, 1)):
    NatronGuiTest.setDialogAnswers(["Switch Input A and B"])
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
    NatronGuiTest.penEvent("Viewer1", "press", cx, cy, "right")
    NatronGuiTest.penEvent("Viewer1", "release", cx, cy, "right")
    wait_idle()
    check((v.getAInput(), v.getBInput()) == (a, b), "Switch Input A and B: inputs A and B are %d and %d, not %d and %d"
          % (v.getAInput(), v.getBInput(), a, b))

# the A menu: the blue constant as A again
choose("viewerInputA", blue.getScriptName())
check(v.getAInput() == 1, "A menu: input A is %d, not 1" % v.getAInput())
check_colors(("blue", "blue"), "input A set to the blue constant")
