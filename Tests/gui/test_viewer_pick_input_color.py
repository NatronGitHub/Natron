# The colour picker on the input of the viewed node (#96): Ctrl+Alt+click picks, at the pixel under the pointer, the
# colour of the input of the node that the viewer shows, which the viewer would show if this node were disabled;
# Ctrl+Alt+Shift+drag picks its average over a rectangle. The colour goes to the information bar and to the colour
# parameters whose picker is on. The input is the main one, B for a Merge; a Dot under the viewer is not the viewed
# node; a node without input has nothing to pick. A Group is one node: the pick is what enters it, not an image inside
# it. Both rectangles also read an image whose pixels are not square. With a wipe, each information bar shows the input
# of its own node (A, B), and the colour parameters get that of A.
# The image is net.natron.test.Ramp (Tests/OfxTestPlugin/NatronTestPluginDepth.cpp): 512x256, R = G = B = x / 512.
# NatronGuiTest: timeout 300
# (about 40 s alone, but 120 s on a loaded machine: many set-ups, each with a few picks)
import re

import NatronEngine
import NatronGuiTest
from natrontest import *

RAMP = "net.natron.test.Ramp"
GRADE = "net.sf.openfx.GradePlugin"
MERGE = "net.sf.openfx.MergePlugin"
REFORMAT = "net.sf.openfx.Reformat"
FULL_SCALE = "net.natron.test.DepthShort"  # copies its source; it only renders at full scale
DOT = "fr.inria.built-in.Dot"
GROUP = "fr.inria.built-in.Group"
VIEWER = "fr.inria.built-in.Viewer"
for plugin in (RAMP, GRADE, MERGE, REFORMAT, FULL_SCALE):
    require_plugin(plugin)

viewer = viewer_node(app)
ramp = app.createNode(RAMP)
grade = app.createNode(GRADE)
grade.connectInput(0, ramp)
GAIN = 0.25
for c in range(3):
    grade.getParam("multiply").setValue(GAIN, c)
viewer.connectInput(0, grade)
PIXEL = 4  # the size of a pixel of the mipmap level that the viewer shows now, from which it reads the colours
align_viewer("Viewer1", PIXEL, 256, 128)
Y = 128.5
VIEWER_NAME = "Viewer1"  # the viewer that the functions below use
TOL = 2e-5  # the information bar shows 5 decimals


def info_text(name):
    """The text of an info bar label, without its HTML markup."""
    return re.sub(r"<[^>]*>", "", find_widget(name).text()).strip()


def info_red():
    """The red value that the info bar shows."""
    values = [v for v in info_text("infoRGBA").split() if v != "~"]
    check(len(values) == 4, "the info bar shows %r, not 4 values" % info_text("infoRGBA"))
    return float(values[0].strip("~"))


def hover(px):
    """Move the pointer to px: the x of the centre of the pixel under it, of the mipmap level."""
    NatronGuiTest.penEvent(VIEWER_NAME, "move", px, Y, "none")
    wait_idle()
    return pixel_center(px, PIXEL)


def pick(px, modifiers):
    """A click with modifiers at px: the ramp's value there."""
    x = hover(px)
    NatronGuiTest.penEvent(VIEWER_NAME, "press", px, Y, "left", modifiers)
    NatronGuiTest.penEvent(VIEWER_NAME, "release", px, Y, "left", modifiers)
    wait_idle()
    return x / 512.0


def pick_rectangle(x1, x2, modifiers):
    """A drag with modifiers that picks the average of the pixels of x = x1..x2, multiples of their size."""
    NatronGuiTest.drag(VIEWER_NAME, x1, 64, x2, 192, steps=8, modifiers=modifiers)
    wait_idle()


def end_picking(px=64.5):
    """A click without modifier ends the picking: the info bar follows the pointer again."""
    NatronGuiTest.penEvent(VIEWER_NAME, "press", px, Y, "left")
    NatronGuiTest.penEvent(VIEWER_NAME, "release", px, Y, "left")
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
NatronGuiTest.penEvent(VIEWER_NAME, "press", 100.5, Y, "left", "Ctrl+Alt")
NatronGuiTest.penEvent(VIEWER_NAME, "move", 300.5, Y, "left", "Ctrl+Alt")
wait_idle()
check_close(info_red(), pixel_center(300.5, PIXEL) / 512.0, TOL, "Ctrl+Alt+drag to x = 300")
NatronGuiTest.penEvent(VIEWER_NAME, "release", 300.5, Y, "left", "Ctrl+Alt")
end_picking()

# Ctrl+Alt+Shift+drag: the average of the rectangle x = 192..320, 0.5 in the ramp; then Ctrl+Shift+drag, of the image
for modifiers, expected in (("Ctrl+Alt+Shift", 0.5), ("Ctrl+Shift", 0.5 * GAIN)):
    pick_rectangle(192, 320, modifiers)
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
# a rectangle without a pixel (a click without a drag, or, zoomed in, a drag inside a pixel, on
# one side of its centre) picks nothing, and the picker of the parameter stays on for the next rectangle
for size in (0, 0.2):
    white_before = [white.getValue(c) for c in range(3)]
    if size:
        v = app.getViewer("Viewer1")
        v.setZoom(8)
        v.setCenter(100.5, 100.5)
        wait_idle()
    NatronGuiTest.drag(VIEWER_NAME, 100.05, 100.05, 100.05 + size, 100.05 + size, steps=1, modifiers="Ctrl+Alt+Shift")
    wait_idle()
    check([white.getValue(c) for c in range(3)] == white_before, "a rectangle of %g pixel set the white point" % size)
    align_viewer("Viewer1", PIXEL, 256, 128)
    pick_rectangle(192, 320 + 100 * size, "Ctrl+Alt+Shift")
    expected = (192 + 320 + 100 * size) / 2.0 / 512.0
    print("white point %r after a rectangle of %g pixel, expected %g"
          % ([white.getValue(c) for c in range(3)], size, expected))
    for c in range(3):
        check_close(white.getValue(c), expected, TOL, "the white point [%d] after a rectangle of %g pixel" % (c, size))
# the same when the cache was cleared: the viewer still shows the Grade, but there is no image to pick at its level
main_window = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui")[0]
clear = find_action(main_window.menuBar().actions(), "Clear Per-Node Cache")
check(clear is not None, "no Clear Per-Node Cache in the menus")
clear.trigger()
wait_idle()
white_before = [white.getValue(c) for c in range(3)]
pick_rectangle(192, 320, "Ctrl+Alt+Shift")
check([white.getValue(c) for c in range(3)] == white_before,
      "a rectangle set the white point after the cache was cleared")
app.getViewer("Viewer1").renderCurrentFrame(False)
wait_idle()
pick_rectangle(192, 320, "Ctrl+Alt+Shift")
print("white point %r after a rectangle without an image, expected 0.5" % [white.getValue(c) for c in range(3)])
for c in range(3):
    check_close(white.getValue(c), 0.5, TOL, "the white point [%d] after a rectangle without an image" % c)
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
    pick_rectangle(320, 448, modifiers)
    check_kept(expected, "%s+drag over x = 320..448, pixel aspect ratio 2" % modifiers)
    end_picking()
grade.disconnectInput(0)
check(grade.connectInput(0, ramp), "the Grade is not connected to the ramp")
wait_idle()


def add_group(parent, source, depth):
    """A Group in parent (the project or a Group), with source on its input, that multiplies the image by GAIN twice,
    the second time in a Group inside it if depth is 2. Returns the Group and its Input node."""
    group = app.createNode(GROUP, -1, parent)
    # a new Group may have these nodes already
    source_in, output = [(nodes_of(group, p) or [app.createNode(p, -1, group)])[0]
                         for p in ("fr.inria.built-in.Input", "fr.inria.built-in.Output")]
    first = app.createNode(GRADE, -1, group)
    check(first.connectInput(0, source_in), "the first Grade of the Group")
    if depth == 2:
        last = add_group(group, first, 1)[0]
    else:
        last = app.createNode(GRADE, -1, group)
        check(last.connectInput(0, first), "the last Grade of the Group")
        for c in range(3):
            last.getParam("multiply").setValue(GAIN, c)
    for c in range(3):
        first.getParam("multiply").setValue(GAIN, c)
    output.disconnectInput(0)
    check(output.connectInput(0, last), "the Output of the Group")
    check(group.connectInput(0, source), "the input of the Group")
    return group, source_in


# a Group of two Grades, a Group that contains another one, and a Dot after it
for depth in (1, 2):
    group, source_in = add_group(app, ramp, depth)
    view(group)
    value = hover(400.5) / 512.0
    check_close(info_red(), value * GAIN ** (depth + 1), TOL, "the pointer on the Group, depth %d" % depth)
    check_kept(pick(400.5, "Ctrl+Alt"), "Ctrl+Alt+click on the Group, depth %d" % depth)
    end_picking()
dot.disconnectInput(0)
check(dot.connectInput(0, group), "the Dot is not connected to the Group")
view(dot)
check_kept(pick(400.5, "Ctrl+Alt"), "Ctrl+Alt+click on a Dot after the Group")
end_picking()
# the Grade after the Group: its input is the result of the Group
grade.disconnectInput(0)
check(grade.connectInput(0, group), "the Grade is not connected to the Group")
view(grade)
check_kept(pick(400.5, "Ctrl+Alt") * GAIN ** 3, "Ctrl+Alt+click on the Grade after the Group")
end_picking()
grade.disconnectInput(0)
check(grade.connectInput(0, ramp), "the Grade is not connected to the ramp")
wait_idle()

# a Viewer inside a Group, on an Input of the Group: the viewed node is the one connected to the Group
group, source_in = add_group(app, grade, 1)
inside = app.createNode(VIEWER, -1, group)
inside.disconnectInput(0)
check(inside.connectInput(0, source_in), "the Viewer in the Group is not connected")
wait_idle()
VIEWER_NAME = "Inside"
check(inside.setScriptName(VIEWER_NAME), "the Viewer in the Group is not renamed")
wait_idle()
tabs = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerTab" and w.objectName() != "Viewer1")
check(len(tabs) == 1, "%d viewers besides Viewer1" % len(tabs))
show_tab(tabs[0].objectName())  # the name of its tab is not that of the viewer
align_viewer(VIEWER_NAME, PIXEL, 256, 128, "%s.%s" % (group.getScriptName(), VIEWER_NAME))
check_close(hover(400.5) / 512.0 * GAIN, info_red(), TOL, "the pointer in the Viewer of the Group")
check_kept(pick(400.5, "Ctrl+Alt"), "Ctrl+Alt+click in the Viewer of the Group")
end_picking()
VIEWER_NAME = "Viewer1"
show_tab(VIEWER_NAME)

# an input that only renders at full scale, from a source at full scale ("Render high def. upstream"), in a zoomed-out
# viewer (mipmap level 3): a pixel is the average of 8x8 pixels of the input, whose source must be rendered for all of
# them
# (the images already in the cache would hide it: the source is animated and no settings panel is open below it, so that
# its image and that of the full-scale node are not cached)
half = app.createNode(GRADE)
check(half.connectInput(0, ramp), "the Grade is not connected to the ramp")
frame = app.getViewer("Viewer1").getCurrentFrame()
for c in range(3):
    half.getParam("multiply").setValueAtTime(0.5, frame, c)
    half.getParam("multiply").setValueAtTime(0.25, frame + 10, c)
full_scale = app.createNode(FULL_SCALE)
check(full_scale.connectInput(0, half), "the full-scale node is not connected to its source")
full_scale.getParam("highDefUpstream").setValue(True)
top = app.createNode(GRADE)
check(top.connectInput(0, full_scale), "the Grade is not connected to the full-scale node")
for c in range(3):
    top.getParam("multiply").setValue(GAIN, c)
view(top)
PIXEL = 8
align_viewer("Viewer1", PIXEL, 256, 128)
for px in (200.5, 400.5):
    value = pick(px, "Ctrl+Alt") * 0.5
    print("Ctrl+Alt+click, zoomed out: %g, expected %g" % (info_red(), value))
    # not TOL: the image goes through 16 bits. If a column of the 8x8 pixels were missing, the value would be
    # 1/8 smaller: 0.025 at x = 200
    check_close(info_red(), value, 0.004, "Ctrl+Alt+click on the Grade, zoomed out")
    end_picking()
PIXEL = 4
align_viewer("Viewer1", PIXEL, 256, 128)

# a pick on the ramp, which has no input, also ends an earlier pick: the viewer is painted again, without its mark, and
# the info bar follows the pointer again; the same with a rectangle
QtCore, QtGui, QtWidgets = qt_modules()


class Paints(QtCore.QObject):
    """Counts the paint events of the widget that it filters."""
    count = 0

    def eventFilter(self, obj, event):
        if event.type() == QtCore.QEvent.Paint:
            self.count += 1
        return False


view(ramp)
gl = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerGL" and w.isVisible())
check(len(gl) == 1, "%d viewers shown" % len(gl))
paints = Paints()
gl[0].installEventFilter(paints)
check_kept(pick(400.5, "Ctrl"), "Ctrl+click on the ramp")
hover(100.5)
paints.count = 0
NatronGuiTest.penEvent(VIEWER_NAME, "press", 100.5, Y, "left", "Ctrl+Alt")
wait_idle()
print("paint events after a Ctrl+Alt+click on the ramp: %d" % paints.count)
check(paints.count > 0, "the mark of the earlier pick is still drawn after a Ctrl+Alt+click on the ramp")
NatronGuiTest.penEvent(VIEWER_NAME, "release", 100.5, Y, "left", "Ctrl+Alt")
gl[0].removeEventFilter(paints)
for px in (100.5, 300.5):
    check_close(hover(px) / 512.0, info_red(), TOL, "the pointer after a Ctrl+Alt+click on the ramp")
pick_rectangle(192, 320, "Ctrl+Alt+Shift")
for px in (100.5, 300.5):
    check_close(hover(px) / 512.0, info_red(), TOL, "the pointer after a Ctrl+Alt+Shift+drag on the ramp")

# a wipe between two Grades, of the ramp (A) and of half of it (B): each information bar shows the input of its Grade,
# and the white point, whose picker is on, gets that of A
B_GAIN = 0.5
half_ramp = app.createNode(GRADE)
grade_b = app.createNode(GRADE)
check(half_ramp.connectInput(0, ramp) and grade_b.connectInput(0, half_ramp), "the Grades of the input B")
for c in range(3):
    half_ramp.getParam("multiply").setValue(B_GAIN, c)
    grade_b.getParam("multiply").setValue(GAIN, c)
view(grade)
check(viewer.connectInput(1, grade_b), "the viewer is not connected to the Grade of the input B")
v = app.getViewer("Viewer1")
v.setAInput(0)
v.setBInput(1)
v.setCompositingOperator(NatronEngine.Natron.ViewerCompositingOperatorEnum.eViewerCompositingOperatorWipeUnder)
wait_idle()
check((v.getAInput(), v.getBInput()) == (0, 1), "the inputs of the wipe: %d, %d" % (v.getAInput(), v.getBInput()))
bars = []
for name in ("viewerInfoA", "viewerInfoB"):
    bar = find_widget(name)
    bars += [w for w in find_widgets(lambda w: w.objectName() == "infoRGBA") if bar.isAncestorOf(w)]
check(len(bars) == 2, "%d information bars in Viewer1" % len(bars))


def check_wipe(expected, what):
    """The bars show expected (A) and its half (B), and the white point is expected."""
    values = [float(re.sub(r"<[^>]*>", "", w.text()).replace("~", " ").split()[0]) for w in bars]
    picked = [white.getValue(c) for c in range(3)]
    print("%s with a wipe: A %g, B %g, white point %r, expected %g" % (what, values[0], values[1], picked, expected))
    check_close(values[0], expected, TOL, "%s with a wipe: the bar of A" % what)
    check_close(values[1], expected * B_GAIN, TOL, "%s with a wipe: the bar of B" % what)
    for c in range(3):
        check_close(picked[c], expected, TOL, "%s with a wipe: the white point [%d]" % (what, c))


open_settings_panel(grade)
mouse_click(swatches[0], swatches[0].width() // 2, swatches[0].height() // 2)
wait_idle()
check_wipe(pick(400.5, "Ctrl+Alt"), "Ctrl+Alt+click")
pick_rectangle(192, 320, "Ctrl+Alt+Shift")
check_wipe(0.5, "Ctrl+Alt+Shift+drag")
end_picking()

# the wipe turned off, and the ramp, which has no input, as A: B is not shown any more, so there is nothing to pick
# from, and the information bar goes on following the pointer
v.setCompositingOperator(NatronEngine.Natron.ViewerCompositingOperatorEnum.eViewerCompositingOperatorNone)
view(ramp)
v.setAInput(0)
v.setBInput(1)
wait_idle()
check((v.getAInput(), v.getBInput()) == (0, 1), "the inputs without a wipe: %d, %d" % (v.getAInput(), v.getBInput()))
check(v.getCompositingOperator() == NatronEngine.Natron.ViewerCompositingOperatorEnum.eViewerCompositingOperatorNone,
      "the wipe is on again")


def check_following(what):
    """The bar of A follows the pointer."""
    for px in (100.5, 300.5):
        x = hover(px)
        text = re.sub(r"<[^>]*>", "", bars[0].text()).replace("~", " ").split()
        print("%s after a wipe: the bar of A %r at x = %g" % (what, text, x))
        check(len(text) == 4 and text[0] != "?" and abs(float(text[0]) - x / 512.0) <= TOL,
              "the pointer after a %s on the ramp, the wipe turned off: %r" % (what, text))


pick(400.5, "Ctrl+Alt")
check_following("Ctrl+Alt+click")
pick_rectangle(192, 320, "Ctrl+Alt+Shift")
check_following("Ctrl+Alt+Shift+drag")
