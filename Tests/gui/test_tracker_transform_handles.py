# The Tracker's transform and corner-pin handles (#2316, #2119): Natron draws them itself (Gui/HostOverlay.cpp, set
# up in Engine/TrackerContextPrivate.cpp), the transform handle with a Transform output and the corner-pin handle
# with a CornerPin output, while the Transform page of its settings panel is shown (NatronGuiTest.getOverlayInfo()
# lists the one drawn). A drag of the transform centre moves translate, a drag of a corner-pin point moves that "to"
# point; each drag is one undo step (Ctrl+Z, then redo), and Python's onParamChanged callback sees it as a user edit
# (userEdited=True, #2115).
import __main__

import NatronGuiTest
from natrontest import *

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
for plugin in (CHECKERBOARD, "net.sf.openfx.TransformPlugin", "net.sf.openfx.CornerPinPlugin"):
    require_plugin(plugin)

# Engine/TrackerContextPrivate.h
MOTION_TYPE_MATCH_MOVE = 2  # eTrackerMotionTypeMatchMove
TRANSFORM_TYPE_TRANSFORM, TRANSFORM_TYPE_CORNER_PIN = 0, 1  # eTrackerTransformNodeTransform, ...CornerPin

viewer = viewer_node(app)
checker = app.createNode(CHECKERBOARD)
tracker = app.createNode("fr.inria.built-in.Tracker")
check(tracker is not None, "no Tracker node")
tracker.connectInput(0, checker)
viewer.connectInput(0, tracker)
tracker.getParam("motionType").set(MOTION_TYPE_MATCH_MOVE)
tracker.getParam("transformType").set(TRANSFORM_TYPE_TRANSFORM)
open_settings_panel(tracker)
fit_viewer()
name = tracker.getScriptName()
# the pen events are at whole screen pixels: each end of a drag is within a screen pixel or two of its point
pos_tol = max(5.0, 2.5 / app.getViewer("Viewer1").getZoom())


def show_page(label):
    """Clicks the tab of the page label in the Tracker's settings panel: Natron only draws the handles of the
    parameters of the current page."""
    QtCore, QtGui, QtWidgets = qt_modules()
    panel = find_widget(name)
    bars = [w for w in QtWidgets.QApplication.allWidgets() if w.objectName() == "DockablePanelTabWidget"
            and panel.isAncestorOf(w)]
    check(len(bars) == 1, "%d page tab bars in the Tracker's panel" % len(bars))
    bar = bars[0]
    tabs = [i for i in range(bar.count()) if bar.tabText(i) == label]
    check(tabs, "no %s page tab in %r" % (label, [bar.tabText(i) for i in range(bar.count())]))
    center = bar.tabRect(tabs[0]).center()
    for t in (QtCore.QEvent.MouseButtonPress, QtCore.QEvent.MouseButtonRelease):
        QtWidgets.QApplication.sendEvent(bar, QtGui.QMouseEvent(t, QtCore.QPointF(center), QtCore.Qt.LeftButton,
                                                                QtCore.Qt.LeftButton, QtCore.Qt.NoModifier))
    wait_idle()
    check(bar.currentIndex() == tabs[0], "the %s page tab is not current after a click" % label)


edits = []


def tracker_param_changed(thisParam, thisNode, thisGroup, app, userEdited):
    """onParamChanged callback: records the changes of translate and to1."""
    del thisNode, thisGroup, app  # unused
    if thisParam.getScriptName() in ("translate", "to1"):
        edits.append((thisParam.getScriptName(), userEdited))


# the callbacks are looked up in the __main__ module
__main__.tracker_param_changed = tracker_param_changed
tracker.getParam("onParamChanged").set("tracker_param_changed")


def host_handles():
    app.getViewer("Viewer1").redraw()
    wait_idle()
    return [o["param"] for o in NatronGuiTest.getOverlayInfo("Viewer1") if o["node"] == name and o["kind"] == "host"]


def value(param):
    p = tracker.getParam(param)
    return (p.getValue(0), p.getValue(1))


def check_point(got, expected, what, tol=None):
    """got is expected, within the pen event rounding (pos_tol), or within tol (undo and redo restore exact values)."""
    tol = pos_tol if tol is None else tol
    check_close(got[0], expected[0], tol, what + " x")
    check_close(got[1], expected[1], tol, what + " y")


def check_user_edits(param, what):
    check(edits and all(e == (param, True) for e in edits),
          "%s: onParamChanged saw %r, expected user edits of %s" % (what, edits, param))
    del edits[:]


# the Tracker's own overlay (its tracks) is drawn while its panel is open
app.getViewer("Viewer1").redraw()
wait_idle()
check((name, "node", None) in [(o["node"], o["kind"], o["param"]) for o in NatronGuiTest.getOverlayInfo("Viewer1")],
      "the Tracker's own overlay is not drawn: %r" % NatronGuiTest.getOverlayInfo("Viewer1"))

# the handles are drawn on the Transform page only
check(host_handles() == [], "host handles on the Tracks page: %r" % host_handles())
show_page("Transform")

# the transform handle
check(host_handles() == ["translate"], "host handles with a Transform output: %r" % host_handles())
center = value("center")
translate0 = value("translate")
print("transform: center %r, translate %r" % (center, translate0))
cx, cy = center[0] + translate0[0], center[1] + translate0[1]
del edits[:]
NatronGuiTest.drag("Viewer1", cx, cy, cx + 150, cy + 80, steps=10)
wait_idle()
moved = value("translate")
print("translate after the drag: %r" % (moved,))
check_point(moved, (translate0[0] + 150, translate0[1] + 80), "translate after a drag of the transform centre")
check_point(value("center"), center, "center after a drag of the transform centre")
check_user_edits("translate", "the transform drag")
undo("Viewer1")
check_point(value("translate"), translate0, "translate after undo", tol=1e-9)
redo("Viewer1")
check_point(value("translate"), moved, "translate after redo", tol=1e-9)
undo("Viewer1")
check_point(value("translate"), translate0, "translate after the second undo", tol=1e-9)

# the corner-pin handle
tracker.getParam("transformType").set(TRANSFORM_TYPE_CORNER_PIN)
wait_idle()
check(host_handles() == ["from1"], "host handles with a CornerPin output: %r" % host_handles())
to1 = value("to1")
others = [value(p) for p in ("to2", "to3", "to4")]
print("corner pin: to1 %r, to2..4 %r" % (to1, others))
del edits[:]
NatronGuiTest.drag("Viewer1", to1[0], to1[1], to1[0] + 120, to1[1] + 60, steps=10)
wait_idle()
moved = value("to1")
print("to1 after the drag: %r" % (moved,))
check_point(moved, (to1[0] + 120, to1[1] + 60), "to1 after its drag")
for p, before in zip(("to2", "to3", "to4"), others):
    check_point(value(p), before, "%s after the drag of to1" % p)
check_user_edits("to1", "the corner-pin drag")
undo("Viewer1")
check_point(value("to1"), to1, "to1 after undo", tol=1e-9)
redo("Viewer1")
check_point(value("to1"), moved, "to1 after redo", tol=1e-9)
