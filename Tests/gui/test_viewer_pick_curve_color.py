# The colour picked in the Viewer is also drawn by the parameters that ask for it, such as the curves of ColorLookup and
# HueCorrect: they get the colour of the input A, as the colour parameters do, at once and until the pointer moves
# (kNatronOfxInteractColourPicking, ofxNatron.h). Input B neither removes it nor replaces it: without a wipe, with one,
# and once a wipe is turned off, where the last image of B stays in the viewer.
# The parameter interact of net.natron.test.ParamInteract (Tests/OfxTestPlugin/NatronTestPlugin.cpp) records the red
# that its last draw action got. The image is net.natron.test.Ramp (Tests/OfxTestPlugin/NatronTestPluginDepth.cpp):
# 512x256, R = G = B = x / 512; A is a Grade that multiplies it by 0.25; B is a Grade that keeps its input, half of the
# ramp.
import NatronEngine
import NatronGuiTest
from natrontest import *

RAMP = "net.natron.test.Ramp"
GRADE = "net.sf.openfx.GradePlugin"
INTERACT = "net.natron.test.ParamInteract"
for plugin in (RAMP, GRADE, INTERACT):
    require_plugin(plugin)

WIPE = NatronEngine.Natron.ViewerCompositingOperatorEnum
GAIN = 0.25  # of A
Y = 128.5
PIXEL = 4  # the size of a pixel of the mipmap level that the viewer shows, from which it reads the colours
TOL = 1e-4  # ParamInteract.pickedRed is rounded to 1e-4
viewer = viewer_node(app)
ramp = app.createNode(RAMP)


def add_grade(source, gain):
    """A Grade that multiplies source by gain."""
    grade = app.createNode(GRADE)
    check(grade.connectInput(0, source), "the Grade by %g is not connected" % gain)
    for c in range(3):
        grade.getParam("multiply").setValue(gain, c)
    return grade


for i, grade in enumerate((add_grade(ramp, GAIN), add_grade(add_grade(ramp, 0.5), 1.0))):
    viewer.disconnectInput(i)
    check(viewer.connectInput(i, grade), "the viewer is not connected to the Grade of the input %d" % i)
v = app.getViewer("Viewer1")
v.setAInput(0)
v.setBInput(1)
node = app.createNode(INTERACT)
open_settings_panel(node)
align_viewer("Viewer1", PIXEL, 256, 128)
check(len(param_widgets("value", "QOpenGLWidget")) == 1, "the parameter interact is not shown")


def drawn_red():
    """The red that the parameter interact was last drawn with; -1: no colour."""
    wait_idle()
    return test_plugin_counter("ParamInteract.pickedRed") / 10000.0


failures = []


def check_drawn(expected, what):
    red = drawn_red()
    print("%s: drawn with %g, expected %g" % (what, red, expected))
    if abs(red - expected) > TOL:
        failures.append("%s: %g, not %g" % (what, red, expected))


def ramp_at(px):
    """The ramp's value at px: that of the pixel of the mipmap level."""
    return pixel_center(px, PIXEL) / 512.0


def pen(action, px, modifiers=""):
    button = "none" if action == "move" and not modifiers else "left"
    NatronGuiTest.penEvent("Viewer1", action, px, Y, button, modifiers)
    wait_idle()


# nothing of B, the wipe, then the last image of B
for mode, operator in (("no wipe", WIPE.eViewerCompositingOperatorNone),
                       ("a wipe", WIPE.eViewerCompositingOperatorWipeUnder),
                       ("the wipe turned off", WIPE.eViewerCompositingOperatorNone)):
    v.setCompositingOperator(operator)
    wait_idle()
    check((v.getAInput(), v.getBInput()) == (0, 1), "%s: the inputs %d, %d" % (mode, v.getAInput(), v.getBInput()))
    check(v.getCompositingOperator() == operator, "%s: the operator is %r" % (mode, v.getCompositingOperator()))
    for keys, gain in (("Ctrl", GAIN), ("Ctrl+Alt", 1.0)):
        pen("move", 100.5)
        check_drawn(ramp_at(100.5) * GAIN, "%s, the pointer" % mode)
        pen("press", 400.5, keys)
        check_drawn(ramp_at(400.5) * gain, "%s, %s+click" % (mode, keys))
        pen("move", 300.5, keys)
        check_drawn(ramp_at(300.5) * gain, "%s, %s+drag" % (mode, keys))
        pen("release", 300.5, keys)
        check_drawn(ramp_at(300.5) * gain, "%s, %s+drag, released" % (mode, keys))
        NatronGuiTest.drag("Viewer1", 192, 64, 320, 192, steps=8, modifiers=keys + "+Shift")
        check_drawn(0.5 * gain, "%s, %s+Shift+drag" % (mode, keys))
        # a click without a key ends the picking
        pen("press", 100.5)
        pen("release", 100.5)
check(not failures, "the parameter interact was not drawn with the colour picked in A: %s" % "; ".join(failures))
