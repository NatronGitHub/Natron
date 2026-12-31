# Regression test: mouse events that reach the curves of the Curve Editor before it was ever shown are ignored. Its tab
# is behind another one, so its zoom context has no size yet, and a mouse move mapped the pointer through it: Natron
# aborted on an assertion (ZoomContext::toZoomCoordinates(), from CurveWidget::mouseMoveEvent()). Once shown, the
# Curve Editor takes the same events: a double click on a curve adds a key.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

CURVES = "CurveEditorCurves"  # the curves, in widget coordinates
CE = "curveEditor"  # the same, in curve coordinates (time, value)
require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
par = gen.getParam("par")
par.setValueAtTime(1.0, 10)
par.setValueAtTime(3.0, 20)
open_settings_panel(gen)
wait_idle()

curves = find_widget(CURVES)
print("the curves of the Curve Editor: visible %r, %dx%d" % (curves.isVisible(), curves.width(), curves.height()))
check(not curves.isVisible(), "the Curve Editor is shown at the start: this test needs it hidden behind another tab")
for x, y in ((5, 5), (50, 40)):
    NatronGuiTest.penEvent(CURVES, "move", x, y, "none")
    NatronGuiTest.penEvent(CURVES, "press", x, y, "left")
    NatronGuiTest.penEvent(CURVES, "move", x + 10, y + 10, "left")
    NatronGuiTest.penEvent(CURVES, "release", x + 10, y + 10, "left")
    NatronGuiTest.penEvent(CURVES, "doubleclick", x, y, "left")
    NatronGuiTest.wheelEvent(CURVES, x, y, 120)
    wait_idle()
check(par.getNumKeys() == 2, "the events on the hidden Curve Editor changed the keys of par: %d keys" % par.getNumKeys())

# shown: it takes them, e.g. a double click on the curve adds a key
show_tab("CurveEditor")
NatronGuiTest.penEvent(CURVES, "move", 50, 40, "none")
wait_idle()
check(par.getNumKeys() == 2, "a move on the Curve Editor changed the keys of par: %d keys" % par.getNumKeys())
click_tree_item("CurveEditorTree", "%s/%s" % (gen.getLabel(), par.getLabel()))
NatronGuiTest.sendKey(CE, "A")
wait_idle()
double_click(CE, 15.3, par.getValueAtTime(15.3))
check(par.getNumKeys() == 3, "a double click on the curve of par in the Curve Editor shown left %d keys, not 3"
      % par.getNumKeys())
