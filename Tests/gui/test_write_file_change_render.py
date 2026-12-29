# The settings of a render to disk stay as it started (#2480): a value set on the Write node meanwhile is held, and set
# when the render ends. app.render() doesn't block in the GUI, so a script may set the file of the Write node on the
# main thread while the render runs. The Write node was told of that file at once, and for a file of another format
# replaced its encoder during the render: the next frames went to the new encoder, and the old one was destroyed under
# the render, which then read its deleted parameters and crashed. The new file, and its encoder, now come when the
# render ends. The test writer (the newest WritePFM, Tests/OfxTestPlugin/NatronTestPluginVersions.cpp) holds its first
# frame until the file is set, then reads its parameter 500 ms later, in its render.
import os
import shutil
import tempfile

from natrontest import *

PLUGIN = "fr.inria.openfx.WritePFM"  # the test writer, for its "natrontestversion" files
FIRST, LAST = 1, 3

require_plugin(GENERATOR)  # fails, rather than skips, if the test bundle is missing
require_plugin(PLUGIN)
require_plugin("fr.inria.openfx.WritePNG")


def counter(name):
    return test_plugin_counter("VersionWriter." + name)


def encoderOf(path):
    """The encoder that a Write node takes for the file path outside a render."""
    probe = app.createNode("fr.inria.built-in.Write")
    probe.getParam("filename").set(path)
    encoder = probe.getParam("encodingPluginID").get()
    probe.destroy()
    wait_idle()
    return encoder


tmp = tempfile.mkdtemp(prefix="natron-write-file-change-")
try:
    new_file = os.path.join(tmp, "out_###.png")
    new_encoder = encoderOf(new_file)
    check(new_encoder not in ("", PLUGIN), "the encoder of the new file: %r" % new_encoder)
    source = app.createNode(GENERATOR)
    write = app.createNode("fr.inria.built-in.Write")
    write.connectInput(0, source)
    write.getParam("filename").set(os.path.join(tmp, "out_###.natrontestversion"))
    wait_idle()
    check(write.getParam("encodingPluginID").get() == PLUGIN,
          "the encoder of the Write node: %r" % write.getParam("encodingPluginID").get())
    for name in ["started", "go", "read", "readFailed"] + ["frame%d" % f for f in range(FIRST, LAST + 1)]:
        set_test_plugin_counter("VersionWriter." + name, 0)
    destroyed = counter("destroyed")
    set_test_plugin_counter("VersionWriter.wait", 1)
    try:
        app.render(write, FIRST, LAST)  # returns at once in the GUI
        check(wait_until(lambda: counter("started"), 30), "no render of the encoder")
        # the render reads its parameter 500 ms after this
        set_test_plugin_counter("VersionWriter.go", 1)
        write.getParam("filename").set(new_file)
        set_test_plugin_counter("VersionWriter.wait", 0)
        # the render is still in its first frame
        check(write.getParam("encodingPluginID").get() == PLUGIN,
              "the encoder was replaced during the render: %r" % write.getParam("encodingPluginID").get())
        check(counter("destroyed") == destroyed, "the encoder was destroyed during the render")
        check(app.waitForRenders(60), "the render did not finish in 60 s")
        wait_idle()
    finally:
        set_test_plugin_counter("VersionWriter.wait", 0)
    check(counter("read") > 0 and counter("readFailed") == 0, "the render read a deleted parameter of its encoder")
    frames = [counter("frame%d" % f) for f in range(FIRST, LAST + 1)]
    check(all(n >= 1 for n in frames), "the old encoder rendered frames %d to %d: %r" % (FIRST, LAST, frames))
    check(os.listdir(tmp) == [], "the new encoder wrote during the render: %r" % sorted(os.listdir(tmp)))
    # the new file and its encoder, after the render
    check(write.getParam("filename").get() == new_file,
          "the file after the render: %r" % write.getParam("filename").get())
    check(write.getParam("encodingPluginID").get() == new_encoder,
          "the encoder after the render: %r" % write.getParam("encodingPluginID").get())
    check(wait_until(lambda: counter("destroyed") > destroyed, 30), "the encoder of the old file was not destroyed")
    write.destroy()
    source.destroy()
    wait_idle()
finally:
    shutil.rmtree(tmp, ignore_errors=True)
