"""A parameter set during a command-line render doesn't abort it (#2480).

A Constant is rendered to a sequence with app.render(). The afterFrameRender callback of the Write sets the color of
the Constant after a frame in the middle: the render aborted, wrote at most one more frame, and NatronRenderer exited
with status 1. Now every frame is written: those rendered before the change have the old color, and those that start
after it have the new one. The frames that render while the color changes may have either.

The last frames wait for the change, in the beforeFrameRender callback, so that they start after it. In background
mode the value is set at once, but the hash of the node is updated on the main thread, a few milliseconds later: until
then, an image cached under the old hash could be reused. The Constant is made frame varying (its bottomLeft, which a
project extent ignores, is animated), so that its images are cached per frame: a frame that starts after the change
finds no image under either hash and renders the new color, without depending on the speed of the main thread.
afterRender's result is read after app.render() returns, which comes after the afterRender callback.

Skipped when openfx-misc's Constant or openfx-io's WriteOIIO are not installed, or without OCIO.
"""
import os
import tempfile
import threading

import __main__
import natronheadless

PLUGINS = ("net.sf.openfx.ConstantPlugin", "fr.inria.openfx.WriteOIIO")
LAST = 100
CHANGE = 50  # the frame after which the color is set
WAIT = 80  # the frames from this one on start after the change
OLD = (.25, .25, .25)
NEW = (.75, .75, .75)
state = {"constant": None, "calls": 0, "aborted": [], "changed": threading.Event(), "late": []}


def before_frame(frame, thisNode, app):
    del thisNode, app  # unused
    if frame >= WAIT and not state["changed"].wait(30):
        state["late"].append(frame)


def after_frame(frame, thisNode, app):
    del thisNode, app  # unused
    if frame == CHANGE:
        state["calls"] += 1
        state["constant"].getParam("color").set(*NEW, 1.)
        state["changed"].set()


def after_render(aborted, thisNode, app):
    del thisNode, app  # unused
    state["aborted"].append(aborted)


def main(app):
    natronheadless.require_plugins(*PLUGINS)
    app.addFormat("paramChange 32x32 1")
    app.getProjectParam("outputFormat").set("paramChange")
    __main__.natronTestBeforeFrame = before_frame
    __main__.natronTestAfterFrame = after_frame
    __main__.natronTestAfterRender = after_render
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        constant = app.createNode("net.sf.openfx.ConstantPlugin")
        natronheadless.check(constant is not None, "createNode(Constant) failed")
        constant.getParam("extent").set("project")
        constant.getParam("color").set(*OLD, 1.)
        bottom_left = constant.getParam("bottomLeft")
        natronheadless.check(bottom_left is not None, "the Constant has no bottomLeft parameter")
        bottom_left.setValueAtTime(0., 1, 0)
        bottom_left.setValueAtTime(1., LAST, 0)
        state["constant"] = constant
        writer = app.createWriter(os.path.join(outdir, "value_###.pfm"))
        natronheadless.check(writer is not None, "createWriter() failed")
        writer.connectInput(0, constant)
        writer.getParam("outputComponents").set("RGB")
        writer.getParam("formatType").set("project")
        writer.getParam("beforeFrameRender").set("natronTestBeforeFrame")
        writer.getParam("afterFrameRender").set("natronTestAfterFrame")
        writer.getParam("afterRender").set("natronTestAfterRender")
        paths = [os.path.join(outdir, "value_%03d.pfm" % frame) for frame in range(1, LAST + 1)]
        app.render(writer, 1, LAST)
        natronheadless.check_rendered(paths[0])  # skips without OCIO, where the writer writes nothing
        natronheadless.check(state["calls"] == 1, "the callback of frame %d ran %d times" % (CHANGE, state["calls"]))
        natronheadless.check(not state["late"], "no change before the frames %r" % state["late"])
        missing = [i + 1 for i, path in enumerate(paths) if not os.path.isfile(path)]
        natronheadless.check(not missing, "the parameter change aborted the render: no frames %r" % missing)
        natronheadless.check(state["aborted"] == [False], "afterRender: aborted %r" % state["aborted"])
        colors = [natronheadless.read_pfm_pixels(path)[0] for path in paths]
        old = [natronheadless.near(c, OLD) for c in colors]
        new = [natronheadless.near(c, NEW) for c in colors]
        natronheadless.check(all(o or n for o, n in zip(old, new)), "neither color: %r" % colors)
        # frame CHANGE is written before its afterFrameRender sets the color (an earlier frame may still be rendering)
        natronheadless.check(old[CHANGE - 1], "frame %d: %r, expected %r" % (CHANGE, colors[CHANGE - 1], OLD))
        natronheadless.check(all(new[WAIT - 1:]), "old color from the frame %d on: %r" % (WAIT, colors[WAIT - 1:]))


natronheadless.run(main)
