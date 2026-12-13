# The keyframes of a Roto shape (#2316): a new shape has a keyframe at its frame; with auto-keying (on by
# default), a point dragged at another frame adds a keyframe there, as do a transform of the points, Add Points
# and Smooth Points, and the shape is interpolated between its keyframes; the timeline shows the keyframes of the
# selected shape; the Add Keyframe and Remove Keyframe buttons of the viewer toolbar add and remove the keyframe
# at the current frame, as do the Remove keyframe and Clear animation buttons of the Roto panel and a deletion in
# the Curve Editor, where a paste of the keyframes onto themselves keeps them. Add Keyframe at a keyframe and
# Remove Keyframe where there is none (viewer and panel), and Clear animation of a shape without keyframes, are no
# undo steps. Each edit is undone (Ctrl+Z) and redone, and the rendered alpha follows the shape of the frame; an
# undo gives the shape back its points and its keyframes (the undo of an edit removes the keyframe it added, from
# all the points).
import NatronGuiTest
from natrontest import *

ROTO = "fr.inria.built-in.Roto"
require_plugin(GENERATOR)
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTO)
roto.connectInput(0, gen)
viewer.connectInput(0, roto)
open_settings_panel(roto)
fit_viewer()
v = app.getViewer("Viewer1")
context = roto.getRotoContext()
cx, cy = rod_center(gen)
# the pen events are at whole screen pixels (see test_roto_shapes.py)
TOL = max(2.0, 2.5 / v.getZoom())


def alpha_at(px, py):
    """The alpha displayed at (px, py), without the overlays (O hides them; the selected points and their box are
    drawn over the image)."""
    NatronGuiTest.sendKey("Viewer1", "O")
    v.redraw()
    wait_idle()
    alpha = NatronGuiTest.getDisplayedPixel("Viewer1", px, py)[0]
    NatronGuiTest.sendKey("Viewer1", "O")
    wait_idle()
    return alpha


def seek(frame):
    v.seek(frame)
    wait_idle()
    check(app.timelineGetTime() == frame, "seek(%d): the current frame is %d" % (frame, app.timelineGetTime()))


def keys(curve):
    return sorted(curve.getKeyframes())


def corner_x(curve, frame):
    return curve.getControlPointPosition(index, frame)[0]


def tangent_lengths(curve, i, frame):
    x, y, lx, ly, rx, ry = curve.getControlPointPosition(i, frame)
    return (abs(lx - x) + abs(ly - y), abs(rx - x) + abs(ry - y))


def click_button(param_name):
    """Clicks the button of the parameter param_name of the viewer toolbar."""
    buttons = param_widgets(param_name)
    check(len(buttons) >= 1, "no %s button in the viewer toolbar" % param_name)
    mouse_click(buttons[0], 3, 3)
    wait_idle()


NatronGuiTest.sendKey("Viewer1", "A")
wait_idle()
outside = alpha_at(cx, cy)

# a square at frame 1
seek(1)
select_roto_tool("V", "Rectangle Tool")
NatronGuiTest.drag("Viewer1", cx - 100, cy - 100, cx + 100, cy + 100, steps=6)
wait_idle()
check(len(roto_items(context)) == 1, "the Rectangle drag made %d items" % len(roto_items(context)))
shape = roto_items(context)[0]
check(keys(shape) == [1.0], "the keyframes of the new shape: %r" % keys(shape))
corners = control_points(shape)
# the bottom right corner
index = min(range(len(corners)), key=lambda i: (corners[i][0] - (cx + 100)) ** 2 + (corners[i][1] - (cy - 100)) ** 2)
x1, y1 = corners[index]
# right of the square, below its middle: inside it only once the corner moved right
PROBE = (x1 + 40, y1 + 40)
check(alpha_at(*PROBE) == outside, "right of the square: %d" % alpha_at(*PROBE))

# at frame 11, a drag of the corner 120 pixels right adds a keyframe
seek(11)
NatronGuiTest.penEvent("Viewer1", "move", x1, y1, "none")
NatronGuiTest.penEvent("Viewer1", "press", x1, y1, "left")
NatronGuiTest.penEvent("Viewer1", "release", x1, y1, "left")
wait_idle()
NatronGuiTest.drag("Viewer1", x1, y1, x1 + 120, y1, steps=6)
wait_idle()
check(keys(shape) == [1.0, 11.0], "the keyframes after the drag at frame 11: %r" % keys(shape))
check_close(corner_x(shape, 11), x1 + 120, TOL, "the corner at frame 11")
check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 after the drag at frame 11")
middle = corner_x(shape, 6)
check(x1 + 1 < middle < x1 + 119, "the corner at frame 6 is not between its keyframes: %g" % middle)
check(alpha_at(*PROBE) == 255, "the moved corner is not rendered at frame 11")
timeline = NatronGuiTest.getTimelineKeyframes()
check(1 in timeline and 11 in timeline, "the timeline does not show the keyframes of the shape: %r" % timeline)
undo("Viewer1")
check(keys(shape) == [1.0], "undo of the drag at frame 11: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 11), x1, 1e-6, "the corner at frame 11 after the undo")
check(alpha_at(*PROBE) == outside, "the moved corner is still rendered after the undo")
redo("Viewer1")
check(keys(shape) == [1.0, 11.0], "redo of the drag at frame 11: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 11), x1 + 120, TOL, "the corner at frame 11 after the redo")
check(alpha_at(*PROBE) == 255, "the moved corner is not rendered after the redo")
seek(1)
check(alpha_at(*PROBE) == outside, "the corner moved at frame 11 is rendered at frame 1")
seek(11)

# at frame 16, a transform of all the points (Ctrl+A, then a drag of the top right handle of their box) adds a
# keyframe; its undo removes it, from all the points
seek(16)
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
wait_idle()
pts = control_points(shape, 16)
margin = 10. / v.getZoom()  # the box is kSelectedCpsBboxMargin = 10 screen pixels larger than the points
hx, hy = max(p[0] for p in pts) + margin, max(p[1] for p in pts) + margin
NatronGuiTest.drag("Viewer1", hx, hy, hx + 40, hy + 40, steps=6)
wait_idle()
print("after the transform at frame 16: keyframes %r, corner x %g" % (keys(shape), corner_x(shape, 16)))
check(keys(shape) == [1.0, 11.0, 16.0], "the keyframes after the transform at frame 16: %r" % keys(shape))
check(abs(corner_x(shape, 16) - (x1 + 120)) > 5, "the transform at frame 16 did not move the corner")
undo("Viewer1")
check(keys(shape) == [1.0, 11.0], "undo of the transform at frame 16: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 16), x1 + 120, TOL, "the corner at frame 16 after the undo of the transform")
redo("Viewer1")
check(keys(shape) == [1.0, 11.0, 16.0], "redo of the transform at frame 16: the keyframes are %r" % keys(shape))
undo("Viewer1")

# at frame 26, Add Points (D) adds a point and a keyframe; the undo removes both, from all the points
seek(26)
select_roto_tool("D", "Add Points Tool")
count = shape.getNumControlPoints()
click("Viewer1", cx, cy + 100)  # the middle of the top side
check(shape.getNumControlPoints() == count + 1, "a click with Add Points: %d points" % shape.getNumControlPoints())
check(keys(shape) == [1.0, 11.0, 26.0], "the keyframes after Add Points at frame 26: %r" % keys(shape))
undo("Viewer1")
check(shape.getNumControlPoints() == count, "undo of Add Points: %d points" % shape.getNumControlPoints())
check(keys(shape) == [1.0, 11.0], "undo of Add Points at frame 26: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 after the undo of Add Points")
redo("Viewer1")
check(keys(shape) == [1.0, 11.0, 26.0], "redo of Add Points at frame 26: the keyframes are %r" % keys(shape))
undo("Viewer1")

# Smooth Points (D) on the bottom left corner gives it tangents and adds a keyframe; the undo removes both
select_roto_tool("D", "Smooth Points Tool")
corner = min(range(len(corners)), key=lambda i: (corners[i][0] - (cx - 100)) ** 2 + (corners[i][1] - (cy - 100)) ** 2)
check(tangent_lengths(shape, corner, 26) == (0, 0), "the corner of the rectangle has tangents")
click("Viewer1", *corners[corner])
check(min(tangent_lengths(shape, corner, 26)) > 1, "Smooth Points did not give the corner tangents")
check(keys(shape) == [1.0, 11.0, 26.0], "the keyframes after Smooth Points at frame 26: %r" % keys(shape))
undo("Viewer1")
check(keys(shape) == [1.0, 11.0], "undo of Smooth Points at frame 26: the keyframes are %r" % keys(shape))
check(tangent_lengths(shape, corner, 26) == (0, 0), "the corner keeps tangents after the undo of Smooth Points")
redo("Viewer1")
check(keys(shape) == [1.0, 11.0, 26.0], "redo of Smooth Points at frame 26: the keyframes are %r" % keys(shape))
undo("Viewer1")
select_roto_tool("Q", "Select All Tool")
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
wait_idle()
seek(11)

# Add Keyframe where the shape has one changes nothing, and is no undo step
steps = undo_index(roto.getScriptName())
click_button("addKeyframeButton")
check(keys(shape) == [1.0, 11.0], "Add Keyframe at a keyframe: the keyframes are %r" % keys(shape))
check(undo_index(roto.getScriptName()) == steps, "Add Keyframe at a keyframe made an undo step")

# Remove Keyframe at frame 11: the shape is the one of frame 1 again
click_button("removeKeyframeButton")
check(keys(shape) == [1.0], "Remove Keyframe at frame 11: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 11), x1, 1e-6, "the corner at frame 11 after Remove Keyframe")
check(alpha_at(*PROBE) == outside, "the removed keyframe is still rendered")
undo("Viewer1")
check(keys(shape) == [1.0, 11.0], "undo of Remove Keyframe: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 11), x1 + 120, TOL, "the corner at frame 11 after the undo of Remove Keyframe")
check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 after the undo of Remove Keyframe")
check(alpha_at(*PROBE) == 255, "the keyframe is not rendered after the undo of Remove Keyframe")
redo("Viewer1")
check(keys(shape) == [1.0], "redo of Remove Keyframe: the keyframes are %r" % keys(shape))
undo("Viewer1")

# Add Keyframe at frame 21: a keyframe with the shape of frame 21 (that of frame 11)
seek(21)
click_button("addKeyframeButton")
check(keys(shape) == [1.0, 11.0, 21.0], "Add Keyframe at frame 21: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 21), x1 + 120, TOL, "the corner at the added keyframe")
check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 after Add Keyframe")
undo("Viewer1")
check(keys(shape) == [1.0, 11.0], "undo of Add Keyframe: the keyframes are %r" % keys(shape))
redo("Viewer1")
check(keys(shape) == [1.0, 11.0, 21.0], "redo of Add Keyframe: the keyframes are %r" % keys(shape))

check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 before the Curve Editor")
# the Curve Editor shows the keyframes of the shape: Ctrl+A and Backspace delete them; their undo gives the shape
# back its points at each keyframe
CE = "curveEditor"
show_tab("CurveEditor")
click_tree_item("CurveEditorTree", "%s/%s" % (roto.getLabel(), shape.getLabel()))
NatronGuiTest.sendKey(CE, "Ctrl+A")
NatronGuiTest.sendKey(CE, "Backspace")
wait_idle()
check(keys(shape) == [], "Ctrl+A and Backspace in the Curve Editor left the keyframes %r" % keys(shape))
undo(CE)
check(keys(shape) == [1.0, 11.0, 21.0], "undo of the deletion in the Curve Editor: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 after the undo of the deletion in the Curve Editor")
check_close(corner_x(shape, 11), x1 + 120, TOL, "the corner at frame 11 after the undo of the deletion")
redo(CE)
check(keys(shape) == [], "redo of the deletion in the Curve Editor: the keyframes are %r" % keys(shape))
undo(CE)
check(keys(shape) == [1.0, 11.0, 21.0], "undo of the deletion, again: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 after the second undo of the deletion")
# Ctrl+C and Ctrl+V paste the keyframes at their times, where the shape has them already: the undo of the paste
# keeps them
NatronGuiTest.sendKey(CE, "Ctrl+A")
NatronGuiTest.sendKey(CE, "Ctrl+C")
NatronGuiTest.sendKey(CE, "A")  # frame all
# a click on the curve of the shape (its value is the index of the keyframe, linear in between) selects it
click(CE, 16, 1.5)
NatronGuiTest.sendKey(CE, "Ctrl+V")
wait_idle()
check(keys(shape) == [1.0, 11.0, 21.0], "the paste of the keyframes onto themselves: the keyframes are %r" % keys(shape))
undo(CE)
check(keys(shape) == [1.0, 11.0, 21.0], "undo of the paste in the Curve Editor: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 after the undo of the paste")
check_close(corner_x(shape, 11), x1 + 120, TOL, "the corner at frame 11 after the undo of the paste")

# the buttons of the Roto panel, for the selected shape: Remove keyframe (at frame 21), then Clear animation
panel = roto.getScriptName()
# the Properties bin shares a pane with the Curve Editor in the default layout
check(show_tab("PropertiesBin") is not None, "no Properties bin tab")


def panel_button(tooltip_start):
    found = find_widgets(lambda w: w.metaObject().className() == "QPushButton" and w.isVisible()
                         and w.toolTip().replace("<p>", "").startswith(tooltip_start))
    check(len(found) == 1, "the Roto panel button %r: %d widgets" % (tooltip_start, len(found)))
    return found[0]


remove_button = panel_button("Remove keyframe at the current")
check(remove_button.isEnabled(), "the Remove keyframe button of the Roto panel is disabled with a shape selected")
mouse_click(remove_button, 3, 3)
wait_idle()
check(keys(shape) == [1.0, 11.0], "the panel's Remove keyframe at frame 21: the keyframes are %r" % keys(shape))
undo(panel)
check(keys(shape) == [1.0, 11.0, 21.0], "undo of the panel's Remove keyframe: the keyframes are %r" % keys(shape))
redo(panel)
check(keys(shape) == [1.0, 11.0], "redo of the panel's Remove keyframe: the keyframes are %r" % keys(shape))

# Remove keyframe where the shape has none, and Add keyframe where it has one, change nothing: no undo step
steps = undo_index(panel)
mouse_click(remove_button, 3, 3)
wait_idle()
seek(11)
mouse_click(panel_button("Add keyframe at the current"), 3, 3)
wait_idle()
check(keys(shape) == [1.0, 11.0], "the panel's Remove keyframe at 21 and Add keyframe at 11: the keyframes are %r"
      % keys(shape))
check(undo_index(panel) == steps, "the panel's Remove keyframe at 21 or Add keyframe at 11 made an undo step")

mouse_click(panel_button("Remove all animation"), 3, 3)
wait_idle()
check(keys(shape) == [], "Clear animation left the keyframes %r" % keys(shape))
check_close(corner_x(shape, 1), x1 + 120, TOL, "after Clear animation, the corner at frame 1 (the shape of frame 11)")
undo(panel)
check(keys(shape) == [1.0, 11.0], "undo of Clear animation: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 1), x1, 1e-6, "the corner at frame 1 after the undo of Clear animation")
check_close(corner_x(shape, 11), x1 + 120, TOL, "the corner at frame 11 after the undo of Clear animation")
check(alpha_at(*PROBE) == 255, "the shape of frame 11 is not rendered after the undo of Clear animation")
seek(1)
check(alpha_at(*PROBE) == outside, "the shape of frame 1 is not rendered after the undo of Clear animation")
redo(panel)
check(keys(shape) == [], "redo of Clear animation: the keyframes are %r" % keys(shape))
check_close(corner_x(shape, 1), x1 + 120, TOL, "the corner at frame 1 after the redo of Clear animation")

# Clear animation where the selected shape has no keyframe changes nothing: no undo step (it added one, which the user
# had to undo too, as Remove keyframe and Add keyframe above)
steps = undo_index(panel)
mouse_click(panel_button("Remove all animation"), 3, 3)
wait_idle()
check(keys(shape) == [], "Clear animation without keyframes: the keyframes are %r" % keys(shape))
check(undo_index(panel) == steps, "Clear animation without keyframes made an undo step")
