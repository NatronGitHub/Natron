"""Dragging the tab of an OpenGL panel to another pane or to a floating window keeps it drawn (#536).

On Linux with X11 and Mesa, Natron 2.3 to 2.5 exited with a GLX error (BadValue in X_GLXCreateContext)
as soon as the Curve Editor tab was dragged. On macOS, the axis labels of a floating Curve Editor were
drawn as solid rectangles: moving a QOpenGLWidget to another top-level window recreated its OpenGL
context, and the text renderer kept using the glyph textures of the old one. Natron now shares the
contexts of its OpenGL widgets (Qt::AA_ShareOpenGLContexts), so that a widget keeps its context when it
moves, and the widgets release and recreate their OpenGL objects if their context is replaced.

The test drags the tabs the way the user does (press on the tab, move, release), with synthetic mouse
events sent to the tab bar, which grabs the mouse during a tab drag: the Curve Editor into the viewer's
pane, then each of the Curve Editor, the Dope Sheet and the viewer out of the main window (a floating
window) and back into the Node Graph's pane. After each drop, the panel's OpenGL view must be shown and
drawn in its new window: the Curve Editor and the Dope Sheet with their scale labels drawn as text, not
as solid rectangles (the test sets their scale colour to magenta to find the labels), the viewer with
its image.

A regression guard for the drag, float and dock path: Mesa llvmpipe under Xvfb may not reproduce the
driver-specific GLX error of the report.
"""
import importlib
import os
import tempfile

import NatronGuiTest
from natronpanes import *

QtCore, QtGui, QtWidgets = qt_modules()


def opengl_widget_class():
    """QOpenGLWidget, or None if this PySide doesn't have it.

    Qt 6 moved it to QtOpenGLWidgets, which CI's PySide6 packages don't install.
    """
    if hasattr(QtWidgets, "QOpenGLWidget"):  # PySide2
        return QtWidgets.QOpenGLWidget
    try:
        return importlib.import_module("PySide6.QtOpenGLWidgets").QOpenGLWidget
    except ImportError:
        return None


# imported before any widget is wrapped: PySide gives a widget the Python type of its most derived class
# that it knows, so QApplication.allWidgets() returns the OpenGL views as QOpenGLWidget objects only if
# PySide6.QtOpenGLWidgets is already loaded (a wrapper keeps its type, and shiboken6.wrapInstance()
# returns the existing wrapper)
QOpenGLWidget = opengl_widget_class()

VIEWER = "Viewer1"
LABEL_RGB = (255, 0, 255)  # the scale colour set by this test (labels, and the Dope Sheet's grid): no other magenta
VIEWER_TEXT_RGB = (200, 200, 200)  # the colour of the viewer's text (ViewerGL::Implementation::textRenderingColor)

# for each tab: the class of its OpenGL view
GL_CLASSES = {
    CURVE_EDITOR_LABEL: "Natron::CurveWidget",
    DOPE_SHEET_LABEL: "Natron::DopeSheetView",
    VIEWER: "Natron::ViewerGL",
}


def show_tab_label(label):
    """Makes the tab label the current tab of its pane."""
    name, index = pane_of(label)
    app.getTabWidget(name).setCurrentIndex(index)
    wait_idle()


def gl_view(label):
    """The OpenGL view of the tab label.

    Found in QApplication.allWidgets(), not by walking up parentWidget(): on Linux CI (PySide2), calling
    parentWidget() again on the view, after the wrapper of its first result was dropped, raised "Internal
    C++ object already deleted".
    """
    gl_class = GL_CLASSES[label]
    gls = [w for w in QtWidgets.QApplication.allWidgets() if w.metaObject().className() == gl_class]
    if label == VIEWER:
        gls = [w for w in gls if w.objectName() == VIEWER]
    check(len(gls) == 1, "found %d %s widgets" % (len(gls), gl_class))
    return gls[0]


def framebuffer(gl, what):
    """The framebuffer of gl (QOpenGLWidget::grabFramebuffer(), which renders it), or None without QOpenGLWidget.

    A null framebuffer (an OpenGL failure) fails the test: GuiApp.saveScreenshot() would skip it.
    """
    if QOpenGLWidget is None:
        return None
    check(isinstance(gl, QOpenGLWidget), "the %s is a %s, not a QOpenGLWidget" % (what, type(gl).__name__))
    fb = gl.grabFramebuffer()
    check(not fb.isNull() and fb.width() > 0, "no framebuffer for the %s" % what)
    return fb


def view_pixels(label, what):
    """The OpenGL view of the tab label as drawn, and its device pixel ratio.

    The view is returned as rows of (r, g, b) tuples, in device pixels: its framebuffer, or, without
    QOpenGLWidget in PySide, the part of the GuiApp.saveScreenshot() of its pane that it covers.
    """
    gl = gl_view(label)
    check(gl.isVisible(), "the %s is hidden after %s" % (label, what))
    img = framebuffer(gl, "%s after %s" % (label, what))
    if img is not None:
        scale = img.width() / gl.width()
    else:
        pane_name = pane_of(label)[0]
        pane = pane_widget(pane_name)
        fd, path = tempfile.mkstemp(suffix=".png", prefix="natron-gl-panel-")
        os.close(fd)
        try:
            check(app.saveScreenshot(path, pane_name),
                  "cannot take a screenshot of the %s after %s" % (label, what))
            shot = QtGui.QImage(path)
        finally:
            os.remove(path)
        check(not shot.isNull() and shot.width() > 0 and pane.width() > 0,
              "empty screenshot of the %s after %s" % (label, what))
        scale = shot.width() / pane.width()
        pos = gl.mapToGlobal(QtCore.QPoint(0, 0)) - pane.mapToGlobal(QtCore.QPoint(0, 0))
        img = shot.copy(round(pos.x() * scale), round(pos.y() * scale),
                        round(gl.width() * scale), round(gl.height() * scale))
    img = img.convertToFormat(QtGui.QImage.Format_RGB32)
    rows = []
    for y in range(img.height()):
        row = []
        for x in range(img.width()):
            p = img.pixel(x, y)
            row.append(((p >> 16) & 0xff, (p >> 8) & 0xff, p & 0xff))
        rows.append(row)
    return rows, scale


def text_marks(rows, is_text):
    """For each pixel of rows, whether its colour is_text(), outside the rows and columns of grid lines.

    The grid lines are the rows and columns that are is_text() on more than 90% of their length (the
    Dope Sheet draws its grid in its scale colour, and centres each label on a line).
    """
    height, width = len(rows), len(rows[0]) if rows else 0
    marks = [[is_text(c) for c in row] for row in rows]
    lines_x = [x for x in range(width) if sum(marks[y][x] for y in range(height)) > 0.9 * height]
    lines_y = [y for y in range(height) if sum(marks[y]) > 0.9 * width]
    for y in lines_y:
        marks[y] = [False] * width
    for row in marks:
        for x in lines_x:
            row[x] = False
    return marks


def solid_block(rows, marks, min_w, min_h):
    """The (x, y, w, h) of a block of at least min_w x min_h marked pixels of one colour, or None.

    A glyph drawn without its texture is a solid rectangle of the text colour, as wide as the advance of
    the character and as high as the font. The strokes of a glyph drawn from its texture are thinner than
    min_w, and anti-aliased.
    """
    height, width = len(rows), len(rows[0]) if rows else 0
    run = [0] * width  # for each column, the height of the run of one marked colour that ends at row y
    for y in range(height):
        row = rows[y]
        for x in range(width):
            if not marks[y][x]:
                run[x] = 0
            elif run[x] > 0 and rows[y - 1][x] == row[x]:
                run[x] += 1
            else:
                run[x] = 1
        x = 0
        while x < width:
            if run[x] < min_h:
                x += 1
                continue
            x1 = x + 1
            while x1 < width and run[x1] >= min_h and row[x1] == row[x]:
                x1 += 1
            if x1 - x >= min_w:
                return (x, y - min_h + 1, x1 - x, min_h)
            x = x1
    return None


def is_label(c):
    """Whether the pixel colour c is LABEL_RGB (magenta), possibly blended with a grey background."""
    r, g, b = c
    return abs(r - b) <= 3 and r - g >= 40


def view_pixels_drawn(label, what):
    """The pixels of the OpenGL view of the tab label (see view_pixels()), which must not be uniform."""
    rows, scale = view_pixels(label, what)
    colours = set(c for row in rows for c in row)
    check(len(colours) > 1, "the %s is a uniform %r after %s" % (label, next(iter(colours), None), what))
    return rows, scale


def check_text(label, what, rows, scale, is_text, min_pixels):
    """At least min_pixels pixels of text colour (is_text()), and no glyph drawn as a solid rectangle."""
    marks = text_marks(rows, is_text)
    n = sum(sum(row) for row in marks)
    print("%s after %s: %dx%d device pixels, %d text pixels" % (label, what, len(rows[0]), len(rows), n))
    check(n >= min_pixels, "the %s draws no text after %s (%d text pixels)" % (label, what, n))
    # wider than the strokes of an anti-aliased glyph, and about as tall as a digit
    block = solid_block(rows, marks, round(4 * scale), round(10 * scale))
    check(block is None, "the %s draws a solid rectangle %r of the text colour %r after %s: a glyph without its texture"
          % (label, block, block and rows[block[1]][block[0]], what))


def check_view_drawn(label, what):
    """The OpenGL view of the tab label is shown and drawn.

    The Curve Editor and the Dope Sheet draw their scale labels, the viewer its image; no glyph is a solid
    rectangle.
    """
    if label != VIEWER:
        rows, scale = view_pixels_drawn(label, what)
        check_text(label, what, rows, scale, is_label, 20)
        return
    fit_viewer()  # the image fills the viewer, whatever its new size
    rows, scale = view_pixels_drawn(label, what)
    # the Generator's image at the centre
    c = rows[len(rows) // 2][len(rows[0]) // 2]
    check(all(abs(v - srgb8(0.5)) <= 3 for v in c),
          "the viewer shows %r at its centre after %s, not the image (%d)" % (c, what, srgb8(0.5)))
    # The viewer's text (the format name, in VIEWER_TEXT_RGB) is drawn at sub-pixel positions with
    # GL_LINEAR glyph textures, so its strokes may never reach that grey: only an untextured glyph,
    # a solid rectangle of exactly that grey, is checked.
    check_text(label, what, rows, scale, lambda p: p == VIEWER_TEXT_RGB, 0)


def float_and_dock(label, main, home):
    """Drags the tab label out of the main window main (a floating window), then into the pane named home."""
    drag_tab_to(label, free_point(main))
    floating = gl_view(label).window()
    check(floating is not main, "the %s tab dropped outside the main window did not float" % label)
    check(floating.metaObject().className() == "Natron::FloatingWidget",
          "the %s is in a %s, not in a floating window" % (label, floating.metaObject().className()))
    check(floating.isVisible(), "the floating window of the %s is hidden" % label)
    check_view_drawn(label, "the drag out of the main window")

    # back into the main window: the floating window, now empty, closes
    pane = pane_widget(home)
    drag_tab_to(label, pane.mapToGlobal(pane.rect().center()))
    check(gl_view(label).window() is main, "the %s did not go back to the main window" % label)
    check(wait_until(lambda: not floating_windows(), 10), "the empty floating window of the %s is still shown" % label)
    check_view_drawn(label, "the drag back into the main window")


# the scale labels in a colour that no other drawing of these views has
settings = natron.getSettings()
for name in ("curveeditorScale", "dopesheetScale"):
    param = settings.getParam(name)
    check(param is not None, "no %s setting" % name)
    for dim, v in enumerate(LABEL_RGB):
        param.setValue(v / 255.0, dim)

# an image for the viewer
require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
viewer_node(app).connectInput(0, gen)
wait_idle()

main = main_window()
workshop = pane_of(CURVE_EDITOR_LABEL)[0]  # pane3 in the default layout, with the Node Graph and the Dope Sheet
viewer_pane = pane_of(VIEWER)[0]
check(workshop != viewer_pane, "the %s tab is in the viewer's pane" % CURVE_EDITOR_LABEL)
check(pane_of(DOPE_SHEET_LABEL)[0] == workshop, "the %s tab is not in the pane of the %s" % (DOPE_SHEET_LABEL, CURVE_EDITOR_LABEL))

# room right of the main window, so that the floating windows open on the screen (free_point() gives the main
# window the left half of the screen)
free_point(main)
print("screen %r, main window %r" % (QtGui.QGuiApplication.primaryScreen().geometry().getRect(),
                                     main.frameGeometry().getRect()))

# docked, before any drag: the checks pass when the views are drawn right
for label in (CURVE_EDITOR_LABEL, DOPE_SHEET_LABEL, VIEWER):
    show_tab_label(label)
    check_view_drawn(label, "the start")

# 1. the Curve Editor into another pane: the middle of the viewer's pane (the tab is added to it, or to a
#    new pane next to it if the drop is near the pane's border)
pane = pane_widget(viewer_pane)
drag_tab_to(CURVE_EDITOR_LABEL, pane.mapToGlobal(pane.rect().center()))
check(pane_of(CURVE_EDITOR_LABEL)[0] != workshop, "the %s tab is still in %s" % (CURVE_EDITOR_LABEL, workshop))
check(gl_view(CURVE_EDITOR_LABEL).window() is main, "the %s left the main window" % CURVE_EDITOR_LABEL)
check_view_drawn(CURVE_EDITOR_LABEL, "the drag to the viewer's pane")

# 2. each panel out of the main window, and back into the Node Graph's pane; the viewer last, because
#    it leaves its pane empty
for label in (CURVE_EDITOR_LABEL, DOPE_SHEET_LABEL, VIEWER):
    float_and_dock(label, main, workshop)

# Natron is still alive and responsive
app.getViewer(VIEWER).renderCurrentFrame(True)
wait_idle()
check(app.getNode(gen.getScriptName()) is not None, "the project lost its node")
print("the %s, %s and %s tabs were floated and docked again without a crash" % (CURVE_EDITOR_LABEL, DOPE_SHEET_LABEL, VIEWER))
