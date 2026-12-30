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

# the Curve Editor above the Dope Sheet: each as wide as the pane (side by side on a small screen, such as the macOS
# CI runner's 1024x768, the tree of the Curve Editor left its curves a few tens of pixels, where a pixel is several
# frames)
pane = show_tab("CurveEditor")
other = pane.splitVertically()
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


def frame_range(target, y=0.0):
    """The frames at the left and right edges of the target view, and the frames in a pixel there (see
    pixels_per_unit()). The scale is measured again at a frame in the view: frame 0 may be thousands of pixels away
    after a pan, where the 0.1 % error of pixels_per_unit() would be several pixels."""
    x0, _, w, _ = NatronGuiTest.getWidgetPosition(target, 0, y)
    per_pixel = frames_per_pixel(target, y)
    ref = round(-x0 * per_pixel)
    xr = NatronGuiTest.getWidgetPosition(target, ref, y)[0]
    per_pixel = 1.0 / pixels_per_unit(target, ref, y, 0)
    return (ref - xr * per_pixel, ref + (w - xr) * per_pixel, per_pixel)


def ranges():
    return [frame_range(t, y) for t, y in ((DS, par_y), (CE, 0.0), (TL, 0.0))]


def check_synced(what):
    """The Dope Sheet and the Curve Editor show the frame range of the timeline, to two pixels of the view where a
    pixel is the most frames (the rounding of the positions to whole pixels)."""
    r = ranges()
    tol = 2 * max(p for _, _, p in r)
    ok = all(abs(a[0] - r[2][0]) <= tol and abs(a[1] - r[2][1]) <= tol for a in r[:2])
    check(ok, "%s: the frame ranges (first, last, frames per pixel) of the Dope Sheet, the Curve Editor and the timeline "
          "are %r, not the same to %g frames" % (what, r, tol))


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
# zoomed in on a few frames, where a frame is many pixels: the views follow to the pixel, not to the frame
for _ in range(40):
    first, last, _ = ranges()[0]
    if last - first < 20:
        break
    NatronGuiTest.wheelEvent(DS, (first + last) / 2.0, par_y, 120)
    wait_idle()
first, last, _ = ranges()[0]
check(last - first < 20, "the Dope Sheet still shows %g frames after zooming in" % (last - first))
check_synced("after zooming the Dope Sheet in")
middle = (first + last) / 2.0
NatronGuiTest.drag(DS, middle, par_y, middle - 0.35, par_y, steps=5, button="middle")
wait_idle()
check_synced("after panning the Dope Sheet by a third of a frame")
click("viewerTripleSync", 5, 5)
check(not find_widget("viewerTripleSync").isChecked(), "the second click did not uncheck the sync button")
