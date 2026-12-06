"""Effect.destroy() off the main thread raises; Effect.destroyLater() deletes the node on the main thread (#2495).

A render callback (afterFrameRender) runs on a render thread, while other threads may be rendering the node:
deleting the node there asserted in a Debug build and raced with the render in a Release build. destroy() now raises
RuntimeError off the main thread, as do the App functions that free the project's nodes. destroyLater() can be
called from any thread, also from a render callback of the node it deletes: no render of the node starts any more,
and the main thread deletes the node once it runs its events (here in App.waitForRenders(), since App.render()
blocks the main thread) and the callback that called destroyLater() has returned. A render on a Python thread lets
the main thread run its events while that callback runs, as in the GUI. A second destroyLater(), or destroy() while
the deletion is pending, does nothing, and a pending deletion of a node freed with its project does nothing either.
(The deletion that a project close skips is only reached when the close runs events, as when it waits for a save in
the GUI.)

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
FRAMES = 3

# What the callbacks saw, checked by the main thread (an exception in a callback fails the render)
seen = {"errors": [], "project_errors": [], "off_main": [], "pending": [], "used_after_wait": []}
# destroy_later_and_wait() and the main thread take turns
scheduled = threading.Event()
main_thread_checked = threading.Event()


def connect(node, input_number, input_node):
    """Connects input_node to the input input_number of node."""
    natronheadless.check(node.connectInput(input_number, input_node),
                         "%s: could not connect input %d" % (node.getScriptName(), input_number))


def make_graph(app, outdir, name):
    """A CheckerBoard, a Dot and a writer of the frames to outdir/name.####.pfm."""
    source = app.createNode(CHECKERBOARD)
    dot = app.createNode(DOT)
    connect(dot, 0, source)
    writer = app.createWriter(os.path.join(outdir, name + ".####.pfm"))
    natronheadless.check(writer is not None, "createWriter() failed")
    connect(writer, 0, dot)
    writer.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
    writer.getParam("formatType").set("project")
    return source, dot, writer


def wait_until_gone(app, names):
    """Runs the events of the main thread until no node of names is found (a few seconds at most)."""
    for _ in range(100):
        app.waitForRenders(0.1)
        time.sleep(0.05)  # waitForRenders() returns at once when nothing renders
        if all(app.getNode(name) is None for name in names):
            return
    raise AssertionError("not destroyed: %s" % [n for n in names if app.getNode(n) is not None])


def check_freed(app, effect, what):
    """effect is freed (a few seconds at most): its functions raise RuntimeError. A node that is still rendering is
    out of the project at once, and freed once its render has stopped."""
    for _ in range(100):
        try:
            effect.getScriptName()
        except RuntimeError:
            return
        app.waitForRenders(0.1)
        time.sleep(0.05)  # waitForRenders() returns at once when nothing renders
    raise AssertionError(what + " was not freed")


def destroy_in_callback(frame, thisNode, app):
    """afterFrameRender: destroy() of the writer and of its input, on a render thread, raises."""
    del frame  # unused
    seen["off_main"].append(threading.current_thread() is not threading.main_thread())
    for node in (thisNode, app.getNode("DestroyDot")):
        try:
            node.destroy()
        except RuntimeError as e:
            seen["errors"].append(str(e))
    # the project functions, which free all the nodes, raise there too
    for function in (app.resetProject, app.closeProject, app.newProject, lambda: app.loadProject("none.ntp")):
        try:
            function()
        except RuntimeError as e:
            seen["project_errors"].append(str(e))


def destroy_later_in_callback(frame, thisNode, app):
    """afterFrameRender: the writer deletes itself and its input with destroyLater(), from its own render."""
    seen["off_main"].append(threading.current_thread() is not threading.main_thread())
    if frame != 1:
        return
    dot = app.getNode("LaterDot")
    for node in (dot, thisNode):
        node.destroyLater(False)
        node.destroyLater(False)  # pending: does nothing
        node.destroy()  # pending: does nothing, and doesn't raise
        # the node is still there until the main thread deletes it: the callback can use it
        seen["pending"].append(node.getScriptName())


def destroy_later_and_wait(frame, thisNode, app):
    """afterFrameRender: schedules the deletion of the input, then lets the main thread run its events before it
    returns: the input must still be there, and usable, until then."""
    del thisNode  # unused
    if frame != 1:
        return
    dot = app.getNode("WaitDot")
    dot.destroyLater()
    scheduled.set()
    natronheadless.check(main_thread_checked.wait(60), "the main thread did not check the node")
    # deleted under this callback, the node would raise here
    seen["used_after_wait"].append(dot.getScriptName())


def destroy_later_at_close(frame, thisNode, app):
    """afterFrameRender: the deletion of the input is still pending when the project closes."""
    del frame, thisNode  # unused
    app.getNode("ClosedDot").destroyLater()


def main(app):
    natronheadless.require_plugins(CHECKERBOARD, WRITER)
    app.addFormat("destroyLater 32x32 1")
    app.getProjectParam("outputFormat").set("destroyLater")
    import __main__

    __main__.destroyInCallback = destroy_in_callback
    __main__.destroyLaterInCallback = destroy_later_in_callback
    __main__.destroyLaterAndWait = destroy_later_and_wait
    __main__.destroyLaterAtClose = destroy_later_at_close
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        # destroy() in a render callback raises, and the render goes on with the nodes
        _, dot, writer = make_graph(app, outdir, "destroy")
        natronheadless.check(dot.setScriptName("DestroyDot"))
        writer.getParam("afterFrameRender").set("destroyInCallback")
        app.render(writer, 1, FRAMES)
        natronheadless.check_rendered(os.path.join(outdir, "destroy.%04d.pfm" % FRAMES))
        natronheadless.check(seen["off_main"] and all(seen["off_main"]),
                             "afterFrameRender did not run on a render thread: %s" % seen["off_main"])
        natronheadless.check(len(seen["errors"]) == 2 * FRAMES, seen["errors"])
        natronheadless.check(all("main thread" in e and "destroyLater" in e for e in seen["errors"]), seen["errors"])
        natronheadless.check(len(seen["project_errors"]) == 4 * FRAMES, seen["project_errors"])
        natronheadless.check(all("main thread" in e for e in seen["project_errors"]), seen["project_errors"])
        app.waitForRenders(0.1)
        natronheadless.check(app.getNode("DestroyDot") is not None, "destroy() off the main thread deleted the node")
        natronheadless.check(writer.getInput(0) == dot)

        # destroyLater() in a render callback of the writer itself, and of its input: the render ends, then the main
        # thread deletes both
        source, dot, writer = make_graph(app, outdir, "later")
        natronheadless.check(dot.setScriptName("LaterDot"))
        natronheadless.check(writer.setScriptName("LaterWriter"))
        writer.getParam("afterFrameRender").set("destroyLaterInCallback")
        seen["off_main"] = []
        app.render(writer, 1, FRAMES)
        natronheadless.check(len(seen["off_main"]) == FRAMES and all(seen["off_main"]), seen["off_main"])
        natronheadless.check(seen["pending"] == ["LaterDot", "LaterWriter"], seen["pending"])
        wait_until_gone(app, ["LaterDot", "LaterWriter"])
        check_freed(app, dot, "LaterDot")
        check_freed(app, writer, "LaterWriter")
        natronheadless.check(not source.getOutputs(), "the CheckerBoard is still connected")

        # destroyLater() in a render callback of the writer, while the main thread runs its events (the render runs on
        # a Python thread): the input is not deleted before the callback returns
        _, dot, writer = make_graph(app, outdir, "wait")
        natronheadless.check(dot.setScriptName("WaitDot"))
        writer.getParam("afterFrameRender").set("destroyLaterAndWait")
        thread = threading.Thread(target=lambda: app.render(writer, 1, 1))
        thread.start()
        natronheadless.check(scheduled.wait(60), "the callback did not run")
        for _ in range(10):  # the queued deletion runs, and waits for the callback
            app.waitForRenders(0.05)
            time.sleep(0.02)
        present = app.getNode("WaitDot") is not None
        main_thread_checked.set()
        thread.join(60)
        natronheadless.check(not thread.is_alive(), "the render did not end")
        natronheadless.check(present, "the node was deleted while the callback that called destroyLater() ran")
        natronheadless.check(seen["used_after_wait"] == ["WaitDot"], seen["used_after_wait"])
        wait_until_gone(app, ["WaitDot"])
        check_freed(app, dot, "WaitDot")

        # destroyLater() from a Python thread: until the main thread deletes the node, it can't be rendered
        _, dot, writer = make_graph(app, outdir, "thread")
        name = writer.getScriptName()
        thread = threading.Thread(target=writer.destroyLater)
        thread.start()
        thread.join()
        try:
            app.render(writer, 1, 1)
        except RuntimeError as e:
            natronheadless.check("being destroyed" in str(e), str(e))
        else:
            raise AssertionError("a node about to be destroyed was rendered")
        writer.destroy()  # pending: does nothing
        natronheadless.check(app.getNode(name) is not None, "destroy() did the pending deletion")
        wait_until_gone(app, [name])
        check_freed(app, writer, name)
        natronheadless.check(not dot.getOutputs(), "the Dot is still connected to the destroyed writer")

        # destroyLater() on the main thread is destroy(): the node is gone at once
        main_dot = app.createNode(DOT)
        name = main_dot.getScriptName()
        main_dot.destroyLater()
        natronheadless.check(app.getNode(name) is None, "destroyLater() on the main thread did not destroy the node")

        # a deletion still pending when the project is reset: the node is freed with the project, and the queued
        # deletion does nothing once the main thread runs it
        _, dot, writer = make_graph(app, outdir, "close")
        natronheadless.check(dot.setScriptName("ClosedDot"))
        writer.getParam("afterFrameRender").set("destroyLaterAtClose")
        app.render(writer, 1, 1)
        natronheadless.check(app.resetProject(), "resetProject() failed")
        app.waitForRenders(0.5)
        check_freed(app, dot, "ClosedDot")


natronheadless.run(main)
