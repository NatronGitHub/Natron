# The colour pickers with synchronized viewers (the lock button of the viewer): a pick in a viewer also shows, in the
# information bar of the others, the colour of their own image at the same place; the colour parameter whose picker is on
# gets the colour of the viewer that was clicked. The rectangle is the one just drawn, with its keys, not the last one
# drawn in each viewer.
# The image is net.natron.test.Ramp (Tests/OfxTestPlugin/NatronTestPluginDepth.cpp): 512x256, R = G = B = x / 512;
# Viewer1 shows it through a Grade that multiplies it by 0.25, Viewer2 through another one, by 0.5.
import re

import NatronGuiTest
from natrontest import *

RAMP = "net.natron.test.Ramp"
GRADE = "net.sf.openfx.GradePlugin"
for plugin in (RAMP, GRADE):
    require_plugin(plugin)

GAINS = {"Viewer1": 0.25, "Viewer2": 0.5}
PIXEL = 4  # the size of a pixel of the mipmap level that the viewers show, from which they read the colours
TOL = 2e-5  # the information bar shows 5 decimals
ramp = app.createNode(RAMP)
grades = {}
for name in sorted(GAINS):
    viewer = app.getNode(name) or app.createNode("fr.inria.built-in.Viewer")
    check(viewer.getScriptName() == name, "the viewer is named %s, not %s" % (viewer.getScriptName(), name))
    grades[name] = app.createNode(GRADE)
    grades[name].connectInput(0, ramp)
    for c in range(3):
        grades[name].getParam("multiply").setValue(GAINS[name], c)
    viewer.disconnectInput(0)
    check(viewer.connectInput(0, grades[name]), "%s is not connected" % name)
    wait_idle()
    show_tab(name)
    align_viewer(name, PIXEL, 256, 128)


def info_red(name):
    """The red value that the information bar of the viewer name shows."""
    tabs = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerTab" and w.objectName() == name)
    check(len(tabs) == 1, "%d tabs named %s" % (len(tabs), name))
    bars = [w for w in find_widgets(lambda w: w.objectName() == "infoRGBA") if tabs[0].isAncestorOf(w)]
    texts = [re.sub(r"<[^>]*>", "", w.text()).split() for w in bars]
    values = [[v.strip("~") for v in t if v != "~"] for t in texts]
    values = [v for v in values if len(v) == 4]
    check(values, "the information bar of %s shows %r" % (name, texts))
    return float(values[0][0])  # that of the input A comes first


def arm_picker(node, param):
    """Turn on the picker of a colour parameter, with a click on its colour."""
    open_settings_panel(node)
    panel = settings_panel(node)
    holders = find_widgets(lambda w: w.property("paramName") == param and panel.isAncestorOf(w))
    swatches = find_widgets(lambda w: w.metaObject().className().endswith("ColorPickerLabel")
                            and any(h.isAncestorOf(w) for h in holders))
    check(len(swatches) == 1, "%d colour pickers for %s" % (len(swatches), param))
    mouse_click(swatches[0], swatches[0].width() // 2, swatches[0].height() // 2)
    wait_idle()


# an old rectangle in Viewer2, not synchronized yet: x = 32..96, of the image shown
show_tab("Viewer2")
NatronGuiTest.drag("Viewer2", 32, 64, 96, 192, steps=8, modifiers="Ctrl+Shift")
wait_idle()
check_close(info_red("Viewer2"), 0.125 * GAINS["Viewer2"], TOL, "Ctrl+Shift+drag in Viewer2")
NatronGuiTest.penEvent("Viewer2", "press", 64, 128, "left")
NatronGuiTest.penEvent("Viewer2", "release", 64, 128, "left")
wait_idle()

show_tab("Viewer1")
target = app.createNode(GRADE)
white = target.getParam("white")
arm_picker(target, "white")
click_widget("viewerSync")
align_viewer("Viewer1", PIXEL, 256, 128)  # the panel may have resized the viewers; synchronized, Viewer2 follows


def check_pick(expected, what):
    """The colours that the pick what gave: expected, for each viewer; the parameter has that of Viewer1."""
    picked = [white.getValue(c) for c in range(3)]
    print("%s: parameter %r, Viewer1 %g, Viewer2 %g, expected %r"
          % (what, picked, info_red("Viewer1"), info_red("Viewer2"), expected))
    for name in sorted(expected):
        check_close(info_red(name), expected[name], TOL, "%s: %s" % (what, name))
    for c in range(3):
        check_close(picked[c], expected["Viewer1"], TOL, "%s: the parameter [%d]" % (what, c))


for modifiers, from_input in (("Ctrl+Alt+Shift", True), ("Ctrl+Shift", False)):
    NatronGuiTest.drag("Viewer1", 192, 64, 320, 192, steps=8, modifiers=modifiers)
    wait_idle()
    check_pick({n: 0.5 * (1.0 if from_input else GAINS[n]) for n in GAINS}, "%s+drag over x = 192..320" % modifiers)
for modifiers, from_input in (("Ctrl+Alt", True), ("Ctrl", False)):
    NatronGuiTest.penEvent("Viewer1", "move", 400.5, 128.5, "none")
    wait_idle()
    NatronGuiTest.penEvent("Viewer1", "press", 400.5, 128.5, "left", modifiers)
    NatronGuiTest.penEvent("Viewer1", "release", 400.5, 128.5, "left", modifiers)
    wait_idle()
    x = pixel_center(400.5, PIXEL)
    check_pick({n: x / 512.0 * (1.0 if from_input else GAINS[n]) for n in GAINS}, "%s+click" % modifiers)

# the viewers stay synchronized after a press on the button released outside it: the button is still on
size = find_widget("viewerSync").size()
x, y = size.width() / 2.0, size.height() / 2.0
for event, dy, button in (("move", 0, "none"), ("press", 0, "left"), ("move", 200, "left"), ("release", 200, "left")):
    NatronGuiTest.penEvent("viewerSync", event, x, y + dy, button)
wait_idle()
check(find_widget("viewerSync").isChecked(), "the synchronization button is off after a press released outside it")
NatronGuiTest.drag("Viewer1", 64, 64, 128, 192, steps=8, modifiers="Ctrl+Shift")
wait_idle()
for name in sorted(GAINS):
    check_close(info_red(name), 0.1875 * GAINS[name], TOL, "Ctrl+Shift+drag after a cancelled click: %s" % name)
