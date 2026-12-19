# Regression test for https://github.com/NatronGitHub/Natron/issues/2753, in the RotoPaint overlay: its menu actions
# that use the pixel scale of the overlay's calling viewport (Smooth, Cusp, Nudge) also run outside the overlay
# actions, from a shortcut or a script. Once the viewer that drew the overlay is deleted, the RotoPaint has no calling
# viewport any more (test_overlay_deleted_viewer.py checks that with an OFX overlay): these actions dereferenced it,
# a NULL pointer (a crash; also when no viewer ever drew the overlay), or the deleted viewer before that. Without a
# viewport, they use a pixel scale of 1: Nudge Left moves the selected shape by one canvas unit.
from natrontest import *
from natronpanes import process_deferred_deletes

ROTOPAINT = "fr.inria.built-in.RotoPaint"
require_plugin(GENERATOR)
# the items of a RotoPaint are made of openfx-misc nodes
require_plugin("net.sf.openfx.MergePlugin")
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTOPAINT)
check(roto is not None, "createNode(%s) failed" % ROTOPAINT)
roto.connectInput(0, gen)
bezier = roto.getRotoContext().createBezier(100, 100, 1)
check(bezier is not None, "createBezier() failed")
for x, y in ((500, 100), (500, 500), (100, 500)):
    bezier.addControlPoint(x, y)
bezier.setCurveFinished(True)
check(bezier.getNumControlPoints() == 4, "%d control points, expected 4" % bezier.getNumControlPoints())
viewer.disconnectInput(0)
check(viewer.connectInput(0, roto), "could not connect the viewer")
open_settings_panel(roto)  # the viewer draws its overlay, and is its calling viewport
fit_viewer()

name = viewer.getScriptName()
viewer.destroy()
wait_idle()
check(app.getViewer(name) is None, "the viewer was not deleted")
process_deferred_deletes()  # its tab and OpenGL widget, which go with deleteLater()

# the Select All tool, which the move of Nudge needs: a RotoPaint created by a script has no current tool
roto.getParam("SelectAllTool").trigger()
roto.getParam("selectAllAction").trigger()  # the shape
before = control_points(bezier)
roto.getParam("nudgeLeftAction").trigger()
wait_idle()
after = control_points(bezier)
expected = [(x - 1, y) for x, y in before]
check(after == expected, "Nudge Left without a viewer: the points are at %r, expected %r" % (after, expected))
for action in ("SmoothItemsAction", "cuspItemsAction"):
    roto.getParam(action).trigger()
    wait_idle()
print("RotoPaint: the menu actions run without a viewer, with a pixel scale of 1")
