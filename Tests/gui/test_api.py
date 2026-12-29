# Public API of #1455 part 2: undo/redo/history, waitForRenders, viewer fit/zoom/centre, getPixel/getImage,
# widget names.
import array
import threading

import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

require_plugin(GENERATOR)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
gen = app.createNode(GENERATOR)
viewer.connectInput(0, gen)
v.fit()
check(app.waitForRenders(30), "waitForRenders()")
check(not NatronGuiTest.isRendering(), "no render after waitForRenders()")

# The functions that change the viewer (fit(), setZoom(), setCenter(), the playback functions, the inputs, ...)
# and the layout (moveTab(), the PyTabWidget functions, ...) raise RuntimeError outside the main thread (e.g. in a
# callback that runs in a render thread), as getPixel() and getImage() do, and change nothing
outside = []
Natron = NatronEngine.Natron
pane = app.getTabWidget("pane1")
check(pane is not None, "the pane pane1")
OUTSIDE_CALLS = (
    ("fit", v.fit), ("setZoom", lambda: v.setZoom(2.)), ("setCenter", lambda: v.setCenter(0., 0.)),
    ("getPixel", lambda: v.getPixel(0., 0.)),
    ("seek", lambda: v.seek(5)), ("startForward", v.startForward), ("startBackward", v.startBackward),
    ("pause", v.pause), ("redraw", v.redraw), ("renderCurrentFrame", v.renderCurrentFrame),
    ("setFrameRange", lambda: v.setFrameRange(3, 7)),
    ("setPlaybackMode", lambda: v.setPlaybackMode(Natron.PlaybackModeEnum.ePlaybackModeOnce)),
    ("setCompositingOperator",
     lambda: v.setCompositingOperator(Natron.ViewerCompositingOperatorEnum.eViewerCompositingOperatorWipeOver)),
    ("setAInput", lambda: v.setAInput(0)), ("setBInput", lambda: v.setBInput(0)),
    ("setChannels", lambda: v.setChannels(Natron.DisplayChannelsEnum.eDisplayChannelsR)),
    ("setProxyModeEnabled", lambda: v.setProxyModeEnabled(True)), ("setProxyIndex", lambda: v.setProxyIndex(1)),
    ("setCurrentView", lambda: v.setCurrentView(0)),
    ("getImage", v.getImage), ("setGain", lambda: v.setGain(2.)),
    # the layout functions too
    ("moveTab", lambda: app.moveTab("Viewer1", pane)), ("splitVertically", pane.splitVertically),
    ("setCurrentIndex", lambda: pane.setCurrentIndex(0)),
)


def viewer_state():
    """What the calls outside the main thread could change."""
    centre = v.getCenter()
    return (v.getCurrentFrame(), v.getFrameRange(), v.getPlaybackMode(), v.getCompositingOperator(),
            v.getChannels(), v.isProxyModeEnabled(), v.getProxyIndex(), v.getAInput(), v.getBInput(),
            round(v.getZoom(), 9), round(centre.x, 6), round(centre.y, 6), v.getGain(), pane.count(),
            pane.getCurrentIndex())


before = viewer_state()


def call_outside_main_thread():
    for name, call in OUTSIDE_CALLS:
        try:
            call()
            outside.append((name, None))
        except RuntimeError:
            outside.append((name, "RuntimeError"))
        except Exception as e:  # pylint: disable=broad-except
            outside.append((name, type(e).__name__))


thread = threading.Thread(target=call_outside_main_thread)
thread.start()
thread.join(30)
check(not thread.is_alive(), "the viewer calls outside the main thread did not return")
check(all(error == "RuntimeError" for _, error in outside) and len(outside) == len(OUTSIDE_CALLS),
      "outside the main thread: %r, expected RuntimeError for each" % outside)
wait_idle()  # a playback or a render started by mistake would show here
after = viewer_state()
check(after == before, "the calls outside the main thread changed the viewer: %r, then %r" % (before, after))

# zoom and centre
z = v.getZoom()
v.setZoom(z * 2)
check_close(v.getZoom(), z * 2, 1e-6, "setZoom()")
c = v.getCenter()
v.setCenter(c.x + 100, c.y + 50)
c2 = v.getCenter()
check_close(c2.x, c.x + 100, 1e-6, "setCenter() x")
check_close(c2.y, c.y + 50, 1e-6, "setCenter() y")
w = v.canvasToWidget(100., 200.)
p = v.widgetToCanvas(w.x, w.y)
check_close(p.x, 100., 1e-6, "widgetToCanvas(canvasToWidget()) x")
check_close(p.y, 200., 1e-6, "widgetToCanvas(canvasToWidget()) y")
v.fit()
check(app.waitForRenders(30), "waitForRenders() after fit()")

# after fit(), the image is centred in the viewer: its centre maps to the centre of the widget
gl = [w for w in all_widgets() if w.objectName() == "Viewer1" and w.metaObject().className().endswith("ViewerGL")]
check(len(gl) == 1, "one ViewerGL named Viewer1")
x, y = rod_center(gen)
cx, cy = v.getCenter().x, v.getCenter().y
check_close(cx, x, 1e-3, "fit() centres the image (x)")
check_close(cy, y, 1e-3, "fit() centres the image (y)")
wc = v.canvasToWidget(x, y)
check_close(wc.x, gl[0].width() / 2.0, 1.0, "canvasToWidget(image centre) x")
check_close(wc.y, gl[0].height() / 2.0, 1.0, "canvasToWidget(image centre) y")

# the float image, before the display LUT: the generator fills it with 0.5
x, y = rod_center(gen)
px = v.getPixel(x, y)
check_close(px.r, 0.5, 1e-3, "getPixel() red")
check_close(px.a, 0.5, 1e-3, "getPixel() alpha")
try:
    v.getPixel(-12345.5, -54321.2)
except ValueError as e:
    check("(-12345.5, -54321.2)" in str(e), "getPixel() error message: %r" % str(e))
else:
    check(False, "getPixel() did not fail outside the image")
bounds, data = v.getImage()
pixels = array.array('f', data)
check(len(pixels) > 0 and len(pixels) % 4 == 0, "getImage() pixels")
check_close(pixels[0], 0.5, 1e-3, "getImage() first red")
check(bounds.width() > 0 and bounds.height() > 0, "getImage() bounds")
import NatronEngine
region = NatronEngine.RectD()
region.set(x - 10, y - 10, x + 10, y + 10)
rbounds, rdata = v.getImage(0, region)
check(len(rdata) < len(data) and rbounds.width() <= 21 * 2 ** 3, "getImage() with a region")

# undo/redo/history with the node graph's delete
app.clearSelection()
app.selectNode(gen, True)
NatronGuiTest.sendKey("NodeGraph", "Backspace")
wait_idle()
check(app.canUndo(), "canUndo() after a delete")
n = app.getUndoIndex()
hist = app.getUndoHistory()
check(n == len(hist) and n > 0, "getUndoIndex() == len(getUndoHistory()): %r %r" % (n, hist))
app.undo()
wait_idle()
check(app.getNode(gen.getScriptName()) is not None, "app.undo() restored the node")
check(app.getUndoIndex() == n - 1 and app.canRedo(), "undo index and canRedo()")
app.redo()
wait_idle()
check(app.getNode(gen.getScriptName()) is None, "app.redo() deleted the node again")

# widget names
names = set(w.objectName() for w in all_widgets())
for n in ("nodeGraph", "Viewer1", "TimeLine", "PropertiesBin"):
    check(n in names, "a widget is named %s" % n)

# a choice parameter, through its combo box: the popup menu is answered
# with the item text, and the combo box gets the item that QMenu::exec() returns
PARAMS = "net.natron.test.Params"
# in the same binary as GENERATOR
require_plugin(PARAMS)
# created as the user does (Other > Test > ParamsTest in the node graph menu), so that its settings
# panel, with the parameter widgets, is open
vx, vy = viewer.getPosition()
NatronGuiTest.setDialogAnswers(["ParamsTest"])
NatronGuiTest.penEvent("NodeGraph", "press", vx - 300, vy - 300, button="right")
NatronGuiTest.penEvent("NodeGraph", "release", vx - 300, vy - 300, button="right")
wait_idle()
created = [n for n in app.getChildren() if n.getPluginID() == PARAMS]
check(len(created) == 1, "the node graph menu created %d %s nodes" % (len(created), PARAMS))
params = created[0]
choice = params.getParam("choiceFrom")
check(choice is not None and choice.getValue() == 0, "choiceFrom is 0")
# its combo box has the paramName property (its object name, dim-0, is used by the right-click
# menu): give it a name that penEvent() can find
combos = [w for w in all_widgets()
          if w.property("paramName") == "choiceFrom" and w.metaObject().className().endswith("ComboBox")]
check(len(combos) == 1, "one combo box has paramName choiceFrom: %d" % len(combos))
combos[0].setObjectName("testChoiceFromComboBox")
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["two"])
NatronGuiTest.penEvent("testChoiceFromComboBox", "press", 5, 5)  # the popup runs in the press
NatronGuiTest.penEvent("testChoiceFromComboBox", "release", 5, 5)
wait_idle()
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["type"] == "menu" and log[0]["answer"] == "two", "dialog log: %r" % log)
check(choice.getValue() == 2, "the combo box set choiceFrom to %r, not 2 (two)" % choice.getValue())
