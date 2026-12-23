"""A parameter set during a command-line render doesn't abort it (#2480).

A Constant is rendered to a sequence with app.render(). The afterFrameRender callback of the Write sets the color of
the Constant after a frame in the middle: the render aborted, wrote at most one more frame, and NatronRenderer exited
with status 1. Now every frame is written: those rendered before the change have the old color, and those that start
after it have the new one. The frames that render while the color changes may have either.

The last frames wait for the change, in the beforeFrameRender callback, so that they start after it.

Skipped when openfx-misc's Constant or openfx-io's WriteOIIO are not installed, or without OCIO.
"""
import os
import tempfile
import threading
import time

import __main__
import natronheadless

PLUGINS = ("net.sf.openfx.ConstantPlugin", "fr.inria.openfx.WriteOIIO")
LAST = 100
CHANGE = 50  # the frame after which the color is set
WAIT = 80  # the frames from this one on start after the change
OLD = (.25, .25, .25)
NEW = (.75, .75, .75)
state = {"constant": None, "calls": 0, "aborted": [], "changed": threading.Event()}


def before_frame(frame, thisNode, app):
    del thisNode, app  # unused
    if frame >= WAIT:
        state["changed"].wait(30)
        time.sleep(.2)  # the main thread handles the change meanwhile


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
        constant.getParam("extent").set("project")
        constant.getParam("color").set(*OLD, 1.)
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
        natronheadless.check_rendered(paths[0])
        natronheadless.check(state["calls"] == 1, "the callback ran %d times" % state["calls"])
        missing = [i + 1 for i, path in enumerate(paths) if not os.path.isfile(path)]
        natronheadless.check(not missing, "the parameter change aborted the render: no frames %r" % missing)
        natronheadless.check(state["aborted"] == [False], "afterRender: aborted %r" % state["aborted"])
        colors = [natronheadless.read_pfm_pixels(path)[0] for path in paths]
        old = [natronheadless.near(c, OLD) for c in colors]
        new = [natronheadless.near(c, NEW) for c in colors]
        natronheadless.check(all(o or n for o, n in zip(old, new)), "neither color: %r" % colors)
        natronheadless.check(old[0], "frame 1: %r, expected %r" % (colors[0], OLD))
        natronheadless.check(all(new[WAIT - 1:]), "old color from the frame %d on: %r" % (WAIT, colors[WAIT - 1:]))


natronheadless.run(main)
