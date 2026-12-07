# Regression test for #2299: the time of each overlay is its own. The viewer draws the overlay of a node, and gives it
# the pen events, at the viewer's time, with the time offsets of the nodes in between applied. That time leaked from
# one node to the next: a node after a retimed one (here behind TimeBlur, which reads its input one frame earlier) was
# drawn at the retimed time, and a node that is not upstream of the viewer (drawn when "Only display overlays for the
# viewer render path" is off) got the time left by the search. A retimed overlay can't be edited (it is drawn locked):
# it also stopped the pen up and the key up of the overlays after it, so that their drag never ended.
import NatronGuiTest
from natrontest import *

DRAG = "net.natron.test.OverlayDrag"
TIME_BLUR = "net.natron.test.TimeBlur"  # reads its input at the frames before and after
FRAME = 5
require_plugin(GENERATOR)
require_plugin(DRAG)
require_plugin(TIME_BLUR)

viewer = viewer_node(app)
only_path = natron.getSettings().getParam("viewerOverlaysPath")
saved_only_path = only_path.getValue()


def drag_node(source):
    n = app.createNode(DRAG)
    check(n is not None, "createNode(%s) failed" % DRAG)
    for i in range(n.getMaxInputCount()):
        n.disconnectInput(i)
    check(n.connectInput(0, source), "could not connect %s" % n.getScriptName())
    return n


# Generator -> retimed (OverlayDrag) -> TimeBlur -> Viewer; Generator -> other (OverlayDrag), not upstream
gen = app.createNode(GENERATOR)
retimed = drag_node(gen)
blur = app.createNode(TIME_BLUR)
blur.disconnectInput(0)
check(blur.connectInput(0, retimed), "could not connect TimeBlur")
other = drag_node(app.createNode(GENERATOR))
viewer.disconnectInput(0)
check(viewer.connectInput(0, blur), "could not connect the viewer")
app.timelineSetTime(FRAME)
wait_idle(60.0)
fit_viewer()
cx, cy = rod_center(gen)


def drawn_times():
    """The time of each overlay drawn at a redraw of the viewer, by node name."""
    app.getViewer("Viewer1").redraw()
    wait_idle()
    return dict((o["node"], o["time"]) for o in NatronGuiTest.getOverlayInfo("Viewer1") if o["kind"] == "ofx")


def check_times(what, retimed_time):
    times = drawn_times()
    print("%s: %r" % (what, times))
    check(times.get(other.getScriptName()) == FRAME,
          "%s: the node that is not upstream was drawn at %r, not at the viewer's time %d" % (what, times.get(other.getScriptName()), FRAME))
    check(times.get(retimed.getScriptName()) == retimed_time,
          "%s: the retimed node was drawn at %r, not at %r" % (what, times.get(retimed.getScriptName()), retimed_time))


def check_drag(what):
    """A drag in the viewer goes to other (the retimed overlay refuses it), and ends with its pen up."""
    x = other.getParam("x")
    retimed_x = retimed.getParam("x").getValue()
    pen_ups = test_plugin_counter("OverlayDrag.penUp")
    NatronGuiTest.drag("Viewer1", cx, cy, cx + 200, cy, steps=10)
    wait_idle()
    check_close(x.getValue(), cx + 200, 10.0, "%s: x of the node that is not upstream after a drag" % what)
    check(retimed.getParam("x").getValue() == retimed_x, "%s: the retimed overlay was dragged" % what)
    check(test_plugin_counter("OverlayDrag.penUp") - pen_ups == 1, "%s: the drag got %d pen ups, not 1"
          % (what, test_plugin_counter("OverlayDrag.penUp") - pen_ups))


try:
    only_path.setValue(False)
    # both orders of the settings panels: the overlays are drawn in one order, and get the events in the other
    for first, second in ((retimed, other), (other, retimed)):
        what = "panels of %s then %s" % (first.getScriptName(), second.getScriptName())
        open_settings_panel(first)
        open_settings_panel(second)
        check_times(what, FRAME - 1)
        check_drag(what)
        close_settings_panel(first)
        close_settings_panel(second)

    # a viewer without an input: no node is upstream, every overlay is drawn at the viewer's time
    viewer.disconnectInput(0)
    wait_idle()
    open_settings_panel(retimed)
    open_settings_panel(other)
    check_times("a viewer without an input", FRAME)
finally:
    only_path.setValue(saved_only_path)
