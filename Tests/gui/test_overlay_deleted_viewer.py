# Regression test for https://github.com/NatronGitHub/Natron/issues/2753: an overlay keeps no pointer to a deleted
# viewer. Each effect has one overlay interact for all the viewers, and the last viewer that called an overlay action
# is its calling viewport, which gives the viewport properties of the interact (kOfxInteractPropPixelScale, ...).
# A plug-in may read them outside the interact actions, e.g. from a parameter change. When that viewer was deleted,
# the effect kept a pointer to its destroyed OpenGL widget, and these reads used freed memory (a hang on its freed
# mutex, or garbage). net.natron.test.OverlayViewport (Tests/OfxTestPlugin/NatronTestPluginOverlayViewport.cpp), whose
# "probe" button reads kOfxInteractPropPixelScale from InstanceChanged, checks here that:
# - with two viewers, deleting the one that is not the calling viewport leaves the other one: the probe still reads
#   its pixel scale;
# - deleting the calling viewport, the last viewer, leaves none: the probe reads the default of the interact inArgs, 1
#   (HostSupport's ofxhInteract.cpp), not the deleted viewer's.
# It also checks that deleting the last selected viewer, which the shortcuts of the node graph go to, makes another
# viewer of the group the last selected one: it used to be none, so these shortcuts did nothing.
# The RotoPaint overlay without a viewport: test_rotopaint_no_viewport.py.
import NatronGuiTest
from natrontest import *

QtCore = qt_modules()[0]

PLUGIN = "net.natron.test.OverlayViewport"
require_plugin(GENERATOR)
require_plugin(PLUGIN)


def counter(name):
    return test_plugin_counter("OverlayViewport." + name)


def probe(node, what):
    """The pixel scale that the plug-in reads from its interact in InstanceChanged, times 1000."""
    probes = counter("probes")
    node.getParam("probe").trigger()
    wait_idle()
    check(counter("probes") == probes + 1, "%s: the probe button did not read the interact" % what)
    scale = (counter("pixelScaleX"), counter("pixelScaleY"))
    print("%s: pixel scale %r (x 1000)" % (what, scale))
    return scale


def viewer_widgets():
    return len(find_widgets(lambda w: w.metaObject().className().endswith("ViewerGL")))


def delete_viewer(viewer, what):
    """Deletes the viewer node, and its tab and OpenGL widget, which go with deleteLater(); returns the probe that
    follows the deletion of the tab at once, before the remaining viewers redraw."""
    name = viewer.getScriptName()
    widgets = viewer_widgets()
    viewer.destroy()
    wait_idle()
    check(app.getViewer(name) is None, "%s was not deleted" % name)
    # the test's event loop doesn't run deleteLater() by itself: the deferred deletes only, without wait_idle(), in
    # which a remaining viewer would redraw its overlay and set its viewport again
    t = QtCore.QEvent.DeferredDelete
    QtCore.QCoreApplication.sendPostedEvents(None, t.value if hasattr(t, "value") else int(t))
    scale = probe(node, what)
    check(viewer_widgets() == widgets - 1, "%d viewer widgets after %s was deleted, expected %d"
          % (viewer_widgets(), name, widgets - 1))
    return scale


viewer1 = viewer_node(app)
name1 = viewer1.getScriptName()
gen = app.createNode(GENERATOR)
node = app.createNode(PLUGIN)
check(node is not None, "createNode(%s) failed" % PLUGIN)
node.disconnectInput(0)
check(node.connectInput(0, gen), "could not connect %s" % node.getScriptName())
viewer1.disconnectInput(0)
check(viewer1.connectInput(0, node), "could not connect %s" % name1)
open_settings_panel(node)
fit_viewer(name1)
check(wait_until(lambda: counter("draw") > 0, 30), "the viewer did not draw the overlay")
# the image fits the viewer, which is not as large as the 1920x1080 project format: not one canvas unit per pixel
scale0 = probe(node, "the first viewer draws the overlay")
check(scale0 != (1000, 1000), "the pixel scale of the viewer is %r, which can't tell it from the default" % (scale0,))

# a second viewer, in the same pane, which becomes the last selected one; zoomed in, so that its pixel scale is not
# the first one's; then the first one draws the overlay again, last
viewer2 = app.createNode("fr.inria.built-in.Viewer")
check(viewer2 is not None, "no second viewer")
name2 = viewer2.getScriptName()
viewer2.disconnectInput(0)
check(viewer2.connectInput(0, node), "could not connect %s" % name2)
wait_idle()
show_tab(name2)
fit_viewer(name2)
NatronGuiTest.wheelEvent(name2, 50, 50, 480)
wait_idle()
scale2 = probe(node, "the second viewer drew the overlay last")
show_tab(name1)
fit_viewer(name1)
# the pane now has a tab bar: the first viewer is a little smaller than at first
scale1 = probe(node, "the first viewer drew the overlay last")
check(scale1 != scale2, "the two viewers have the same pixel scale %r: the probe can't tell them apart" % (scale1,))
check(scale1 != (1000, 1000), "the pixel scale of the first viewer is %r, the default" % (scale1,))

# its settings panel closed, no viewer draws the overlay any more, so nothing sets the calling viewport again (the
# first viewer redraws when the pane loses its tab bar): the probes read what the deletions leave
close_settings_panel(node)
wait_idle()
check(probe(node, "the settings panel closed") == scale1, "closing the settings panel changed the calling viewport")
# the second viewer deleted: the overlay keeps the first one, which drew it last
scale = delete_viewer(viewer2, "after the other viewer was deleted")
# the interact reads the pixel scale of its viewport when asked, and the first viewer grows back to its first size
# when the pane loses its tab bar: either earlier scale of the first viewer, not the deleted viewer's or the default
check(scale in (scale0, scale1), "the interact lost the pixel scale of the viewer that is still there: %r, expected %r "
      "or %r" % (scale, scale0, scale1))
# and the first viewer is now the last selected one: the node graph's Next Frame shortcut goes to it
# frames 1 to 10 in its timeline, so that Next Frame has a frame to go to (past the last frame, it goes back to
# the first)
app.getViewer(name1).setFrameRange(1, 10)
frame = app.getViewer(name1).getCurrentFrame()
NatronGuiTest.sendKey("NodeGraph", "Right")
wait_idle()
check(app.getViewer(name1).getCurrentFrame() == frame + 1, "Right in the node graph: at frame %d, expected %d (the "
      "deleted viewer was the last selected one, and no viewer took its place)"
      % (app.getViewer(name1).getCurrentFrame(), frame + 1))

# the calling viewport deleted
check(delete_viewer(viewer1, "after its viewer was deleted") == (1000, 1000),
      "the interact still has the pixel scale of the deleted viewer")
print("overlays: no pointer to a deleted viewer")
