# A parameter value set by the afterFrameRender callback of a Write node while it renders in the Natron process
# (app.render(), "Render in a separate process" off) doesn't abort the render (#2480): every frame is written, once,
# each frame reads the old value or the new one, and the parameter ends with the new value. In the Natron application
# a value set while the nodes render reaches them once none of their frames is rendering (the dequeue, posted to the
# main thread): rendering one frame at a time (nParallelRenders 1), the frames up to the change read the old value,
# the value comes during one of the next frames and stays (the last frame reads it); rendering several at a time, the
# frames overlap, and it may come only after the render: no order is checked then.
# A file name that the callback sets on the Write node itself is set when its render ends: every frame is written to
# the old file name, and the Write node has the new one once the render has ended (one frame at a time).
# Tests/gui/run_renderer_value_change_test.py tests the blocking renders of NatronRenderer, which read the new value
# from the next frames in both cases.
import os
import shutil
import tempfile

from natrontest import *

import natronheadless

require_ocio()
require_plugin("net.sf.openfx.ConstantPlugin")

FIRST, LAST, CHANGE_AFTER = 1, 24, 8
OLD, NEW = 0.25, 0.75
calls = []


def afterFrame(frame, thisNode, app):
    calls.append(int(frame))
    if int(frame) == CHANGE_AFTER:
        app.ValueChangeConstant.getParam("color").setValue(NEW, 0)


def afterFrameFileName(frame, thisNode, app):
    calls.append(int(frame))
    if int(frame) == CHANGE_AFTER:
        app.ValueChangeWrite.getParam("filename").set(os.path.join(os.path.dirname(thisNode.getParam("filename").get()),
                                                                   "other_###.pfm"))


import __main__
__main__.renderValueChangeAfterFrame = afterFrame
__main__.renderValueChangeAfterFrameFileName = afterFrameFileName


def render(parallelRenders, outDir):
    """Renders the frames with parallelRenders frames at a time and checks them."""
    del calls[:]
    natron.getSettings().getParam("nParallelRenders").set(parallelRenders)
    constant = app.createNode("net.sf.openfx.ConstantPlugin")
    constant.setScriptName("ValueChangeConstant")
    for dim, value in enumerate((OLD, 0.5, 0.5, 1.0)):
        constant.getParam("color").setValue(value, dim)
    write = app.createWriter(os.path.join(outDir, "frame_###.pfm"))
    check(write is not None, "no writer of PFM files (openfx-io)")
    write.connectInput(0, constant)
    write.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
    write.getParam("afterFrameRender").set("renderValueChangeAfterFrame")
    wait_idle()

    app.render(write, FIRST, LAST)
    check(app.waitForRenders(120), "the render did not finish in 120 s")
    wait_idle()
    what = "%d parallel renders: " % parallelRenders
    check(sorted(calls) == list(range(FIRST, LAST + 1)), what + "afterFrameRender frames %r" % sorted(calls))
    reds = {}
    for frame in range(FIRST, LAST + 1):
        path = os.path.join(outDir, "frame_%03d.pfm" % frame)
        check(os.path.isfile(path), what + "frame %d was not written: %r" % (frame, sorted(os.listdir(outDir))))
        reds[frame] = natronheadless.read_pfm_pixels(path)[0][0]
    for frame, red in reds.items():
        check(abs(red - OLD) < 1e-4 or abs(red - NEW) < 1e-4, what + "frame %d: red %g" % (frame, red))
    if parallelRenders == 1:
        check(all(abs(reds[f] - OLD) < 1e-4 for f in range(FIRST, CHANGE_AFTER + 1)),
              what + "the frames up to the change read the old value: %r" % reds)
        firstNew = [f for f in range(FIRST, LAST + 1) if abs(reds[f] - NEW) < 1e-4]
        check(bool(firstNew) and all(abs(reds[f] - NEW) < 1e-4 for f in range(firstNew[0], LAST + 1)),
              what + "the new value, once read, stays, to the last frame: %r" % reds)
    check(abs(constant.getParam("color").getValue(0) - NEW) < 1e-6, what + "the value set by the callback")
    write.destroy()
    constant.destroy()
    wait_idle()


def renderFileName(outDir):
    """Renders the frames one at a time while the callback sets the file name of the Write node, and checks them."""
    del calls[:]
    natron.getSettings().getParam("nParallelRenders").set(1)
    constant = app.createNode("net.sf.openfx.ConstantPlugin")
    write = app.createWriter(os.path.join(outDir, "frame_###.pfm"))
    check(write is not None, "no writer of PFM files (openfx-io)")
    write.setScriptName("ValueChangeWrite")
    write.connectInput(0, constant)
    write.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
    write.getParam("afterFrameRender").set("renderValueChangeAfterFrameFileName")
    wait_idle()

    app.render(write, FIRST, LAST)
    check(app.waitForRenders(120), "the render did not finish in 120 s")
    wait_idle()
    what = "file name set during the render: "
    check(sorted(calls) == list(range(FIRST, LAST + 1)), what + "afterFrameRender frames %r" % sorted(calls))
    names = sorted(os.listdir(outDir))
    check(names == ["frame_%03d.pfm" % f for f in range(FIRST, LAST + 1)],
          what + "every frame is written to the old file name, and only there: %r" % names)
    check(write.getParam("filename").get() == os.path.join(outDir, "other_###.pfm"),
          what + "the Write node has the new file name after the render: %r" % write.getParam("filename").get())
    write.destroy()
    constant.destroy()
    wait_idle()


settings = natron.getSettings()
saved = dict((name, settings.getParam(name).get()) for name in ("renderNewProcess", "nParallelRenders"))
settings.getParam("renderNewProcess").set(False)
try:
    for parallelRenders in (1, 2):
        outDir = tempfile.mkdtemp(prefix="natron-render-value-change-")
        try:
            render(parallelRenders, outDir)
        finally:
            shutil.rmtree(outDir, ignore_errors=True)
    outDir = tempfile.mkdtemp(prefix="natron-render-value-change-")
    try:
        renderFileName(outDir)
    finally:
        shutil.rmtree(outDir, ignore_errors=True)
finally:
    for name, value in saved.items():
        settings.getParam(name).set(value)
