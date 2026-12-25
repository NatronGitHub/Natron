# A colour of Preferences > Appearance changed while the Curve Editor is hidden (another tab of its pane is shown):
# the Curve Editor paints again with the new colour when its tab is shown. An OpenGL widget shows its last rendering
# again when it is shown, and the repaint that a colour change asks for does nothing on a hidden widget: the Curve
# Editor kept the colours of before the change until something else repainted it (a light theme chosen in the
# Preferences showed a black Curve Editor).
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
settings = natron.getSettings()
# what the screen shows: an X11 server (the Xvfb of the Linux runs), where nothing else covers the window and grabbing
# the screen asks for no permission (macOS asks for Screen Recording; Wayland gives no screen image)
if QtGui.QGuiApplication.platformName() != "xcb":
    NatronGuiTest.skip("needs X11 to read the screen; the platform is %s" % QtGui.QGuiApplication.platformName())


def screen_white_fraction(widget):
    """The fraction of the pixels that the screen shows of widget that are white (an OpenGL widget's own grab() renders
    it again: only the screen shows a stale rendering)."""
    start = time.monotonic()
    while time.monotonic() - start < 1.0:  # an OpenGL widget reaches the screen after a few passes of the event loop
        NatronGuiTest.waitIdle(0.05)
    top_left = widget.mapToGlobal(QtCore.QPoint(0, 0))
    image = QtGui.QGuiApplication.primaryScreen().grabWindow(0, top_left.x(), top_left.y(), widget.width(),
                                                             widget.height()).toImage()
    check(not image.isNull() and image.width() > 10 and image.height() > 10,
          "no screen image of the Curve Editor (%dx%d)" % (image.width(), image.height()))
    white = total = 0
    for y in range(0, image.height(), 4):
        for x in range(0, image.width(), 4):
            c = QtGui.QColor(image.pixel(x, y))
            total += 1
            if min(c.red(), c.green(), c.blue()) >= 230:
                white += 1
    return float(white) / total


def curve_widget():
    widgets = [w for w in all_widgets() if w.metaObject().className() == "Natron::CurveWidget"]
    check(len(widgets) == 1, "Curve Editor views: %d" % len(widgets))
    return widgets[0]


def pane_and_index(widget):
    """The pane (tab widget) of the tab that holds widget, and that tab's index."""
    for w in pane_widgets():
        pane = app.getTabWidget(w.objectName())
        if pane is None:
            continue
        for i in range(pane.count()):
            pane.setCurrentIndex(i)
            t = pane.currentWidget()
            if t is not None and (t is widget or t.isAncestorOf(widget)):
                return pane, i
    raise AssertionError("no pane holds the Curve Editor")


curve = curve_widget()
pane, curve_index = pane_and_index(curve)
check(pane.count() > 1, "the pane of the Curve Editor has no other tab")
wait_idle()
# its first rendering, with the dark background of the default colours (and the screen image tells it apart)
check(screen_white_fraction(curve) < 0.1, "the Curve Editor is white on the screen before its background changes")
pane.setCurrentIndex(0 if curve_index != 0 else 1)
wait_idle()
check(not curve.isVisible(), "the Curve Editor is visible behind another tab")

background = settings.getParam("curveEditorBG")
saved = [background.getValue(i) for i in range(3)]
try:
    background.set(1., 1., 1., 1.)
    wait_idle()
    pane.setCurrentIndex(curve_index)
    wait_idle()
    check(curve.isVisible(), "the Curve Editor is not shown")
    # the grid, the scale and the playhead cover a part of the background
    fraction = screen_white_fraction(curve)
    check(fraction > 0.5, "the Curve Editor shown after its background changed to white is %.0f%% white: it shows "
          "its rendering of before the change" % (100 * fraction))
finally:
    background.set(*saved, 1.)
    wait_idle()
