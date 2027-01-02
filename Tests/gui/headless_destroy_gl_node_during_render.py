"""A node that renders with OpenGL, deleted during a render, crashes neither the render nor NatronRenderer at exit.

A frame that needs an OpenGL context reads its tree, then waits for a context (all are used by the other frames):
when the node was deleted meanwhile, its effect was gone when the frame set up its render arguments (a crash on the
render thread). Such a node gets none now. Needs a Shadertoy that renders with OpenGL (openfx-misc), the EXR writer
of the Write node (openfx-io's WriteOIIO) and an OpenGL renderer: skipped without them. (The effects whose last
reference drops on an OpenGL render thread are destroyed before the plug-ins are unloaded at exit:
OpenGLRenderAtExit.* in the Tests binary, which can make that happen.) The render runs on a Python thread, so that the
main thread can delete the node while it renders: a render callback can't (it runs on a render thread, where
Effect.destroy() raises, and Effect.destroyLater() waits for the main thread).
"""

import itertools
import os
import tempfile
import threading

import natronheadless

SHADERTOY = "net.sf.openfx.Shadertoy"
CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
GRADE = "net.sf.openfx.GradePlugin"
WRITE = "fr.inria.built-in.Write"
WRITER = "fr.inria.openfx.WriteOIIO"  # the writer of the .exr files of WRITE
FRAMES = 40

# set by afterFrameRender in the middle of the render, which then waits until the main thread has deleted the node
half_rendered = threading.Event()
deleted = threading.Event()
state = {"destroyed": False, "error": None}


def main(app):
    natronheadless.require_plugins(SHADERTOY, CHECKERBOARD, GRADE, WRITER)
    settings = natronheadless.natron.getSettings()
    # one parameter per OpenGL renderer, enabled if it can render
    params = (settings.getParam("openGLDevice%d" % i) for i in itertools.count())
    if not any(p.getIsEnabled() for p in itertools.takewhile(lambda p: p is not None, params)):
        raise natronheadless.Skipped("no OpenGL renderer")
    settings.getParam("enableGPURendering").set(0)  # Enabled
    app.getProjectParam("outputFormat").set("PC_Video 640x480")
    checker = app.createNode(CHECKERBOARD)
    shadertoy = app.createNode(SHADERTOY)
    shadertoy.connectInput(0, checker)
    grade = app.createNode(GRADE)
    grade.connectInput(0, shadertoy)
    out = tempfile.mkdtemp(prefix="destroy_gl_node.")
    write = app.createNode(WRITE)
    write.connectInput(0, grade)
    write.getParam("filename").set(os.path.join(out, "f_####.exr"))
    write.getParam("formatType").set(1)  # the project format

    import __main__

    def after_frame(frame, thisNode, app):
        del thisNode, app  # unused
        if frame == FRAMES // 2:
            half_rendered.set()
            # (destroy() doesn't wait for the render: the timeout is only a safety net)
            natronheadless.check(deleted.wait(60), "the main thread did not delete the node")

    def render():
        try:
            app.render(write, 1, FRAMES)
        except Exception as e:  # pylint: disable=broad-except
            state["error"] = e
        half_rendered.set()  # (if the render failed before)

    __main__.destroyGLNodeAfterFrame = after_frame
    write.getParam("afterFrameRender").set("destroyGLNodeAfterFrame")
    thread = threading.Thread(target=render)
    thread.start()
    natronheadless.check(half_rendered.wait(60), "the render did not reach frame %d" % (FRAMES // 2))
    if thread.is_alive():
        # frames in flight, some waiting for the OpenGL context, have read it in their trees
        shadertoy.destroy(True)
        state["destroyed"] = True
    deleted.set()
    thread.join(90)
    natronheadless.check(not thread.is_alive(), "the render did not end")
    natronheadless.check(state["error"] is None, "the render failed: %s" % state["error"])
    natronheadless.check(state["destroyed"], "the Shadertoy node was not deleted during the render")
    # natron.quit() (run()) unloads the plug-ins: the deleted node's effect is destroyed before


natronheadless.run(main)
