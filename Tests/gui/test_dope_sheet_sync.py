# Functional test of the synchronization of the Dope Sheet, the Curve Editor and the timeline (#2316,
# https://github.com/NatronGitHub/Natron/issues/2316): a keyframe moved in the Dope Sheet moves in the
# Curve Editor (they edit the same curves); with the "sync" button of the viewer (viewerTripleSync) on, the Dope
# Sheet, the Curve Editor and the timeline show the same frame range, and panning the Dope Sheet (middle
# drag) or the Curve Editor pans the others; with it off, each panel keeps its own range.
import NatronGuiTest
from natrontest import *

DS = "dopeSheetEditor"
CE = "curveEditor"
TL = "TimeLine"

require_plugin(GENERATOR)
viewer_node(app)
gen = app.createNode(GENERATOR)
par = gen.getParam("par")
for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
    par.setValueAtTime(v, t)
open_settings_panel(gen)

# the Curve Editor and the Dope Sheet side by side
pane = show_tab("CurveEditor")
other = pane.splitHorizontally()
check(app.moveTab("dopeSheetEditor", other), "moveTab(dopeSheetEditor) failed")
show_tab("CurveEditor")
show_tab("DopeSheetEditor")
row = "%s/%s" % (gen.getLabel(), par.getLabel())
click_tree_item("CurveEditorTree", row)
par_y = NatronGuiTest.getTreeItemPosition("DopeSheetHierarchy", row)[1]

# the same curves: a drag in the Dope Sheet moves the keyframe shown in the Curve Editor
NatronGuiTest.sendKey(CE, "A")
wait_idle()
NatronGuiTest.drag(DS, 20, par_y, 22, par_y, steps=4)
wait_idle()
check([t for t, _ in key_frames(par)] == [10.0, 22.0, 30.0], "the drag in the Dope Sheet: %r" % key_frames(par))
click(CE, 22, 3.0)  # select the moved keyframe in the Curve Editor
sel = NatronGuiTest.getCurveEditorSelection()
check([k["time"] for k in sel] == [22.0], "the keyframe moved in the Dope Sheet is not at 22 in the Curve Editor: %r" % (sel,))
NatronGuiTest.sendKey(DS, "Ctrl+Z")
wait_idle()


def fraction(target, t, y=0.0):
    """Where frame t is across the width of the target view (0 at the left, 1 at the right)."""
    wx, _, w, _ = NatronGuiTest.getWidgetPosition(target, t, y)
    return wx / float(w)


def frame_at(target, f, y=0.0):
    """The frame at the fraction f of the width of the target view (its frame range is linear)."""
    a, b = fraction(target, 0, y), fraction(target, 100, y)
    return 100.0 * (f - a) / (b - a)


def ranges():
    return [(frame_at(t, 0.0, y), frame_at(t, 1.0, y)) for t, y in ((DS, par_y), (CE, 0.0), (TL, 0.0))]


def check_synced(what):
    r = ranges()
    width = r[2][1] - r[2][0]
    ok = all(abs(a[0] - r[2][0]) <= 0.02 * width and abs(a[1] - r[2][1]) <= 0.02 * width for a in r[:2])
    check(ok, "%s: the frame ranges of the Dope Sheet, the Curve Editor and the timeline are %r" % (what, r))


# off: panning the Dope Sheet leaves the Curve Editor
before = ranges()
NatronGuiTest.drag(DS, 20, par_y, 10, par_y, steps=10, button="middle")
wait_idle()
after = ranges()
check(after[0][0] > before[0][0] + 5, "the middle drag did not pan the Dope Sheet: %r then %r" % (before[0], after[0]))
check(after[1] == before[1], "without sync, panning the Dope Sheet panned the Curve Editor: %r then %r" % (before[1], after[1]))

# on: the three show the range of the timeline, and follow a pan of the Dope Sheet or of the Curve Editor
click("viewerTripleSync", 5, 5)
wait_idle()
check(find_widget("viewerTripleSync").isChecked(), "the click did not check the sync button")
check_synced("after turning the sync on")
NatronGuiTest.drag(DS, 20, par_y, 10, par_y, steps=10, button="middle")
wait_idle()
check_synced("after panning the Dope Sheet")
NatronGuiTest.drag(CE, 10, 1.0, 25, 1.0, steps=10, button="middle")
wait_idle()
check_synced("after panning the Curve Editor")
click("viewerTripleSync", 5, 5)
check(not find_widget("viewerTripleSync").isChecked(), "the second click did not uncheck the sync button")
