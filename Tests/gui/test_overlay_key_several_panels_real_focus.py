# NatronGuiTest: interactive
# The set-up of #2458 with the real keyboard focus and real key presses: with the settings panels of Transform,
# CornerPin and net.natron.test.OverlayDrag open, E typed while the mouse is over the viewer reaches the overlay of
# OverlayDrag, which adds 1 to its parameter x (Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp), outside a
# playback and during one, after a parameter change made from Python and after one typed in OverlayDrag's panel
# (Return commits it, and the mouse back over the viewer gives the viewer the focus again); the playback is checked to
# run while E is typed, and K to stop it.
# test_overlay_key_several_panels.py sends the keys to the viewer itself, with the synthetic focus; here the window
# system delivers them (NatronGuiTest.windowSystemKey(), QTest's way) to the widget that has the real focus, after
# Qt's shortcuts, as a user's key presses, and on X11 the keys and the mouse also come from XTest, through the X
# server. The panels are opened in the order of the issue (Transform, CornerPin, OverlayDrag), then in the reverse
# order, so that OverlayDrag's overlay is asked first, then last (Gui::getNodesEntitledForOverlays()).
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

NatronGuiTest.requireInteractive("the real keyboard focus and real key presses")
# ctest gives the interactive tests the real focus (NATRON_TEST_NO_FOCUS=0, Tests/CMakeLists.txt)
check(not synthetic_focus(), "the synthetic focus (NATRON_TEST_NO_FOCUS): this test needs the real one")

DRAG = "net.natron.test.OverlayDrag"
TRANSFORM = "net.sf.openfx.TransformPlugin"
CORNER_PIN = "net.sf.openfx.CornerPinPlugin"
for plugin in (GENERATOR, DRAG, TRANSFORM, CORNER_PIN):
    require_plugin(plugin)


viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
transform = app.createNode(TRANSFORM)
corner_pin = app.createNode(CORNER_PIN)
node = app.createNode(DRAG)
for n, plugin in ((gen, GENERATOR), (transform, TRANSFORM), (corner_pin, CORNER_PIN), (node, DRAG)):
    check(n is not None, "createNode(%s) failed" % plugin)
check(transform.connectInput(0, gen) and corner_pin.connectInput(0, transform) and node.connectInput(0, corner_pin)
      and viewer.connectInput(0, node), "could not connect Generator, Transform, CornerPin, OverlayDrag, viewer")
x = node.getParam("x")
y = node.getParam("y")
app.getProjectParam("frameRange").set(1, 1000)
v = app.getViewer("Viewer1")
v.setFrameRange(1, 1000)

main = [w for w in top_level_widgets() if w.metaObject().className() == "Natron::Gui"][0]
gl = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerGL" and w.isVisible()][0]
tab = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerTab" and w.isVisible()][0]
graph = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph" and w.isVisible()][0]
main.raise_()
main.activateWindow()
check(wait_until(lambda: QtWidgets.QApplication.activeWindow() is main, 10, step=lambda: process(0.1)),
      "Natron's window could not be activated: %r" % QtWidgets.QApplication.activeWindow())

xtest = XTest() if QtGui.QGuiApplication.platformName() == "xcb" else None
modes = ["window system"] + (["XTest"] if xtest else [])
print("platform %s; key deliveries: %s" % (QtGui.QGuiApplication.platformName(), ", ".join(modes)))


def viewer_has_focus():
    w = QtWidgets.QApplication.focusWidget()
    return w is not None and (w is tab or tab.isAncestorOf(w))


def hover_viewer(mode):
    """The mouse from the node graph (where the user opens the panels) to the middle of the generator in the viewer,
    which gives the viewer the keyboard focus (and the overlays their GainFocus) unless a field keeps it."""
    cx, cy = rod_center(gen)
    gx, gy = node_center(gen)
    if mode == "XTest":
        # the real pointer: the X server sends the Leave, the Enter and the motions
        xtest.move(graph, graph.width() // 2, graph.height() // 2)
        process(0.2)
        xtest.move(gl, gl.width() // 2 - 5, gl.height() // 2 - 5)
        process(0.2)
        xtest.move(gl, gl.width() // 2, gl.height() // 2)
        process(0.3)
    else:
        NatronGuiTest.penEvent("NodeGraph", "move", gx - 1000, gy - 1000, "none", windowSystem=True)
        NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none", windowSystem=True)
        NatronGuiTest.waitIdle(0.2, 0.0)  # (also during a playback, which is never idle)
    check(wait_until(viewer_has_focus, 5, step=lambda: process(0.1)),
          "%s: the mouse over the viewer did not give it the focus (focus widget %r)"
          % (mode, QtWidgets.QApplication.focusWidget()))


def type_key(mode, key):
    if mode == "XTest":
        xtest.keys([key])
    else:
        NatronGuiTest.windowSystemKey(key)


try:
    for mode in modes:
        for order in ((transform, corner_pin, node), (node, corner_pin, transform)):
            names = " then ".join(n.getScriptName() for n in order)
            what = "%s, panels %s" % (mode, names)
            for n in order:
                open_settings_panel(n)
            fit_viewer()
            v.redraw()
            wait_idle()
            drawn = [o["node"].split(".")[-1] for o in NatronGuiTest.getOverlayInfo("Viewer1")]
            print("%s: overlays drawn: %r" % (what, drawn))
            for n in order:
                check(n.getScriptName() in drawn,
                      "%s: the overlay of %s is not drawn: %r" % (what, n.getScriptName(), drawn))

            hover_viewer(mode)
            v.seek(1)
            wait_idle()
            x0 = x.getValue()
            type_key(mode, "E")
            wait_idle()
            print("%s, E: x %r -> %r (focus %r)" % (what, x0, x.getValue(), QtWidgets.QApplication.focusWidget()))
            check(x.getValue() == x0 + 1.0, "%s, E: x is %r instead of %r" % (what, x.getValue(), x0 + 1.0))

            # during a playback, just after a parameter change from Python (the issue's steps)
            x0 = x.getValue()
            type_key(mode, "L")
            try:
                check_playback_runs(app, what + ", L")
                y.setValue(y.getValue() + 1.0)
                NatronGuiTest.waitIdle(0.25, 0.0)
                type_key(mode, "E")
                NatronGuiTest.waitIdle(0.1, 0.0)
                check_playback_runs(app, what + ", E during a playback")
            finally:
                type_key(mode, "K")
            check_playback_stopped(app, what + ", K")
            print("%s, E during a playback: x %r -> %r" % (what, x0, x.getValue()))
            check(x.getValue() == x0 + 1.0,
                  "%s, E during a playback: x is %r instead of %r" % (what, x.getValue(), x0 + 1.0))

            # during a playback, after a value typed in OverlayDrag's panel: Return commits it, the mouse goes back
            # over the viewer, which gets the focus again
            x0 = x.getValue()
            y0 = y.getValue()
            type_key(mode, "L")
            try:
                check_playback_runs(app, what + ", L")
                # a click in the field of y in OverlayDrag's panel, as the user does
                # (not click_param_field(), which waits until the GUI is idle: a playback never is)
                field = param_field("y", count=1)
                fx, fy = field.width() / 2.0, field.height() / 2.0
                # (opened first, OverlayDrag's panel is at the bottom of the properties bin: the user scrolls to it)
                area = field.parentWidget()
                while area is not None and not isinstance(area, QtWidgets.QScrollArea):
                    area = area.parentWidget()
                if area is not None:
                    area.ensureWidgetVisible(field)
                    process(0.2)
                check(not field.visibleRegion().isEmpty(), "%s: the field of y is not visible" % what)
                if mode == "XTest":
                    xtest.click(field, int(fx), int(fy))
                    process(0.3)
                else:
                    NatronGuiTest.penEvent(field.objectName(), "move", fx, fy, button="none")
                    NatronGuiTest.penEvent(field.objectName(), "press", fx, fy, button="left")
                    NatronGuiTest.penEvent(field.objectName(), "release", fx, fy, button="left")
                    NatronGuiTest.waitIdle(0.1, 0.0)
                if mode != "XTest" and not field.hasFocus():
                    # (SpinBox::focusInEvent() takes a mouse focus only while QApplication::mouseButtons() has a
                    # button pressed, which the harness's click doesn't set: see type_uncommitted_and_quit(); a real
                    # click, from XTest, does)
                    field.setFocus(QtCore.Qt.MouseFocusReason)
                check(wait_until(lambda: field.hasFocus(), 5, step=lambda: process(0.1)),
                      "%s: the field of y did not get the focus (focus widget %r, active window %r)"
                      % (what, QtWidgets.QApplication.focusWidget(), QtWidgets.QApplication.activeWindow()))
                field.selectAll()
                for k in str(int(y0) + 5):
                    type_key(mode, k)
                type_key(mode, "Return")
                NatronGuiTest.waitIdle(0.25, 0.0)
                hover_viewer(mode)
                type_key(mode, "E")
                NatronGuiTest.waitIdle(0.1, 0.0)
                check_playback_runs(app, what + ", a typed value, then E during a playback")
            finally:
                # K is sent whatever happened, so that the playback stops (the first error stays the one reported)
                if not viewer_has_focus():
                    try:
                        hover_viewer(mode)
                    except AssertionError:
                        pass
                type_key(mode, "K")
                if not NatronGuiTest.waitIdle(2):
                    NatronGuiTest.sendKey("Viewer1", "K")
            check_playback_stopped(app, what + ", a typed value, then K")
            print("%s, a value typed in the panel, then E during a playback: y %r -> %r, x %r -> %r"
                  % (what, y0, y.getValue(), x0, x.getValue()))
            check(y.getValue() == y0 + 5.0,
                  "%s: the typed value of y is %r instead of %r" % (what, y.getValue(), y0 + 5.0))
            check(x.getValue() == x0 + 1.0,
                  "%s, a typed value, then E during a playback: x is %r instead of %r" % (what, x.getValue(), x0 + 1.0))

            for n in order:
                close_settings_panel(n)
finally:
    if xtest:
        xtest.close()
