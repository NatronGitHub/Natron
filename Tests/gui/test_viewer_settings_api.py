"""The settings of a Viewer from Python (PyViewer): gain, gamma, auto-contrast, colorspace, layer and alpha channel,
checkerboard, user region of interest, clip to project, full-frame processing, frame rate and its lock, pause, and
the visibility of the toolbars, the player, the information bar and the timeline.

Each setter changes what its getter returns, a bad value raises ValueError without changing the setting, and the
setters raise RuntimeError outside the main thread.
"""
import threading

import NatronEngine
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

viewer = viewer_node(app)
v = app.getViewer("Viewer1")
gen = app.createNode(GENERATOR)
viewer.connectInput(0, gen)
fit_viewer()
check(app.waitForRenders(30), "waitForRenders()")


def check_raises(error, call, what):
    try:
        call()
    except error:
        return
    check(False, "%s did not raise %s" % (what, error.__name__))


def check_bool(getter, setter, what):
    """setter(b) makes getter() return b, both ways, from the default."""
    default = getter()
    for b in (not default, default):
        setter(b)
        wait_idle()
        check(getter() == b, "%s: set to %r, got %r" % (what, b, getter()))


# gain (a factor; the viewer shows f-stops) and gamma
check_close(v.getGain(), 1.0, 1e-9, "the default gain")
v.setGain(4.0)
wait_idle()
check_close(v.getGain(), 4.0, 1e-9, "the gain")
check_raises(ValueError, lambda: v.setGain(0.), "setGain(0)")
check_raises(ValueError, lambda: v.setGain(-1.), "setGain(-1)")
check_close(v.getGain(), 4.0, 1e-9, "the gain after a bad gain")
v.setGain(1.0)
check_close(v.getGamma(), 1.0, 1e-9, "the default gamma")
v.setGamma(2.2)
wait_idle()
check_close(v.getGamma(), 2.2, 1e-9, "the gamma")
check_raises(ValueError, lambda: v.setGamma(0.), "setGamma(0)")
v.setGamma(1.0)
check_bool(v.isAutoContrastEnabled, v.setAutoContrastEnabled, "auto-contrast")

# the colorspace, by the names of its menu
default_colorspace = v.getColorspace()
check(default_colorspace in ("Linear(None)", "sRGB", "Rec.709"), "the default colorspace %r" % default_colorspace)
for name in ("Linear(None)", "Rec.709", "sRGB"):
    v.setColorspace(name)
    wait_idle()
    check(v.getColorspace() == name, "colorspace: set to %r, got %r" % (name, v.getColorspace()))
check_raises(ValueError, lambda: v.setColorspace("NoSuchColorspace"), "setColorspace(unknown)")
check(v.getColorspace() == "sRGB", "the colorspace after an unknown one: %r" % v.getColorspace())
v.setColorspace(default_colorspace)

# the layer and the alpha channel, by the names of their menus
layer, alpha = v.getLayer(), v.getAlphaChannel()
print("layer %r, alpha channel %r" % (layer, alpha))
check(layer and alpha, "no layer or alpha channel name")
# another channel of the layer as the alpha channel (the menu names the channels "<layer>.<channel>")
other = alpha.rsplit(".", 1)[0] + ".R"
v.setAlphaChannel(other)
wait_idle()
check(v.getAlphaChannel() == other, "alpha channel: set to %r, got %r" % (other, v.getAlphaChannel()))
check(v.getLayer() == layer, "setAlphaChannel() changed the layer to %r" % v.getLayer())
v.setAlphaChannel(alpha)
wait_idle()
check(v.getAlphaChannel() == alpha, "alpha channel: set back to %r, got %r" % (alpha, v.getAlphaChannel()))
# a layer that the input doesn't have: the viewer shows its color layer, as when a project names one
v.setLayer("NoSuchLayer.RGBA")
wait_idle()
check(v.getLayer() == layer, "layer: set to a missing one, got %r" % v.getLayer())
v.setLayer(layer)
wait_idle()
check(v.getLayer() == layer, "layer: set back to %r, got %r" % (layer, v.getLayer()))

check_bool(v.isCheckerboardEnabled, v.setCheckerboardEnabled, "checkerboard")

# the user region of interest
check_bool(v.isUserRoIEnabled, v.setUserRoIEnabled, "user RoI")
v.setUserRoI(NatronEngine.RectD(10., 20., 110., 220.))
roi = v.getUserRoI()
check((roi.left(), roi.bottom(), roi.right(), roi.top()) == (10., 20., 110., 220.),
      "the user RoI: %r" % ((roi.left(), roi.bottom(), roi.right(), roi.top()),))
check_raises(ValueError, lambda: v.setUserRoI(NatronEngine.RectD(10., 20., 10., 220.)), "setUserRoI(empty)")

check_bool(v.isClipToProjectEnabled, v.setClipToProjectEnabled, "clip to project")
check_bool(v.isFullFrameProcessingEnabled, v.setFullFrameProcessingEnabled, "full-frame processing")

# the frame rate and its lock
check_bool(v.isFpsLocked, v.setFpsLocked, "fps lock")
v.setFpsLocked(False)
v.setFps(12.5)
check_close(v.getFps(), 12.5, 1e-9, "the fps")
check_raises(ValueError, lambda: v.setFps(0.), "setFps(0)")
v.setFpsLocked(True)

# pause: the input A only, then both
check(not v.isPaused(0) and not v.isPaused(1), "paused at the start")
v.setPaused(True, False)
check(v.isPaused(0) and not v.isPaused(1), "setPaused(True, False): %r %r" % (v.isPaused(0), v.isPaused(1)))
v.setPaused(True)
check(v.isPaused(0) and v.isPaused(1), "setPaused(True): %r %r" % (v.isPaused(0), v.isPaused(1)))
v.setPaused(False)
check(not v.isPaused(0) and not v.isPaused(1), "setPaused(False): %r %r" % (v.isPaused(0), v.isPaused(1)))
check_raises(ValueError, lambda: v.isPaused(2), "isPaused(2)")

# the toolbars, the player, the information bar and the timeline
for part in ("LeftToolbar", "RightToolbar", "TopToolbar", "Player", "Infobar", "Timeline"):
    check_bool(getattr(v, "is%sVisible" % part), getattr(v, "set%sVisible" % part), part)
# the setters raise RuntimeError outside the main thread, as setZoom() does

outside = []


def call_outside_main_thread():
    # (a bad value too: the thread is checked first)
    for gain in (2.0, 0.):
        try:
            v.setGain(gain)
            outside.append(None)
        except RuntimeError:
            outside.append("RuntimeError")
        except ValueError:
            outside.append("ValueError")


thread = threading.Thread(target=call_outside_main_thread)
thread.start()
thread.join(30)
check(outside == ["RuntimeError", "RuntimeError"], "setGain() outside the main thread: %r" % outside)
check_close(v.getGain(), 1.0, 1e-9, "the gain after a call outside the main thread")
