"""Zooming out after playback shows cached frames without rendering the graph.

The project format is 321x181, odd at mipmap level 1, so that the downscale has
pixels across the edges of the image (which, before #2595 was fixed, were left
unrendered, and made the graph render again in strips), and small, so that the
whole image is inside the Viewer at both zooms, even in a small Xvfb screen.
Generator -> Params -> Params -> Viewer, the Params animated (frame-varying, as
in a real sequence). The playback renders frames 1-5 at 60% (mipmap level 0, the
level of any zoom above 50%). Zooming out to 30% (mipmap level 1) shows the
current frame and, played again, the same frames: the Viewer uses the same frame
at the finer level if it's already cached (the node cache downscales it), and no
node of the graph renders (no kOfxImageEffectActionRender of the test plug-ins).
The node cache must keep its images: no free RAM is kept ("System RAM to keep
free" set to 0).
"""
# NatronGuiTest: timeout 300 (two playbacks of a Debug build)
import NatronEngine
import NatronGuiTest
from natrontest import *

PARAMS = "net.natron.test.Params"
FIRST, LAST = 1, 5

for plugin in (GENERATOR, PARAMS):
    require_plugin(plugin)

app.addFormat("ZoomOutOdd 321x181 1")
app.getProjectParam("outputFormat").set("ZoomOutOdd")
viewer_node_ = viewer_node(app)
viewer = app.getViewer("Viewer1")
generator = app.createNode(GENERATOR)
filters = []
previous = generator
for i in range(2):
    f = app.createNode(PARAMS)
    f.connectInput(0, previous)
    knob = f.getParam("doubleFrom")
    knob.setValueAtTime(0.0, FIRST)
    knob.setValueAtTime(1.0, LAST)
    filters.append(f)
    previous = f
viewer_node_.connectInput(0, previous)
viewer.setFrameRange(FIRST, LAST)
viewer.setPlaybackMode(NatronEngine.Natron.PlaybackModeEnum.ePlaybackModeOnce)


def renders():
    return test_plugin_counter("Generator.render"), test_plugin_counter("Params.render")


def play():
    viewer.seek(FIRST)
    wait_idle()
    viewer.startForward()
    try:
        ended = wait_until(lambda: app.waitForRenders(1) and viewer.getCurrentFrame() == LAST, 120, step=lambda: None)
    finally:
        viewer.pause()
        NatronGuiTest.waitIdle(30)
    check(ended, "the playback did not end at frame %d: at frame %d" % (LAST, viewer.getCurrentFrame()))


# with less free RAM than the preference asks for, the node cache drops its images before each new one
ram_to_keep_free = natron.getSettings().getParam("unreachableRAMPercent")
saved_ram_to_keep_free = ram_to_keep_free.getValue()
ram_to_keep_free.setValue(0)
try:
    viewer.setCenter(160.5, 90.5)
    viewer.setZoom(0.6)
    wait_idle()
    check(abs(viewer.getZoom() - 0.6) < 1e-6, "the zoom is %g, not 0.6" % viewer.getZoom())
    before = renders()
    play()
    at_level0 = renders()
    print("playback at 60%%: Generator %d, Params %d renders" % (at_level0[0] - before[0], at_level0[1] - before[1]))
    check(at_level0[1] > before[1], "the playback rendered no Params node")

    viewer.setZoom(0.3)
    viewer.renderCurrentFrame(True)
    wait_idle()
    check(abs(viewer.getZoom() - 0.3) < 1e-6, "the zoom is %g, not 0.3" % viewer.getZoom())
    after_zoom = renders()
    print("zoom out to 30%%: Generator %d, Params %d renders" % (after_zoom[0] - at_level0[0], after_zoom[1] - at_level0[1]))
    play()
    after_play = renders()
    print("playback at 30%%: Generator %d, Params %d renders" % (after_play[0] - after_zoom[0], after_play[1] - after_zoom[1]))
    check(after_play == at_level0, "zooming out after playback rendered the graph: %r renders before, %r after"
          % (at_level0, after_play))
finally:
    ram_to_keep_free.setValue(saved_ram_to_keep_free)
