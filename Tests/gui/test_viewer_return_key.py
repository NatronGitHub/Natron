# NatronGuiTest: interactive
# The Return key of the viewer (#2316): it swaps the inputs A and B (Switch Input A and B) while the viewer has the
# keyboard focus, which a click in the viewer gives it. This needs the real keyboard focus (the window active and
# the viewer its focus widget): synthetic focus events don't give it. Checked on the inputs of the viewer and on the
# displayed pixels of a red and a blue constant.
import NatronGuiTest
from natrontest import *

NatronGuiTest.requireInteractive("the Return key acts only while the viewer has the real keyboard focus")
# ctest gives the interactive tests the real focus (NATRON_TEST_NO_FOCUS=0, Tests/CMakeLists.txt)
check(not synthetic_focus(), "the synthetic focus (NATRON_TEST_NO_FOCUS): this test needs the real one")

CONSTANT = "net.sf.openfx.ConstantPlugin"
require_plugin(CONSTANT)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
red = app.createNode(CONSTANT)
red.getParam("color").set(1.0, 0.0, 0.0, 1.0)
blue = app.createNode(CONSTANT)
blue.getParam("color").set(0.0, 0.0, 1.0, 1.0)
viewer.connectInput(0, red)
viewer.connectInput(1, blue)
fit_viewer()
cx, cy = rod_center(red)


def shown():
    """'red' or 'blue', the colour displayed at the centre (input A), after a redraw."""
    v.redraw()
    wait_idle()
    r, g, b, a = NatronGuiTest.getDisplayedPixel("Viewer1", cx, cy)
    return "red" if r > 200 and b < 50 else "blue" if b > 200 and r < 50 else (r, g, b)


# the real keyboard focus on the viewer's OpenGL widget: its window active, as a click in it gives
QtCore, QtGui, QtWidgets = qt_modules()
gl = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerGL" and w.objectName() == "Viewer1")
check(len(gl) == 1, "the OpenGL widget of Viewer1: %d widgets" % len(gl))
gl = gl[0]
gl.window().raise_()
gl.window().activateWindow()
gl.setFocus(QtCore.Qt.MouseFocusReason)
check(wait_until(lambda: gl.hasFocus(), 10),
      "the viewer did not get the keyboard focus (focus widget %r, active window %r)"
      % (QtWidgets.QApplication.focusWidget(), QtWidgets.QApplication.activeWindow()))

# the blue constant (connected last) as A, the red one as B
v.setBInput(0)
wait_idle()
check((v.getAInput(), v.getBInput()) == (1, 0), "A and B are %d and %d, not 1 and 0" % (v.getAInput(), v.getBInput()))
check(shown() == "blue", "input A is not the blue constant: %r" % (shown(),))
NatronGuiTest.sendKey("Viewer1", "Return")
wait_idle()
print("after Return: A %d, B %d" % (v.getAInput(), v.getBInput()))
check((v.getAInput(), v.getBInput()) == (0, 1),
      "Return did not swap A and B: A is %d, B is %d" % (v.getAInput(), v.getBInput()))
check(shown() == "red", "after Return the viewer shows %r, not the red constant" % (shown(),))
NatronGuiTest.sendKey("Viewer1", "Return")
wait_idle()
check((v.getAInput(), v.getBInput()) == (1, 0), "Return again: A is %d, B is %d" % (v.getAInput(), v.getBInput()))
check(shown() == "blue", "after Return again the viewer shows %r, not the blue constant" % (shown(),))
