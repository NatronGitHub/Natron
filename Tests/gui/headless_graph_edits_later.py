"""The *Later() graph edits queue an edit to the main thread, from any thread, e.g. from a render callback (#2515).

connectInputLater(), disconnectInputLater(), setScriptNameLater() and setLabelLater() return at once off the main
thread; the main thread makes the edits once it runs its events and the callback that called them has returned, in
the order of the calls, as destroyLater() deletes a node. An edit that fails then prints its error and the next ones
are still made. On the main thread, outside a render callback, they make the edit at once and raise its errors,
unless edits queued before still wait. They raise RuntimeError at once on a destroyed node or input. The render runs
on a Python thread, so that the main thread runs its events while the callback runs, as in the GUI.

Skipped without openfx-misc's CheckerBoard and openfx-io's WriteOIIO, or without OCIO.
"""
import os
import tempfile
import threading
import time

import natronheadless

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
WRITER = "fr.inria.openfx.WriteOIIO"
DOT = "fr.inria.built-in.Dot"

seen = {"in_callback": []}
# the callback and the main thread take turns
queued = threading.Event()
main_thread_checked = threading.Event()


def edit_later_in_callback(frame, thisNode, app):
    """afterFrameRender: queues the edits, then lets the main thread run its events before it returns."""
    del thisNode  # unused
    if frame != 1:
        return
    first = app.getNode("FirstSource")
    second = app.getNode("SecondSource")
    dot = app.getNode("LaterDot")
    other = app.getNode("LaterOther")
    dot.disconnectInputLater(0)
    dot.connectInputLater(0, second)  # after the disconnection: as connectInput(), it refuses an input in use
    other.disconnectInputLater(0)
    dot.setScriptNameLater("Intermediate")
    dot.setScriptNameLater("Renamed")  # in the order of the calls: the last name wins
    dot.connectInputLater(5, first)  # a Dot has one input: fails on the main thread, the next edit is still made
    dot.setLabelLater("Relabelled")
    queued.set()
    natronheadless.check(main_thread_checked.wait(60), "the main thread did not check the node")
    # nothing was made yet
    seen["in_callback"] = [dot.getScriptName(), dot.getInput(0).getScriptName(), other.getInput(0) is not None]


def main(app):
    natronheadless.require_plugins(CHECKERBOARD, WRITER)
    app.addFormat("graphEditsLater 32x32 1")
    app.getProjectParam("outputFormat").set("graphEditsLater")
    first = app.createNode(CHECKERBOARD)
    natronheadless.check(first.setScriptName("FirstSource"))
    second = app.createNode(CHECKERBOARD)
    natronheadless.check(second.setScriptName("SecondSource"))
    dot = app.createNode(DOT)
    natronheadless.check(dot.setScriptName("LaterDot"))
    natronheadless.check(dot.connectInput(0, first))
    other = app.createNode(DOT)
    natronheadless.check(other.setScriptName("LaterOther"))
    natronheadless.check(other.connectInput(0, first))
    import __main__

    __main__.editLaterInCallback = edit_later_in_callback
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        writer = app.createWriter(os.path.join(outdir, "later.####.pfm"))
        natronheadless.check(writer is not None, "createWriter() failed")
        natronheadless.check(writer.connectInput(0, dot))
        writer.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
        writer.getParam("formatType").set("project")
        writer.getParam("afterFrameRender").set("editLaterInCallback")
        thread = threading.Thread(target=lambda: app.render(writer, 1, 1))
        thread.start()
        natronheadless.check(queued.wait(60), "the callback did not run")
        for _ in range(10):  # the queued edits wait for the callback
            app.waitForRenders(0.05)
            time.sleep(0.02)
        unchanged = app.getNode("LaterDot") is not None and dot.getInput(0) == first
        # on the main thread, while edits wait in the queue: queued after them, in the order of the calls
        dot.setLabelLater("FromMainThread")
        label_while_queued = dot.getLabel()
        main_thread_checked.set()
        thread.join(60)
        natronheadless.check(not thread.is_alive(), "the render did not end")
        natronheadless.check(unchanged, "an edit was made while the callback that queued it ran")
        natronheadless.check(label_while_queued != "FromMainThread", "made before the edits queued earlier")
        natronheadless.check(seen["in_callback"] == ["LaterDot", "FirstSource", True], seen["in_callback"])
        for _ in range(100):
            app.waitForRenders(0.1)
            time.sleep(0.02)  # waitForRenders() returns at once when nothing renders
            if dot.getLabel() == "FromMainThread":
                break
        natronheadless.check(dot.getScriptName() == "Renamed", dot.getScriptName())
        natronheadless.check(app.getNode("LaterDot") is None and app.getNode("Intermediate") is None)
        natronheadless.check(dot.getInput(0) == second, dot.getInput(0).getScriptName())
        natronheadless.check(other.getInput(0) is None, "disconnectInputLater() did nothing")
        natronheadless.check(dot.getLabel() == "FromMainThread", dot.getLabel())

    # on the main thread, outside a render callback: at once
    dot.setScriptNameLater("Direct")
    natronheadless.check(dot.getScriptName() == "Direct", dot.getScriptName())
    dot.disconnectInputLater(0)
    natronheadless.check(dot.getInput(0) is None)
    dot.connectInputLater(0, first)
    natronheadless.check(dot.getInput(0) == first)
    dot.setLabelLater("DirectLabel")
    natronheadless.check(dot.getLabel() == "DirectLabel", dot.getLabel())
    # an edit made at once raises its error, also one that connectInput() or setScriptName() reports by returning
    # False: an input that the node doesn't have, a name that another node has
    for call, error in (
        (lambda: dot.connectInputLater(5, first), "could not connect input 5"),
        (lambda: dot.setScriptNameLater(first.getScriptName()), "could not rename the node"),
    ):
        try:
            call()
        except RuntimeError as e:
            natronheadless.check(error in str(e), str(e))
        else:
            natronheadless.check(False, "a failed *Later() edit made at once did not raise: " + error)
    natronheadless.check(dot.getInput(0) == first and dot.getScriptName() == "Direct", dot.getScriptName())

    # a destroyed node, or input, raises at the call
    gone = app.createNode(DOT)
    gone.destroy()
    for call in (
        lambda: gone.setLabelLater("Gone"),
        lambda: gone.setScriptNameLater("Gone"),
        lambda: gone.disconnectInputLater(0),
        lambda: gone.connectInputLater(0, first),
        lambda: dot.connectInputLater(0, gone),
    ):
        try:
            call()
        except RuntimeError:
            pass
        else:
            natronheadless.check(False, "a *Later() call on a destroyed node did not raise")


natronheadless.run(main)
