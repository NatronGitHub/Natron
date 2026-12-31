# The colour picker on the input of the viewed node (#96): Ctrl+Alt+click picks, at the pixel under the pointer, the
# colour of the input of the node that the viewer shows, which the viewer would show if this node were disabled;
# Ctrl+Alt+Shift+drag picks its average over a rectangle. The colour goes to the information bar and to the colour
# parameters whose picker is on. The input is the main one, B for a Merge; a Dot under the viewer is not the viewed
# node; a node without input has nothing to pick. Both rectangles also read an image whose pixels are not square.
# The image is net.natron.test.Ramp (Tests/OfxTestPlugin/NatronTestPluginDepth.cpp): 512x256, R = G = B = x / 512.
import re

import NatronGuiTest
from natrontest import *

RAMP = "net.natron.test.Ramp"
GRADE = "net.sf.openfx.GradePlugin"
MERGE = "net.sf.openfx.MergePlugin"
REFORMAT = "net.sf.openfx.Reformat"
DOT = "fr.inria.built-in.Dot"
for plugin in (RAMP, GRADE, MERGE, REFORMAT):
    require_plugin(plugin)

viewer = viewer_node(app)
ramp = app.createNode(RAMP)
grade = app.createNode(GRADE)
grade.connectInput(0, ramp)
GAIN = 0.25
for c in range(3):
    grade.getParam("multiply").setValue(GAIN, c)
viewer.connectInput(0, grade)
fit_viewer()
Y = 128.5
TOL = 0.004  # the colour of a zoomed-out viewer is read from a mipmap level: the average of a few pixels


def info_text(name):
    """The text of an info bar label, without its HTML markup."""
    return re.sub(r"<[^>]*>", "", find_widget(name).text()).strip()


def info_red():
    """The red value that the info bar shows."""
    values = [v for v in info_text("infoRGBA").split() if v != "~"]
    check(len(values) == 4, "the info bar shows %r, not 4 values" % info_text("infoRGBA"))
    return float(values[0].strip("~"))


def hover(px):
    """Move the pointer to px: the x of the centre of the pixel that the info bar shows under it."""
    NatronGuiTest.penEvent("Viewer1", "move", px, Y, "none")
    wait_idle()
    return int(re.match(r"x=(-?\d+)", info_text("infoMouse")).group(1)) + 0.5


def pick(px, modifiers):
    """A click with modifiers at px: the ramp's value there."""
    x = hover(px)
    NatronGuiTest.penEvent("Viewer1", "press", px, Y, "left", modifiers)
    NatronGuiTest.penEvent("Viewer1", "release", px, Y, "left", modifiers)
    wait_idle()
    return x / 512.0


def end_picking(px=64.5):
    """A click without modifier ends the picking: the info bar follows the pointer again."""
    NatronGuiTest.penEvent("Viewer1", "press", px, Y, "left")
    NatronGuiTest.penEvent("Viewer1", "release", px, Y, "left")
    hover(px)


def check_kept(expected, what):
    """The info bar shows the picked value expected, also after the pointer moves away."""
    print("%s: %g, expected %g" % (what, info_red(), expected))
    check_close(info_red(), expected, TOL, what)
    hover(40.5)
    check_close(info_red(), expected, TOL, "%s, the pointer moved away" % what)


def view(node):
    """Show node in the viewer."""
    viewer.disconnectInput(0)
    check(viewer.connectInput(0, node), "the viewer is not connected to %s" % node.getScriptName())
    wait_idle()


# Ctrl+click: the image shown; Ctrl+Alt+click: the input of the Grade
value = pick(400.5, "Ctrl")
check_kept(value * GAIN, "Ctrl+click on the Grade")
end_picking()
value = pick(400.5, "Ctrl+Alt")
check_kept(value, "Ctrl+Alt+click on the Grade")
end_picking()
value = hover(64.5) / 512.0 * GAIN
check_close(info_red(), value, TOL, "the pointer after the picking")

# held and dragged, the picker follows the pointer
NatronGuiTest.penEvent("Viewer1", "press", 100.5, Y, "left", "Ctrl+Alt")
NatronGuiTest.penEvent("Viewer1", "move", 300.5, Y, "left", "Ctrl+Alt")
wait_idle()
check_close(info_red(), 300.5 / 512.0, 0.01, "Ctrl+Alt+drag to x = 300")
NatronGuiTest.penEvent("Viewer1", "release", 300.5, Y, "left", "Ctrl+Alt")
end_picking()

# Ctrl+Alt+Shift+drag: the average of the rectangle x = 192..320, 0.5 in the ramp; then Ctrl+Shift+drag, of the image
for modifiers, expected in (("Ctrl+Alt+Shift", 0.5), ("Ctrl+Shift", 0.5 * GAIN)):
    NatronGuiTest.drag("Viewer1", 192, 64, 320, 192, steps=8, modifiers=modifiers)
    wait_idle()
    check_kept(expected, "%s+drag over x = 192..320" % modifiers)
    end_picking()

# the white point of the Grade, picked while the viewer shows its result (the picker of the parameter is on): twice the
# same pixel gives twice the same value, since the picked colour does not depend on the white point
open_settings_panel(grade)
QtCore, QtGui, QtWidgets = qt_modules()
white = grade.getParam("white")
widgets = all_widgets()
holders = [w for w in widgets if w.property("paramName") == "white"]
swatches = [w for w in widgets if w.metaObject().className().endswith("ColorPickerLabel")
            and any(h.isAncestorOf(w) for h in holders)]
check(len(swatches) == 1, "%d colour pickers for the white point" % len(swatches))
mouse_click(swatches[0], swatches[0].width() // 2, swatches[0].height() // 2)
wait_idle()
for i in range(2):
    value = pick(400.5, "Ctrl+Alt")
    print("white point %r, expected %g" % ([white.getValue(c) for c in range(3)], value))
    for c in range(3):
        check_close(white.getValue(c), value, TOL, "the picked white point [%d], pick %d" % (c, i))
end_picking()
for c in range(3):
    white.setValue(1.0, c)
wait_idle()

# the same pixel, seen through a Dot, and with the Grade disabled
dot = app.createNode(DOT)
check(dot.connectInput(0, grade), "the Dot is not connected to the Grade")
view(dot)
value = hover(400.5) / 512.0
check_close(info_red(), value * GAIN, TOL, "the pointer on the Dot")
check_kept(pick(400.5, "Ctrl+Alt"), "Ctrl+Alt+click on a Dot after the Grade")
end_picking()
view(grade)
grade.getParam("disableNode").setValue(True)
wait_idle()
check_kept(pick(400.5, "Ctrl+Alt"), "Ctrl+Alt+click on the disabled Grade")
end_picking()
grade.getParam("disableNode").setValue(False)
wait_idle()

# a Merge: its input B, the ramp
merge = app.createNode(MERGE)
labels = [merge.getInputLabel(i) for i in range(merge.getMaxInputCount())]
for label, node in (("A", grade), ("B", ramp)):
    merge.disconnectInput(labels.index(label))
    check(merge.connectInput(labels.index(label), node), "the input %s of the Merge" % label)
view(merge)
hover(400.5)
check(abs(info_red() - 400.5 / 512.0) > 0.1, "the Merge gives the colour of its input B: %g" % info_red())
check_kept(pick(400.5, "Ctrl+Alt"), "Ctrl+Alt+click on the Merge")
end_picking()

# the ramp has no input: nothing is picked, and the info bar goes on following the pointer
view(ramp)
check_close(hover(400.5) / 512.0, info_red(), TOL, "the pointer on the ramp")
pick(400.5, "Ctrl+Alt")
value = hover(100.5) / 512.0
check_close(info_red(), value, TOL, "the pointer after a Ctrl+Alt+click on a node without input")

# pixels that are not square: the ramp in 256 columns of pixel aspect ratio 2, shown at the same place. Both rectangles
# average the columns under them
anamorphic = app.createNode(REFORMAT)
check(anamorphic.connectInput(0, ramp), "the Reformat is not connected to the ramp")
for name, option in (("reformatType", "box"), ("resize", "distort")):
    param = anamorphic.getParam(name)
    param.set(next(i for i in range(param.getNumOptions()) if param.getOption(i).lower().startswith(option)))
fmt = ramp.getOutputFormat()  # the Reformat maps this format, larger than the ramp, to the box
anamorphic.getParam("boxSize").set((fmt.x2 - fmt.x1) // 2, fmt.y2 - fmt.y1)
anamorphic.getParam("boxPar").set(2.0)
anamorphic.getParam("boxFixed").set(True)
wait_idle()
check(anamorphic.getPixelAspectRatio() == 2.0, "the pixel aspect ratio is %g" % anamorphic.getPixelAspectRatio())
grade.disconnectInput(0)
check(grade.connectInput(0, anamorphic), "the Grade is not connected to the Reformat")
view(grade)
for modifiers, expected in (("Ctrl+Shift", 0.75 * GAIN), ("Ctrl+Alt+Shift", 0.75)):
    NatronGuiTest.drag("Viewer1", 320, 64, 448, 192, steps=8, modifiers=modifiers)
    wait_idle()
    check_kept(expected, "%s+drag over x = 320..448, pixel aspect ratio 2" % modifiers)
    end_picking()
grade.disconnectInput(0)
check(grade.connectInput(0, ramp), "the Grade is not connected to the ramp")
wait_idle()
