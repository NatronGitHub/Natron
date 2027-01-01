# With the preference "Refresh viewer only when editing is finished" (renderOnEditingFinished), the drag of an overlay
# in the viewer changes the parameters or the track at each pen motion, but the viewers only render when the button is
# released, as with the sliders (#94, https://github.com/NatronGitHub/Natron/issues/94), and so do the previews of the
# nodes. A playback stops during the drag and goes on after it, and a right-click menu of an overlay, which takes the
# release of the button, holds nothing. Without the preference, the viewer renders during the drag. In both cases, the
# Roto shapes are rendered at the end of their drag, and the strokes of RotoPaint while they are painted.
# The renders are counted by a test plug-in (OverlayDrag.render) between the edited node and the viewer.
import NatronGuiTest
from natrontest import *

DRAG = "net.natron.test.OverlayDrag"
TRANSFORM = "net.sf.openfx.TransformPlugin"
require_plugin(GENERATOR, DRAG, "net.sf.openfx.MergePlugin", "net.sf.openfx.RotoPlugin", *TRACKER_PLUGINS)

pref = natron.getSettings().getParam("renderOnEditingFinished")
viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
counter = app.createNode(DRAG)
counter.getParam("delay").setValue(1)  # or it is an identity, and never renders
viewer.connectInput(0, counter)
cx, cy = rod_center(gen)


def renders():
    return test_plugin_counter("OverlayDrag.render")


def edited(node):
    """Puts node between the image and the counting node, with only its overlay shown."""
    node.connectInput(0, gen)
    counter.disconnectInput(0)
    counter.connectInput(0, node)
    open_settings_panel(node)
    fit_viewer()


def check_drag(what, value, hold, always_held=False):
    """A drag from the centre: value() follows it, and the viewer renders during the drag only without hold
    (always_held: never)."""
    wait_idle()
    before, value_before = renders(), value()
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
    NatronGuiTest.penEvent("Viewer1", "press", cx, cy, "left")
    for i in range(1, 6):
        NatronGuiTest.penEvent("Viewer1", "move", cx + 20 * i, cy + 10 * i, "left")
        wait_idle()
    during, value_during = renders(), value()
    NatronGuiTest.penEvent("Viewer1", "release", cx + 100, cy + 50, "left")
    wait_idle()
    after = renders()
    print("%s, hold %s: %d renders during the drag, %d at its end; %r -> %r" % (
        what, hold, during - before, after - during, value_before, value_during))
    check(value_during != value_before, "%s, hold %s: the drag changed nothing" % (what, hold))
    if hold or always_held:
        check(during == before, "%s: %d renders before the end of the drag" % (what, during - before))
        check(after > during, "%s, hold %s: no render at the end of the drag" % (what, hold))
    else:
        # (its end may find the image of the last motion in the cache)
        check(during > before, "%s: no render during the drag without the preference" % what)


def check_both(what, value, always_held=False):
    for hold in (True, False):
        pref.setValue(hold)
        check_drag(what, value, hold, always_held)
        undo("Viewer1")


# the overlay of an OpenFX plug-in, which sets x and y at each pen motion
plugin = app.createNode(DRAG)
edited(plugin)
check_both("OpenFX overlay", lambda: (plugin.getParam("x").getValue(), plugin.getParam("y").getValue()))

# a playback stops during the drag, and goes on after it
v = app.getViewer("Viewer1")
app.getProjectParam("frameRange").set(1, 1000)
v.setFrameRange(1, 1000)
pref.setValue(True)
v.startForward()
check_playback_runs(app, "before the drag")
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
NatronGuiTest.penEvent("Viewer1", "press", cx, cy, "left")
for i in range(1, 4):
    NatronGuiTest.penEvent("Viewer1", "move", cx + 20 * i, cy + 10 * i, "left")
    process(0.1)
NatronGuiTest.penEvent("Viewer1", "release", cx + 60, cy + 30, "left")
check_playback_runs(app, "after the drag")
v.pause()
check_playback_stopped(app, "the end of the playback")
undo("Viewer1")

# the preview of a node that no viewer shows
viewer.disconnectInput(0)
viewer.connectInput(0, plugin)
app.clearSelection()
app.selectNode(counter, False)
wait_idle()
before = renders()
NatronGuiTest.sendKey("NodeGraph", "Alt+P")
wait_until(lambda: renders() > before, 10)
wait_idle()
check(renders() > before, "Alt+P rendered no preview")
check_both("preview", lambda: (plugin.getParam("x").getValue(), plugin.getParam("y").getValue()))
app.clearSelection()
app.selectNode(counter, False)
NatronGuiTest.sendKey("NodeGraph", "Alt+P")
wait_idle()
viewer.disconnectInput(0)
viewer.connectInput(0, counter)
close_settings_panel(plugin)

# a handle that Natron draws, for a plug-in whose "interactive" parameter sets the parameters at each pen motion
transform = app.createNode(TRANSFORM)
edited(transform)
interactive = transform.getParam("interactive")
check(interactive is not None, "Transform has no interactive parameter")
interactive.setValue(True)
translate = transform.getParam("translate")
check_both("Transform handle", lambda: (translate.get().x, translate.get().y))
close_settings_panel(transform)

# a point of a Roto shape, which renders at the end of its drag with or without the preference: a corner at the centre
# of a rectangle drawn first
roto = app.createNode("fr.inria.built-in.Roto")
edited(roto)
select_roto_tool("V", "Rectangle Tool")
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
NatronGuiTest.penEvent("Viewer1", "press", cx, cy, "left")
NatronGuiTest.penEvent("Viewer1", "move", cx - 200, cy - 150, "left")
NatronGuiTest.penEvent("Viewer1", "release", cx - 200, cy - 150, "left")
wait_idle()
shape = roto_items(roto.getRotoContext())[0]
select_roto_tool("Q", "Select All Tool")
check_both("Roto point", lambda: control_points(shape), always_held=True)


def remove_by_menu(title, text, class_name):
    """In the right-click menu of the shape, releases the button on the item that removes the selected points."""
    del title, text, class_name  # unused
    menu = qt_modules()[2].QApplication.activePopupWidget()
    menu.setObjectName("RotoMenu")
    action = [a for a in menu.actions() if a.text().replace("&", "") == "Remove Selected Item(s)"][0]
    at = menu.actionGeometry(action).center()
    for i in range(5):  # a menu ignores the first motions after its opening
        NatronGuiTest.penEvent("RotoMenu", "move", at.x() + i - 4, at.y(), "right")
    NatronGuiTest.penEvent("RotoMenu", "release", at.x(), at.y(), "right")


# the item of the right-click menu renders at once, with no other event in the viewer
pref.setValue(True)
wait_idle()
before, count = renders(), len(control_points(shape))
NatronGuiTest.setDialogAnswers([remove_by_menu])
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
NatronGuiTest.penEvent("Viewer1", "press", cx, cy, "right")
NatronGuiTest.setDialogAnswers([])
wait_idle()
check(len(control_points(shape)) < count or not roto_items(roto.getRotoContext()), "the menu item removed no point")
check(renders() > before, "no render after the right-click menu of Roto")
close_settings_panel(roto)

# the centre of a track, which a parameter of the counting node follows
tracker = app.createNode("fr.inria.built-in.Tracker")
edited(tracker)
track = tracker.getTrackerContext().createTrack()
centre = track.getParam("centerPoint")
followed = "%s.tracker.%s.centerPoint.getValue(0)" % (tracker.getScriptName(), track.getScriptName())
check(counter.getParam("x").setExpression(followed, False), "setExpression(%r) failed" % followed)
for hold in (True, False):
    pref.setValue(hold)
    centre.setValue(cx, 0)
    centre.setValue(cy, 1)
    click("Viewer1", cx, cy)  # select it
    check_drag("Tracker track", lambda: (centre.getValue(0), centre.getValue(1)), hold)
close_settings_panel(tracker)

# a stroke of RotoPaint, whose viewer is connected to it as the painting asks: painted before the button is released
paint = app.createNode("fr.inria.built-in.RotoPaint")
paint.connectInput(0, gen)
viewer.disconnectInput(0)
viewer.connectInput(0, paint)
open_settings_panel(paint)
fit_viewer()
pref.setValue(True)
unpainted = displayed_red(cx, cy)
NatronGuiTest.penEvent("Viewer1", "move", cx - 100, cy, "none")
NatronGuiTest.penEvent("Viewer1", "press", cx - 100, cy, "left")
for i in range(1, 11):
    NatronGuiTest.penEvent("Viewer1", "move", cx - 100 + 20 * i, cy, "left")
wait_idle()
painted = displayed_red(cx, cy)
NatronGuiTest.penEvent("Viewer1", "release", cx + 100, cy, "left")
wait_idle()
print("RotoPaint stroke: %d before, %d while painting, %d after" % (unpainted, painted, displayed_red(cx, cy)))
check(painted > unpainted + 20, "the stroke isn't shown while it is painted: %d, %d before" % (painted, unpainted))
check(displayed_red(cx, cy) > unpainted + 20, "the stroke isn't shown at its end")
pref.setValue(False)
