# Preferences > Appearance > Theme (#3270, https://github.com/NatronGitHub/Natron/issues/3270): Dark (the default),
# Light, System (the operating system's mode) and Custom (the colours of the Appearance pages).
# - A colour set from Python while the theme is Dark selects Custom. With Dark (or Light) chosen again, the colours of
#   the Appearance pages keep their values, disabled and unused, and Custom uses them again.
# - Choosing Light changes all the colours at once: the application is restyled once, as for the change of one colour,
#   not once per colour.
# - In the Light theme, the colours that the preferences don't give follow it: the tooltips and the fields of a
#   multiple selection get a white background (black in the Dark theme), which shows their dark text.
# - The icons of the toolbar on the left, drawn in light greys for the dark backgrounds, are dark greys in the Light
#   theme.
# - The labels of the links (the input names), made in the Dark theme, are dark in the Light theme.
# - Choosing Dark again gives exactly the stylesheet and the look of the Dark theme back.
# - Discard in the Preferences window gives back the theme and the colours of when it opened.
# - Readability in the Light theme (#2316): the frame of a selected node, of a selected Dot and the links of a selected
#   node show on the light node graph, with a contrast of at least 3:1 with its background (the WCAG minimum for
#   graphics), also with a light selection colour of a custom theme, and the links differ from the links that are not
#   selected (they were white, as in the Dark theme, where they stay white); the handles of the derivatives of a
#   selected keyframe in the Curve Editor are not white on its light background (they were); the text of a table (the
#   paths of a multi-path parameter) has a contrast of at least 4.5:1 with it (it was light grey); a parametric curve
#   without a UI colour has a contrast of at least 3:1 with its view (it was white), also when it is selected (it was
#   light yellow); new backdrops are a light grey in the Light theme, on which the links show (they were the dark grey
#   of the Dark theme); in both themes, the colours of a selected, highlighted or rendering link have a contrast of at
#   least 3:1 with the node graph, in a light theme with a new backdrop too, and differ from the other links, also
#   with white links on a dark node graph (the selected ones were black) and with links of the selection colour on a
#   light one; the Dark theme keeps the vivid colours of the earlier versions, and with white links a selected one
#   takes the selection colour; with dark backdrops on a light node graph, they keep 3:1 with the node graph and still
#   differ from the other links. Start from Dark and Start from Light copy the colours of their theme to the
#   Appearance colours and select Custom.
# NatronGuiTest: timeout 300 (about 60 s on Linux under Xvfb, a Debug build: many theme changes, each a restyle)
import collections
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *
from natronpanes import name_for_events

QtCore, QtGui, QtWidgets = qt_modules()
qapp = QtWidgets.QApplication.instance()
settings = natron.getSettings()
DARK, LIGHT, CUSTOM = 0, 1, 3


class Events(QtCore.QObject):
    """Counts the events of one type that the object it filters gets."""

    def __init__(self, event_type):
        super(Events, self).__init__()
        self.event_type = event_type
        self.count = 0

    def eventFilter(self, obj, event):
        if event.type() == self.event_type:
            self.count += 1
        return False


def main_window():
    mains = [w for w in top_level_widgets() if w.isVisible() and w.metaObject().className() == "Natron::Gui"]
    check(len(mains) == 1, "main windows: %d" % len(mains))
    return mains[0]


def toolbar_image():
    """The icons of the buttons of the toolbar of the plug-ins (on the left of the main window), side by side."""
    bars = sorted(main.findChildren(QtWidgets.QToolBar), key=lambda b: len(b.findChildren(QtWidgets.QToolButton)))
    check(bars, "no toolbar in the main window")
    wait_idle()
    icons = [b.icon().pixmap(32, 32).toImage() for b in bars[-1].findChildren(QtWidgets.QToolButton)
             if not b.icon().isNull()]
    check(len(icons) > 5, "%d icons in the toolbar of the plug-ins" % len(icons))
    image = QtGui.QImage(32 * len(icons), 32, QtGui.QImage.Format_ARGB32)
    image.fill(0)
    painter = QtGui.QPainter(image)
    for i, icon in enumerate(icons):
        painter.drawImage(32 * i, 0, icon)
    painter.end()
    return image


def input_label_colors(text):
    """The colours of the labels of the links of the node graph that show text (the input names)."""
    graphs = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph"]
    check(graphs, "no node graph")
    return [QtGui.QColor(item.brush().color()) for item in graphs[0].scene().items()
            if isinstance(item, QtWidgets.QGraphicsSimpleTextItem) and item.text() == text]


def rule(selector):
    """The text of the first rule of the application stylesheet for selector."""
    sheet = qapp.styleSheet()
    start = sheet.find("\n" + selector + " {")
    check(start >= 0, "no %s rule in the stylesheet" % selector)
    return sheet[start:sheet.find("}", start)]


theme = settings.getParam("appearanceTheme")
check(theme is not None, "no appearanceTheme preference")
check(theme.getValue() == DARK, "the theme is %d, not Dark, with the default settings" % theme.getValue())
main = main_window()
# a link with a label (the name of its input, in the text colour): the labels of the links made before a theme change
# follow it
merge = None
if "net.sf.openfx.MergePlugin" in natron.getPluginIDs() and "net.sf.openfx.CheckerBoardPlugin" in natron.getPluginIDs():
    checker = app.createNode("net.sf.openfx.CheckerBoardPlugin")
    merge = app.createNode("net.sf.openfx.MergePlugin")
    merge.connectInput(0, checker)
else:
    print("the link label checks need openfx-misc (Merge, CheckerBoard)")
wait_idle()
dark_sheet = qapp.styleSheet()
check("background-color: black" in rule("QToolTip"), "the tooltips are not black in the Dark theme")
changes = Events(QtCore.QEvent.StyleChange)  # the restyles (Qt sends it when the stylesheet changes)
main.installEventFilter(changes)

# one colour changed and set back: the restyles of one change
sunken = settings.getParam("sunken")
saved = [sunken.getValue(i) for i in range(3)]
sunken.set(0.3, 0.31, 0.32, 1.)
wait_idle()
once = changes.count
check(once > 0, "a change of the Sunken colour didn't restyle the main window")
check(theme.getValue() == CUSTOM, "a colour set from Python: the theme is %d, not Custom" % theme.getValue())
check(sunken.getIsEnabled(0), "the Sunken colour is disabled with the Custom theme")
custom_sheet = qapp.styleSheet()
# the strong background, palette(dark) in the stylesheet
strong = qapp.palette().color(QtGui.QPalette.Dark)
check(max(abs(strong.redF() - 0.3), abs(strong.greenF() - 0.31), abs(strong.blueF() - 0.32)) < 0.01,
      "the Sunken colour changed: the strong background of the palette is %s" % strong.name())
# Dark: its own colours, the Sunken colour kept, disabled and unused
theme.setValue(DARK)
wait_idle()
check(qapp.styleSheet() == dark_sheet, "Dark chosen again: not the stylesheet of the Dark theme")
check(abs(sunken.getValue(0) - 0.3) < 1e-6, "choosing Dark changed the stored Sunken colour to %g" % sunken.getValue(0))
check(not sunken.getIsEnabled(0), "the Sunken colour is enabled with the Dark theme")
# Custom: the stored colours again
theme.setValue(CUSTOM)
wait_idle()
check(qapp.styleSheet() == custom_sheet, "Custom chosen again: not the stylesheet of the stored colours")
sunken.set(saved[0], saved[1], saved[2], 1.)
theme.setValue(DARK)
wait_idle()
check(qapp.styleSheet() == dark_sheet, "Dark chosen again: not the stylesheet of the Dark theme")
# the look of the Dark theme after a restyle (at startup, the main window looks different before Qt's own restyle)
dark_image = main.grab().toImage()
dark_toolbar = toolbar_image()

# Light: all the colours, restyled once
changes.count = 0
theme.setValue(LIGHT)
check(changes.count == 0, "restyled %d times before the event loop ran" % changes.count)
wait_idle()
check(changes.count == once, "choosing Light restyled the main window %d times, one colour %d times"
      % (changes.count, once))
check(theme.getValue() == LIGHT, "the theme is %d after choosing Light" % theme.getValue())
light_sheet = qapp.styleSheet()
check(light_sheet != dark_sheet, "the Light theme has the stylesheet of the Dark theme")
check("background-color: white" in rule("QToolTip"), "the tooltips are not white in the Light theme")
check("@" not in light_sheet.replace("@media", ""), "a placeholder is left in the stylesheet")
check(toolbar_image() != dark_toolbar, "the icons of the toolbar are those of the Dark theme in the Light theme")
text = QtGui.QColor(qapp.palette().color(QtGui.QPalette.WindowText))
window = QtGui.QColor(qapp.palette().color(QtGui.QPalette.Base))
check(text.lightness() < window.lightness(), "the Light theme's text (%s) is not darker than its background (%s)"
      % (text.name(), window.name()))
if merge is not None:
    labels = input_label_colors(merge.getInputLabel(0))
    check(labels, "no label on the link of %s" % merge.getInputLabel(0))
    check(all(c.lightness() < window.lightness() for c in labels),
          "a link label made in the Dark theme is %s in the Light theme, on %s"
          % ([c.name() for c in labels], window.name()))

# Dark again: restyled once, the same stylesheet and look as before
changes.count = 0
theme.setValue(DARK)
wait_idle()
check(changes.count == once, "choosing Dark restyled the main window %d times, one colour %d times"
      % (changes.count, once))
check(qapp.styleSheet() == dark_sheet, "choosing Dark again doesn't give the stylesheet of the Dark theme")
wait_idle()
check(toolbar_image() == dark_toolbar, "the toolbar looks different after choosing Light and Dark again")
image = main.grab().toImage()
check(image.size() == dark_image.size() and image == dark_image,
      "the main window looks different after choosing Light and Dark again")
main.removeEventFilter(changes)

# Discard in the Preferences window: Custom chosen and a colour changed while it is open give back the Dark theme and
# the colour (the theme is set back last: a colour set back while the theme is Dark would select Custom again)
open_preferences()
theme.setValue(CUSTOM)
sunken.set(0.2, 0.21, 0.22, 1.)
wait_idle()
check(theme.getValue() == CUSTOM, "the theme is %d, not Custom, in the open Preferences" % theme.getValue())
preferences_button("Discard").click()
wait_idle()
check(preferences_window() is None, "Discard did not close the Preferences window")
check(theme.getValue() == DARK, "Discard gave the theme %d, not Dark" % theme.getValue())
check(all(abs(sunken.getValue(i) - saved[i]) < 1e-6 for i in range(3)),
      "Discard gave the Sunken colour %r, not %r" % ([sunken.getValue(i) for i in range(3)], saved))
check(not sunken.getIsEnabled(0), "the Sunken colour is enabled with the Dark theme after Discard")
check(qapp.styleSheet() == dark_sheet, "Discard didn't give the stylesheet of the Dark theme back")


# Readability in the Light theme (#2316)
def luminance(c):
    """The relative luminance of a QColor (WCAG 2)."""
    def lin(v):
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF())


def contrast(a, b):
    """The contrast ratio of two QColors (WCAG 2), from 1 to 21."""
    la, lb = luminance(a), luminance(b)
    return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)


def graph_image():
    """An image of the project's node graph (its view widget, at the device pixel ratio), and that ratio."""
    graphs = [w for w in all_widgets() if w.objectName() == "nodeGraph" and w.isVisible()]
    check(len(graphs) == 1, "visible node graphs named nodeGraph: %d" % len(graphs))
    wait_idle()
    pixmap = graphs[0].grab()
    return pixmap.toImage(), pixmap.devicePixelRatio()


def link_color(image, ratio, background, point):
    """The colour of the pixel around point (node graph coordinates) that differs most from the background: the
    link."""
    point = NatronGuiTest.getWidgetPosition("NodeGraph", point[0], point[1])[:2]  # in the view
    best = None
    for dx in range(-3, 4):
        for dy in range(-3, 4):
            x, y = int((point[0] + dx) * ratio), int((point[1] + dy) * ratio)
            if 0 <= x < image.width() and 0 <= y < image.height():
                c = QtGui.QColor(image.pixel(x, y))
                if best is None or contrast(c, background) > contrast(best, background):
                    best = c
    check(best is not None, "the link point %r is out of the node graph" % (point,))
    return best


def band_color(image, ratio, points):
    """The most common colour of the pixels at points (node graph coordinates): that of a frame drawn across them,
    without the pixels of its outline or its antialiased edges."""
    counts = collections.Counter()
    for x, y in points:
        point = NatronGuiTest.getWidgetPosition("NodeGraph", x, y)[:2]
        px, py = int(point[0] * ratio), int(point[1] * ratio)
        check(0 <= px < image.width() and 0 <= py < image.height(), "(%g, %g) is out of the node graph" % (x, y))
        counts[image.pixel(px, py)] += 1
    return QtGui.QColor(counts.most_common(1)[0][0])


def frame_colors():
    """The colours of the frames of the selected Group b and Dot d as drawn, composited on the node graph, and the
    node graph's background. The frames are 5 units wide around the node (NATRON_STATE_INDICATOR_OFFSET), with an
    outline: their middle is sampled, from 1.5 to 3.5 units outside the node, above the right part of b (away from its
    input link and the left edge of the view) and left of d."""
    image, ratio = graph_image()
    background = QtGui.QColor(image.pixel(int(10 * ratio), int(10 * ratio)))
    (bx, by), (bw, bh) = b.getPosition(), b.getSize()
    (dx, dy), (dw, dh) = d.getPosition(), d.getSize()
    offsets = [1.5 + 0.25 * i for i in range(9)]
    return (band_color(image, ratio, [(bx + 0.85 * bw, by - o) for o in offsets]),
            band_color(image, ratio, [(dx - o, dy + dh / 2.) for o in offsets]), background)


def selection_colors():
    """The colours of the selected link (the input of b, away from its label), of a link that is not selected (the
    input of c), and of the node graph's background (a corner of the view)."""
    image, ratio = graph_image()
    background = QtGui.QColor(image.pixel(int(10 * ratio), int(10 * ratio)))
    return (link_color(image, ratio, background, edge_point(b, 0, 0.25)),
            link_color(image, ratio, background, edge_point(c, 0, 0.25)), background)


# the links of a selected node (a Group with an input) are drawn as selected (those of a selected Dot are not); the
# frames of the selected Group and Dot are checked too
a = dot("ThemeA", 0, 300)
b = app.createNode("fr.inria.built-in.Group")
b.setPosition(0, 500)
check(b.getMaxInputCount() >= 1, "a new Group has no input")
c = dot("ThemeC", 300, 500)
d = dot("ThemeD", 300, 300)
check(b.connectInput(0, a), "cannot connect the Group to a Dot")
c.connectInput(0, a)
show_tab("nodeGraph")  # the Group's own graph opened in the pane
app.clearSelection()
app.selectNode(b, False)
app.selectNode(d, False)
NatronGuiTest.sendKey("NodeGraph", "F")  # frame all
wait_idle()
selected, unselected, background = selection_colors()
check(selected.lightness() > 240, "a selected link is %s, not white, in the Dark theme" % selected.name())
theme.setValue(LIGHT)
wait_idle()
selected, unselected, background = selection_colors()
check(contrast(selected, background) >= 3.0, "in the Light theme, a selected link (%s) has a contrast of %.2f with the "
      "node graph (%s)" % (selected.name(), contrast(selected, background), background.name()))
check(contrast(selected, unselected) >= 1.5, "in the Light theme, a selected link (%s) looks like the others (%s)"
      % (selected.name(), unselected.name()))
node_frame, dot_frame, background = frame_colors()
for what, color in (("Group", node_frame), ("Dot", dot_frame)):
    check(contrast(color, background) >= 3.0, "in the Light theme, the frame of a selected %s (%s) has a contrast of "
          "%.2f with the node graph (%s)" % (what, color.name(), contrast(color, background), background.name()))

# the Curve Editor: a keyframe selected with a click adds no white to the light background (its derivative handles)
group = app.createNode("fr.inria.built-in.Group")
animated = group.createDoubleParam("tAnimated", "Animated")
for t, v in ((10, 0.0), (20, 1.0), (30, 0.0)):
    animated.setValueAtTime(v, t)
group.refreshUserParamsGUI()
open_settings_panel(group)
show_tab("CurveEditor")
click_tree_item("CurveEditorTree", "%s/%s" % (group.getLabel(), animated.getLabel()))
NatronGuiTest.sendKey("curveEditor", "A")  # frame the curve
wait_idle()


def pixels(image):
    """The pixels of image (QImage.pixel() values), every other one in each direction: the scans in Python stay short
    (the screenshots are at the device pixel ratio), and a curve or a handle still has many."""
    return [image.pixel(x, y) for y in range(0, image.height(), 2) for x in range(0, image.width(), 2)]


def white_pixels():
    """The number of the almost white pixels (each channel above 250: the light background is 245) of the Curve
    Editor's view, every other one in each direction."""
    path = os.path.join(tempfile.mkdtemp(), "curves.png")
    check(app.saveScreenshot(path, "curveEditor"), "no screenshot of the Curve Editor")
    image = QtGui.QImage(path)
    shutil.rmtree(os.path.dirname(path))
    return sum(1 for p in pixels(image) if (p >> 16) & 255 > 250 and (p >> 8) & 255 > 250 and p & 255 > 250)


before = white_pixels()
click("curveEditor", 20, 1.0)
after = white_pixels()
check(after <= before, "in the Light theme, the selected keyframe adds %d white pixels to the Curve Editor"
      % (after - before))

# a table (the paths of a multi-path parameter): its text has a contrast of at least 4.5:1 (the WCAG minimum for text)
# with its background
paths = group.createPathParam("tPaths", "Paths")
paths.setAsMultiPathTable()
paths.setValue("<Name>A</Name><Value>/tmp/first</Value><Name>B</Name><Value>/tmp/second</Value>")
group.refreshUserParamsGUI()
click_page(group, "User")
tables = list(param_widgets("tPaths", "TableView"))
check(len(tables) == 1, "tables of tPaths: %d" % len(tables))
table = tables[0]
table.clearSelection()
wait_idle()
pixmap = table.viewport().grab()
image, ratio = pixmap.toImage(), pixmap.devicePixelRatio()
row = table.visualRect(table.model().index(0, 1))
check(row.isValid() and row.height() > 0, "no first row in the table")
row_background = QtGui.QColor(image.pixel(int((row.right() - 2) * ratio), int(row.center().y() * ratio)))
text = max((QtGui.QColor(image.pixel(x, y)) for y in range(int(row.top() * ratio), int(row.bottom() * ratio))
            for x in range(int(row.left() * ratio), int(row.right() * ratio))),
           key=lambda c: contrast(c, row_background))
check(contrast(text, row_background) >= 4.5, "in the Light theme, the text of a table (%s) has a contrast of %.2f with "
      "its background (%s)" % (text.name(), contrast(text, row_background), row_background.name()))

# a parametric curve without a UI colour (white by default) on the light background of its view: the pixels of the
# diagonal are those that differ from the view with the curve bent down and with it bent up (where a bent curve
# covers the grid instead, the other one leaves the grid as the diagonal does; the view keeps its frame)
curves_node = app.createNode("fr.inria.built-in.Group")
curves = curves_node.createParametricParam("tLightCurves", "Light curves", 1)
curves.addControlPoint(0, 0.0, 0.0)
curves.addControlPoint(0, 1.0, 1.0)
curves_node.refreshUserParamsGUI()
open_settings_panel(curves_node)
click_page(curves_node, "User")
views = [w for w in param_widgets("tLightCurves") if w.metaObject().className() == "Natron::CurveWidget"]
check(len(views) == 1, "curve views of tLightCurves: %d" % len(views))
curve_view = views[0]


def curve_view_image():
    """The curve view of tLightCurves as shown, from a screenshot of the main window, in device pixels."""
    wait_idle()
    path = os.path.join(tempfile.mkdtemp(), "main.png")
    check(app.saveScreenshot(path), "no screenshot of the main window")
    image = QtGui.QImage(path)
    shutil.rmtree(os.path.dirname(path))
    window = curve_view.window()
    ratio = image.width() / float(window.width())
    origin = curve_view.mapTo(window, QtCore.QPoint(0, 0))
    return image.copy(int(origin.x() * ratio), int(origin.y() * ratio), int(curve_view.width() * ratio),
                      int(curve_view.height() * ratio))


def curve_pixels(image, others):
    """The background of image, and the pixels where image differs from it while each of the images others, which
    show other curves, has the plain background (not a grid line or a label that the curve crosses): (x, y, pixel), in
    device pixels, every other one in each direction (see pixels())."""
    own = pixels(image)
    theirs = [pixels(other) for other in others]
    background = collections.Counter(own).most_common(1)[0][0]
    columns = (image.width() + 1) // 2
    return background, [(2 * (i % columns), 2 * (i // columns), p) for i, p in enumerate(own)
                        if p != background and all(t[i] == background for t in theirs)]


def curve_color(image, others, point=None, radius=0):
    """The colour of the curve in image, at the core of its antialiased line: of curve_pixels(image, others), except
    those within radius device pixels of point (a control point, drawn as a 7-pixel dot), the one farthest from the
    background. The most common one is a partly covered pixel where the OpenGL implementation never covers a pixel
    fully with the 1.5-pixel smooth line (Mesa's llvmpipe on Ubuntu 24.04)."""
    background, curve = curve_pixels(image, others)
    if point is not None:
        curve = [c for c in curve if max(abs(c[0] - point[0]), abs(c[1] - point[1])) > radius]
    check(len(curve) > 10, "%d pixels of the curve" % len(curve))
    bg = QtGui.QColor(background)

    def distance(p):
        c = QtGui.QColor(p)
        return (c.red() - bg.red()) ** 2 + (c.green() - bg.green()) ** 2 + (c.blue() - bg.blue()) ** 2
    color = QtGui.QColor(max((c[2] for c in curve), key=distance))
    print("the curve's core: %s, of %d pixels of the curve alone" % (color.name(), len(curve)))
    return color


diagonal = curve_view_image()
curves.addControlPoint(0, 0.5, 0.0)
down = curve_view_image()
check(curves.getNControlPoints(0) == 3, "%d control points" % curves.getNControlPoints(0))
curves.deleteControlPoint(0, 1)
curves.addControlPoint(0, 0.5, 1.0)
up = curve_view_image()
check(diagonal.size() == down.size() == up.size(), "the curve view changed size")
# the background: the most common colour of the view (a corner may be on a grid line or an axis label)
view_background = QtGui.QColor(collections.Counter(pixels(diagonal)).most_common(1)[0][0])
drawn = curve_color(diagonal, (down, up))
check(contrast(drawn, view_background) >= 3.0, "in the Light theme, a parametric curve without a UI colour (%s) has a "
      "contrast of %.2f with its view (%s)" % (drawn.name(), contrast(drawn, view_background), view_background.name()))
# the diagonal again, selected: a double click on it (the centre of the view) adds a control point there, which
# selects the curve and the point; the curve was drawn in a light yellow. The selected point, its derivative handles
# and its value are drawn in black in a light theme, so a click on the curve, a third of the way from its first point
# to the new one (the handles are at most a third of the way back from it), keeps the curve selected and deselects
# the point (CurveWidget::mousePressEvent()); the point, then in the colour of the unselected curve, is left out
curves.deleteControlPoint(0, 1)
view_name = name_for_events(curve_view, "LightCurves")
double_click(view_name, curve_view.width() / 2, curve_view.height() / 2)
check(curves.getNControlPoints(0) == 3, "the double click on the curve gave %d control points"
      % curves.getNControlPoints(0))
ratio = diagonal.width() / float(curve_view.width())
centre = (diagonal.width() / 2.0, diagonal.height() / 2.0)
diagonal_pixels = curve_pixels(diagonal, (down, up))[1]
first = min(diagonal_pixels, key=lambda c: c[0])
target = centre[0] - (centre[0] - first[0]) * 2.0 / 3.0
on_curve = min(diagonal_pixels, key=lambda c: abs(c[0] - target))
click(view_name, on_curve[0] / ratio, on_curve[1] / ratio)
check(curves.getNControlPoints(0) == 3, "the click on the curve gave %d control points" % curves.getNControlPoints(0))
drawn = curve_color(curve_view_image(), (down, up), centre, 8 * ratio)
# the selected colour is a yellow: not the black of a selected point or its handles (the click didn't deselect it),
# nor the grey of the unselected curve (the click deselected the curve too)
check(drawn.red() > drawn.blue() + 0x20, "the selected curve measures %s, not its yellow" % drawn.name())
check(contrast(drawn, view_background) >= 3.0, "in the Light theme, a selected parametric curve (%s) has a contrast of "
      "%.2f with its view (%s)" % (drawn.name(), contrast(drawn, view_background), view_background.name()))

# new backdrops: a light grey in the Light theme, on its 0.85 node graph, so that the links show on them (black by
# default, 11:1; the selected ones 3.7:1); the Dark theme keeps its 0.45 grey
def new_backdrop_color():
    """The colour of a new backdrop, which is then deleted."""
    backdrop = app.createNode("fr.inria.built-in.BackDrop")
    check(backdrop is not None, "createNode(BackDrop) failed")
    color = QtGui.QColor.fromRgbF(*backdrop.getColor())
    backdrop.destroy()
    wait_idle()
    return color


def check_grey(color, value, what):
    check(all(abs(c - value) < 0.01 for c in (color.redF(), color.greenF(), color.blueF())),
          "%s is %s, not a %g grey" % (what, color.name(), value))


theme.setValue(DARK)
wait_idle()
dark_backdrop = new_backdrop_color()
check_grey(dark_backdrop, 0.45, "a new backdrop in the Dark theme")
theme.setValue(LIGHT)
wait_idle()
light_backdrop = new_backdrop_color()
check_grey(light_backdrop, 0.75, "a new backdrop in the Light theme")
show_tab("nodeGraph")
app.clearSelection()
app.selectNode(b, False)
wait_idle()
selected, unselected, background = selection_colors()
for what, color, minimum in (("a link", unselected, 4.5), ("a selected link", selected, 3.0)):
    check(contrast(color, light_backdrop) >= minimum, "in the Light theme, %s (%s) has a contrast of %.2f with a new "
          "backdrop (%s)" % (what, color.name(), contrast(color, light_backdrop), light_backdrop.name()))

# the colours of a link when it is selected, highlighted (a connection hint) or rendering: a contrast of 3:1 with the
# node graph, in a light theme with a new backdrop too, and far from the colour of the other links, in both themes, and
# also in custom themes whose link colour is close to the one preferred (white links on a dark node graph, links of the
# selection colour on a light one); the selected link was white, or black for light links, whatever the node graph,
# and the connection hints green. In a dark theme the colours stay vivid (made lighter for the backdrops, they turned
# pastel): those of the Dark theme are those of the earlier versions, and with white links a selected one takes the
# selection colour. With dark backdrops on a light node graph (on_backdrop False), no colour can have 3:1 with both:
# the colours keep 3:1 with the node graph, and still differ from the other links.
def check_state_colors(what, backdrop, on_backdrop=True, expected=None):
    """Checks the colours of the states of the input link of b, against the colour of a new backdrop and the node
    graph's background (a corner of the view, grabbed alone), and those given in expected (state: 8-bit colour)."""
    show_tab("nodeGraph")
    graphs = [w for w in all_widgets() if w.objectName() == "nodeGraph" and w.isVisible()]
    check(len(graphs) == 1, "visible node graphs named nodeGraph: %d" % len(graphs))
    wait_idle()
    corner = graphs[0].grab(QtCore.QRect(0, 0, 16, 16))
    ratio = corner.devicePixelRatio()
    graph = QtGui.QColor(corner.toImage().pixel(int(10 * ratio), int(10 * ratio)))
    link = QtGui.QColor.fromRgbF(*NatronGuiTest.getEdgeStyle(b.getScriptName(), 0)["color"][:3])
    for state in ("selected", "highlighted", "rendering"):
        color = QtGui.QColor.fromRgbF(*NatronGuiTest.getEdgeStateColor(b.getScriptName(), 0, state)[:3])
        for on, bg in (("the node graph", graph), ("a new backdrop", backdrop))[:2 if on_backdrop else 1]:
            check(contrast(color, bg) >= 3.0, "%s: a %s link (%s) has a contrast of %.2f with %s (%s)"
                  % (what, state, color.name(), contrast(color, bg), on, bg.name()))
        distance = sum((x - y) ** 2 for x, y in zip(color.getRgbF()[:3], link.getRgbF()[:3])) ** 0.5
        check(distance >= 0.4, "%s: a %s link (%s) is too close to the other links (%s)"
              % (what, state, color.name(), link.name()))
        if expected and state in expected:
            want = QtGui.QColor(*expected[state])
            check(all(abs(x - y) <= 1 for x, y in zip(color.getRgb()[:3], want.getRgb()[:3])),
                  "%s: a %s link is %s, not %s" % (what, state, color.name(), want.name()))


def eight_bit(name):
    """The 8-bit colour of the colour preference name, as stored (that of the Custom theme)."""
    param = settings.getParam(name)
    return tuple(int(round(param.getValue(i) * 255)) for i in range(3))


VIVID = {"selected": (255, 255, 255), "highlighted": (0, 255, 0), "rendering": (243, 149, 0)}
theme.setValue(DARK)
wait_idle()
check_state_colors("the Dark theme", dark_backdrop, on_backdrop=False, expected=VIVID)
theme.setValue(LIGHT)
wait_idle()
check_state_colors("the Light theme", light_backdrop)
link_colors = {name: settings.getParam(name) for name in ("text", "base", "backdropColor", "linkColor")}
stored_links = {name: [param.getValue(i) for i in range(3)] for name, param in link_colors.items()}
theme.setValue(CUSTOM)
for name, rgb, links, on_backdrop, expected in (
        ("a dark custom theme with white links", (0.9, 0.2, 0.45), (1., 1., 1.), False,
         {"selected": eight_bit("selection"), "rendering": VIVID["rendering"]}),
        ("a light custom theme with orange links", (0.1, 0.85, 0.75), (144 / 255., 71 / 255., 0.), True, {}),
        ("a light custom theme with the dark backdrops of the Dark theme", (0.1, 0.85, 0.45), (0., 0., 0.), False, {})):
    for param, value in zip(("text", "base", "backdropColor"), rgb):
        link_colors[param].set(value, value, value, 1.)
    link_colors["linkColor"].set(links[0], links[1], links[2], 1.)
    check_state_colors(name, QtGui.QColor.fromRgbF(rgb[2], rgb[2], rgb[2]), on_backdrop, expected)
for name, param in link_colors.items():
    param.set(stored_links[name][0], stored_links[name][1], stored_links[name][2], 1.)
theme.setValue(LIGHT)
wait_idle()

# a light selection colour in a custom theme (the Light theme's colours otherwise): the selected link still reaches 3:1
custom_colors = {name: settings.getParam(name) for name in ("text", "base", "selection")}
stored = {name: [param.getValue(i) for i in range(3)] for name, param in custom_colors.items()}
theme.setValue(CUSTOM)
custom_colors["text"].set(0.1, 0.1, 0.1, 1.)
custom_colors["base"].set(0.85, 0.85, 0.85, 1.)
custom_colors["selection"].set(1., 1., 0., 1.)  # yellow: darker(150) alone gives 1.8:1
show_tab("nodeGraph")
app.clearSelection()
app.selectNode(b, False)
wait_idle()
selected, unselected, background = selection_colors()
check(contrast(selected, background) >= 3.0, "with a yellow selection colour, a selected link (%s) has a contrast of "
      "%.2f with the node graph (%s)" % (selected.name(), contrast(selected, background), background.name()))
for name, param in custom_colors.items():
    param.set(stored[name][0], stored[name][1], stored[name][2], 1.)
theme.setValue(DARK)
wait_idle()

# Start from Dark and Start from Light (the Appearance page): the button copies the colours of its theme to the
# Appearance colours, the Custom colours, and selects Custom, also when Custom is already selected (it replaces the
# custom colours then); without them, a theme change keeps the stored colours
appearance = {name: settings.getParam(name) for name in NatronGuiTest.getThemeColors("dark")}
check(len(appearance) >= 10 and all(param is not None for param in appearance.values()),
      "the Appearance colours: %s" % sorted(appearance))


def appearance_values():
    return {name: [param.getValue(i) for i in range(param.getNumDimensions())] for name, param in appearance.items()}


def check_start_from(button, theme_name, before):
    """Presses button with the theme before selected, then checks that the theme is Custom and that each Appearance
    colour is that of the theme theme_name."""
    theme.setValue(before)
    wait_idle()
    settings.getParam(button).trigger()
    wait_idle()
    check(theme.getValue() == CUSTOM, "%s with the theme %d selected gives the theme %d, not Custom"
          % (button, before, theme.getValue()))
    values = appearance_values()
    for name, expected in NatronGuiTest.getThemeColors(theme_name).items():
        check(all(abs(v - e) < 1e-6 for v, e in zip(values[name], expected)) and len(values[name]) == len(expected),
              "%s with the theme %d selected: %s is %r, not the %s theme's %r"
              % (button, before, name, values[name], theme_name, expected))


stored_appearance = appearance_values()
theme.setValue(LIGHT)
wait_idle()
check(appearance_values() == stored_appearance, "a theme change changed the stored Appearance colours")
check_start_from("appearanceStartFromLight", "light", DARK)
check_start_from("appearanceStartFromDark", "dark", LIGHT)
check_start_from("appearanceStartFromLight", "light", CUSTOM)  # replaces the custom colours, from Dark's
for name, param in appearance.items():
    for i, value in enumerate(stored_appearance[name]):
        param.setValue(value, i)
theme.setValue(DARK)
wait_idle()
