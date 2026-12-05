"""A node that renders with OpenGL, deleted during a render, crashes neither the render nor NatronRenderer at exit.

A frame that needs an OpenGL context reads its tree, then waits for a context (all are used by the other frames):
when the node was deleted meanwhile, its effect was gone when the frame set up its render arguments (a crash on the
render thread). Such a node gets none now. Needs a Shadertoy that renders with OpenGL (openfx-misc) and an OpenGL
renderer. (The effects whose last reference drops on an OpenGL render thread are destroyed before the plug-ins are
unloaded at exit: OpenGLRenderAtExit.* in the Tests binary, which can make that happen.)
"""

import os
import tempfile

import natronheadless

SHADERTOY = "net.sf.openfx.Shadertoy"
CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
GRADE = "net.sf.openfx.GradePlugin"
WRITE = "fr.inria.built-in.Write"
FRAMES = 40

state = {"destroyed": False}


def main(app):
    natronheadless.require_plugins(SHADERTOY, CHECKERBOARD, GRADE)
    gl = natronheadless.natron.getSettings().getParam("enableOpenGLRendering")
    if not gl.getIsVisible():
        # (hidden when no OpenGL renderer can render)
        raise natronheadless.Skipped("no OpenGL renderer")
    gl.set(0)  # Enabled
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
        if frame == FRAMES // 2 and not state["destroyed"]:
            state["destroyed"] = True
            # frames in flight, some waiting for the OpenGL context, have read it in their trees
            shadertoy.destroy(True)

    __main__.destroyGLNodeAfterFrame = after_frame
    write.getParam("afterFrameRender").set("destroyGLNodeAfterFrame")
    app.render(write, 1, FRAMES)
    natronheadless.check(state["destroyed"], "the Shadertoy node was not deleted during the render")
    # natron.quit() (run()) unloads the plug-ins: the deleted node's effect is destroyed before


natronheadless.run(main)
