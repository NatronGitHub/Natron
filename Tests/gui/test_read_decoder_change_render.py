# A new file for a Read node that its decoder doesn't read destroys that decoder and deletes its parameters
# (ReadNodePrivate::destroyReadNode()). The renders that ran the decoder meanwhile went on, and the decoder read its
# deleted parameters: a crash (ReadOIIO's render reads its parameters), from the preview of the Read node, the preview
# of a node downstream, or a Viewer. Deleting the Read node while a Viewer renders it also destroys the decoder
# (ReadNode::destroyEmbeddedReader()). The decoder's effect now keeps its deleted parameters and its node until it is
# destroyed, which the renders that run it delay, and the messages that these renders post no longer reach the Read
# node. The test reader (Tests/OfxTestPlugin/NatronTestPluginReaderTeardown.cpp) reads its "value" parameter 500 ms
# after the test has changed the file, to one that no decoder reads, or deleted the Read node, in each of these renders,
# then, once the change is done, sets a persistent error. Setting the file back then renders the decoder again.
import os
import tempfile
import time

import NatronGuiTest
from natrontest import *

PLUGIN = "fr.inria.openfx.OpenRaster"  # the test reader, for its "natrontestteardown" files
DOWNSTREAM = "net.natron.test.ClipGetImage"  # a filter of the same bundle, which renders its input
LATE_MESSAGE = "set by a render of a destroyed decoder"  # the error that the test reader sets after its late read

require_plugin(DOWNSTREAM)  # fails, rather than skips, if the test bundle is missing
require_plugin(PLUGIN)
check(app.getProjectParam("autoPreviews").getValue(), "the project doesn't compute the previews")
tmp = tempfile.mkdtemp(prefix="natron-read-decoder-change-")
image = os.path.join(tmp, "image.natrontestteardown")
open(image, "w").close()
viewer = viewer_node(app)


def counter(name):
    return test_plugin_counter("ReaderTeardown." + name)


def run_case(case):
    """case: which render runs the decoder: "preview" (of the Read node), "downstream" (the preview of a node that
    renders the Read node) or "viewer"; or "delete": a Viewer renders it, and the Read node is deleted."""
    read = app.createNode("fr.inria.built-in.Read")
    read.getParam("enablePreview").setValue(False)
    other = None
    if case == "downstream":
        other = app.createNode(DOWNSTREAM)
        other.getParam("enablePreview").setValue(False)
        other.connectInput(0, read)
    elif case in ("viewer", "delete"):
        viewer.connectInput(0, read)
    # the node whose preview renders the decoder, None for the Viewer (which renders when the file changes)
    previewed = {"preview": read, "downstream": other}.get(case)

    def render():
        """Starts a render of the decoder: the preview turned on computes it (NodeGui::togglePreview_internal())."""
        if previewed is not None:
            previewed.getParam("enablePreview").setValue(False)
            previewed.getParam("enablePreview").setValue(True)

    for name in ("started", "go", "read", "readFailed", "post", "posted"):
        set_test_plugin_counter("ReaderTeardown." + name, 0)
    set_test_plugin_counter("ReaderTeardown.wait", 1)
    destroyed = counter("destroyed")
    try:
        read.getParam("filename").set(image)
        check(read.getParam("decodingPluginID").get() == PLUGIN,
              "%s: the decoder of the Read node: %r" % (case, read.getParam("decodingPluginID").get()))
        render()
        check(wait_until(lambda: counter("started"), 30), "%s: no render of the decoder" % case)
        # the render reads its parameter 500 ms after this, while the new file, or the deletion of the Read node,
        # destroys the decoder
        set_test_plugin_counter("ReaderTeardown.go", 1)
        if case == "delete":
            read.destroy()
            read = None
        else:
            read.getParam("filename").set(os.path.join(tmp, "image.natrontestnodecoder"))
        set_test_plugin_counter("ReaderTeardown.wait", 0)
        # the render sets its message after those of the change (the Read node has no decoder for the new file)
        set_test_plugin_counter("ReaderTeardown.post", 1)
        # without handling the events meanwhile: the next render of the Read node, which has no decoder, would set its
        # own message again
        check(wait_until(lambda: counter("posted") > 0, 30, step=lambda: time.sleep(0.01)),
              "%s: the render didn't end" % case)
        late_message = NatronGuiTest.persistentMessage(read.getScriptName()) if read is not None else None
        wait_idle()
    finally:
        set_test_plugin_counter("ReaderTeardown.wait", 0)
        set_test_plugin_counter("ReaderTeardown.post", 1)
    check(counter("readFailed") == 0,
          "%s: %d render(s) read a parameter of the destroyed decoder" % (case, counter("readFailed")))
    # the renders hold the decoder's effect, and the last one to end destroys it
    check(wait_until(lambda: counter("destroyed") > destroyed, 30), "%s: the decoder was not destroyed" % case)
    if read is None:
        return
    check(read.getParam("decodingPluginID").get() != PLUGIN, "%s: the Read node has the decoder" % case)
    check(late_message != LATE_MESSAGE, "%s: the Read node shows the message of its destroyed decoder" % case)
    # the decoder of the file set back renders again
    renders = counter("renders")
    read.getParam("filename").set(image)
    render()
    check(wait_until(lambda: counter("renders") > renders, 30),
          "%s: no render of the decoder of the file set back" % case)
    wait_idle()
    if case == "viewer":
        viewer.disconnectInput(0)
    if other is not None:
        other.destroy()
    read.destroy()
    wait_idle()


for case in ("preview", "downstream", "viewer", "delete"):
    run_case(case)
os.remove(image)
os.rmdir(tmp)
