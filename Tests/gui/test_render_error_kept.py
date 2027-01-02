# The error of a failed render to disk stays on the node that failed (its preview cleared it, at once or at the next
# move of the timeline, so that nothing said any more why the files are missing), until something may have fixed it: a
# change of a parameter or of a connection of the node, or the next render to disk. Checked for:
# - the error that the plug-in sets (a Read node whose file is missing), the one that Natron sets for a plug-in that
#   sets none, the same after the preview, a warning or an action of the plug-in had set a message, and the one of the
#   start of the render of a movie;
# - the region of definition of another missing frame, asked outside of a render (as the tooltips and the overlays do),
#   which set its own error;
# - a change that reaches the node through an expression clears the error, a move of the timeline doesn't;
# - the plug-in's own message, set and cleared when it is told of a change of a parameter that doesn't evaluate;
# - a hidden node of a group, whose error the group has too.
# The error of a preview or of a viewer still goes with the next render that they make, and a warning of a render to
# disk isn't kept: it would hide the error of a preview.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

import natronrunner

require_ocio()
require_plugin("fr.inria.openfx.ReadPNG", "fr.inria.openfx.WritePNG", "fr.inria.openfx.WriteFFmpeg", GENERATOR)


def message(node):
    return NatronGuiTest.persistentMessage(node.getScriptName())


def check_message(node, expected, what):
    wait_idle()
    check(message(node) == expected, "%s: the message is %r, not %r" % (what, message(node), expected))


def seek(frame):
    """Moves the timeline, which renders the previews again."""
    app.getViewer("Viewer1").seek(frame)
    wait_idle()


def create_write(source, name):
    write = app.createNode("fr.inria.built-in.Write")
    write.connectInput(0, source)
    write.getParam("filename").set(os.path.join(outDir, name))
    wait_idle()
    return write


def render(write, frame):
    app.render(write, frame, frame)
    check(app.waitForRenders(60), "the render of frame %d did not finish in 60 s" % frame)
    wait_idle()


def fail(write, node, frame):
    """A render to disk of a frame that fails. Returns the error of the node."""
    render(write, frame)
    check(message(node), "the failed render of frame %d set no error on %s" % (frame, node.getScriptName()))
    return message(node)


def set_at(node, name, frame):
    """A boolean parameter that is true at this frame only (it can't have keyframes)."""
    check(node.getParam(name).setExpression("frame == %d" % frame, False), "setExpression() failed")
    wait_idle()


def check_read(read):
    write = create_write(read, "read.###.png")
    # the error of a preview goes with the next preview
    seek(11)
    check(message(read), "the preview of the missing frame set no error")
    seek(12)
    check_message(read, "", "after the preview of another frame")

    error = fail(write, read, 11)
    for frame in (13, 11, 12):
        seek(frame)
        check_message(read, error, "the error of the render, after the preview of frame %d" % frame)
    read.getRegionOfDefinition(14, 0)  # a missing frame too
    check_message(read, error, "the error of the render, after the region of definition of frame 14")

    # each of these clears it
    read.getParam("timeOffset").set(-1)  # the preview shows frame 13
    check_message(read, "", "after a change of the node")
    read.getParam("timeOffset").set(0)
    fail(write, read, 11)
    render(write, 12)
    check_message(read, "", "after a render that succeeds")


def check_natron_error():
    """A plug-in that fails without a message: Natron sets the error, unless the node has a message."""
    node = app.createNode(GENERATOR)
    node.getParam("enablePreview").set(True)
    set_at(node, "failRender", 22)
    write = create_write(node, "generator.###.png")
    seek(22)
    error = message(node)
    check(error, "the preview that fails set no error")
    check(fail(write, node, 22) == error, "the error of the render is not that of the preview")
    seek(21)
    check_message(node, error, "the error of the render, after that of the preview and another preview")

    # a change that reaches the node through an expression (the move of the timeline above reached it that way too)
    control = app.createNode(DOT)
    control.setScriptName("Control")
    opaque = control.createBooleanParam("opaque", "Opaque")
    check(node.getParam("opaque").setExpression("Control.opaque.get()", False), "setExpression() failed")
    wait_idle()
    fail(write, node, 22)
    opaque.set(True)
    check_message(node, "", "after a change that an expression follows")
    fail(write, node, 22)
    seek(20)

    # the plug-in's own message
    node.getParam("message").set(True)
    check_message(node, "the message of an action", "the message that the plug-in sets")
    node.getParam("message").set(False)
    check_message(node, "", "the message that the plug-in clears")
    node.getParam("message").set(True)
    seek(20)
    check(fail(write, node, 22) == error, "the preview of frame 20 didn't clear the message of the plug-in")
    node.getParam("message").set(False)
    check_message(node, "", "the error of the render, which the plug-in clears in its action")

    # a warning
    set_at(node, "warn", 32)
    set_at(node, "failRender", 34)
    render(write, 32)
    check_message(node, "the warning of a render", "the warning of a render that succeeds")
    seek(34)
    check_message(node, error, "the error of a preview, after that warning")
    seek(35)
    check_message(node, "", "after the next preview")

    # a warning, or a message of an action, doesn't say why a later render fails
    set_at(node, "warn", 33)  # (frame 32 is in the cache)
    render(write, 33)
    check_message(node, "the warning of a render", "the warning of another render")
    check(fail(write, node, 34) == error, "the warning of a render hides the error of the next one")
    node.getParam("message").set(True)
    check(fail(write, node, 34) == error, "the message of an action hides the error of a render")


def check_hidden_node():
    group = app.createNode("fr.inria.built-in.Group")
    hidden = app.createNode(GENERATOR, -1, group,
                            {"CreateNodeArgsPropOutOfProject": NatronEngine.BoolNodeCreationProperty(True)})
    output = group.getNode("Output1")
    output.disconnectInput(0)  # the Input node of the group
    check(output.connectInput(0, hidden), "connectInput() failed")
    set_at(hidden, "failRender", 42)
    write = create_write(group, "group.###.png")
    error = fail(write, group, 42)
    seek(41)
    check_message(group, error, "the error of the hidden node on its group")
    render(write, 41)
    check_message(group, "", "the group, after a render that succeeds")


def check_write(source):
    """The errors of a Write node that can't write its file (its folder is a file), which the preview of its input never
    clears: that of a frame, and that of the start of a movie."""
    for name in ("image.###.png", "movie.mov"):
        write = create_write(source, os.path.join("partial.012.png", name))
        fail(write, write, 12)
        write.disconnectInput(0)
        check_message(write, "", "%s, after a change of a connection" % name)


outDir = tempfile.mkdtemp(prefix="natron-render-error-kept-")
try:
    for image in (12, 13, 15):
        natronrunner.write_png(os.path.join(outDir, "partial.%03d.png" % image), 8, 8)
    partial = app.createNode("fr.inria.built-in.Read")
    partial.getParam("filename").set(os.path.join(outDir, "partial.###.png"))
    partial.getParam("firstFrame").set(11)  # a frame that has no file
    partial.getParam("enablePreview").set(True)
    wait_idle()
    check_read(partial)
    check_natron_error()
    check_hidden_node()
    seek(12)
    check_write(app.createNode(GENERATOR))
finally:
    shutil.rmtree(outDir, ignore_errors=True)
