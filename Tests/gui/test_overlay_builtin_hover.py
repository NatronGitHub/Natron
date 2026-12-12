# Functional test (RB-2.6 already behaves so; it guards the OFX interact gate of test_overlay_focus.py, which must not
# change it): Natron's own viewer overlays (Roto, Tracker) are not OFX interacts: they get the pen motions of the hover
# also while the viewer doesn't have the keyboard focus (a text field keeps it), as in Natron 2.5, where an OFX interact
# gets none before its GainFocus (test_overlay_focus.py). Here the mouse over a point of a Roto shape sets the Roto
# cursor (a pointing hand), which only its pen motion does: with the viewer's focus, and while a parameter field has it.
# The cursor is the pointing hand whether the shape is selected or not: on RB-2.6 too, a click on its edge leaves the
# pointing hand over its point, so the test doesn't use the selection.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

ROTO = "fr.inria.built-in.Roto"
require_plugin(GENERATOR)
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTO)
roto.connectInput(0, gen)
viewer.connectInput(0, roto)
holder = app.createNode("fr.inria.built-in.Group")
holder.createDoubleParam("tHold", "Hold")
holder.refreshUserParamsGUI()
open_settings_panel(holder)
click_page(holder, "User")  # the user parameters are on the User page
open_settings_panel(roto)
fit_viewer()
cx, cy = rod_center(gen)
shape = roto.getRotoContext().createRectangle(cx - 30., cy + 30., 60., 0.)  # top-left corner and size
check(shape is not None, "createRectangle failed")
wait_idle()
views = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerGL" and w.isVisible()]
check(len(views) == 1, "the OpenGL views of the viewer: %r" % views)
gl = views[0]


def cursor_at(x, y):
    """The viewer's cursor after the mouse comes at (x, y), from an empty place."""
    NatronGuiTest.penEvent("Viewer1", "move", cx + 200., cy + 200., "none")
    wait_idle()
    NatronGuiTest.penEvent("Viewer1", "move", x, y, "none")
    wait_idle()
    return gl.cursor().shape()


# the mouse over a point of the shape, the viewer having the focus (the mouse gave it): the pointing hand, which only
# the Roto overlay's pen motion sets
check(cursor_at(cx + 30., cy - 30.) == QtCore.Qt.PointingHandCursor,
      "the mouse over a point of the shape, the viewer having the focus: cursor %r" % gl.cursor().shape())
tabs = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerTab" and w.isVisible()]
check(len(tabs) == 1, "the viewer tabs: %r" % tabs)
tab_name = tabs[0].objectName()
tabs[0].setObjectName("BuiltinHoverViewerTab")
try:
    viewer_focused = NatronGuiTest.hasFocus("Viewer1") or NatronGuiTest.hasFocus("BuiltinHoverViewerTab")
finally:
    tabs[0].setObjectName(tab_name)
check(viewer_focused, "the mouse over the viewer did not give it the focus")
check(cursor_at(cx + 150., cy + 150.) != QtCore.Qt.PointingHandCursor, "the pointing hand away from the shape")

# a text field takes the focus: the mouse over the viewer leaves it there, and the Roto overlay still gets the pen
# motions of the hover
fields = param_widgets("tHold", "SpinBox")
check(len(fields) == 1, "the field of tHold: %r" % fields)
fields[0].setObjectName("BuiltinHoverField")
click("BuiltinHoverField", fields[0].width() / 2.0, fields[0].height() / 2.0)
check(NatronGuiTest.hasFocus("BuiltinHoverField"), "the click did not give the field the focus")
check(cursor_at(cx + 30., cy - 30.) == QtCore.Qt.PointingHandCursor,
      "the mouse over a point of the shape, a text field having the focus: cursor %r" % gl.cursor().shape())
check(NatronGuiTest.hasFocus("BuiltinHoverField"), "the mouse over the viewer took the focus from the field")
print("Roto: the hover sets the pointing hand over the shape, with the viewer's focus and with a text field's")
