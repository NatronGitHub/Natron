# A render to disk from the GUI that used an unlicensed plug-in (#1142, https://github.com/NatronGitHub/Natron/issues/1142)
# warns on its Write node: Natron asks plug-ins to render when unlicensed (kOfxImageEffectPropBehaviourWhenUnlicensed =
# kOfxUnlicensedContinue, OpenFX after 1.5.1), and a plug-in that then returns kOfxStatUnlicensed rendered, "typically
# watermarked or a placeholder". At the end of the render, the Write node gets a persistent warning that names the node
# and its plug-in, and the error log an entry (tested in Tests/OfxSuiteStatus_Test.cpp); there is no dialog. The next
# render of the Write node without an unlicensed node upstream clears the warning. The render runs in this process
# (Preferences > Threading > "Render in a separate process" off).
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

ACTION_STATUS = "net.natron.test.ActionStatus"  # its actions return the status a test chose (Tests/OfxTestPlugin)
WRITER = "fr.inria.openfx.WritePFM"  # the test writer, for its "natrontestversion" files
kOfxStatUnlicensed = 15
WARNING = "may be degraded or watermarked"

require_plugin(GENERATOR)
require_plugin(ACTION_STATUS)
require_plugin(WRITER)

separate = natron.getSettings().getParam("renderNewProcess")
check(separate is not None, "no setting renderNewProcess")
separate.set(False)  # the test mode does not save the settings

tmp = tempfile.mkdtemp(prefix="natron-unlicensed-write-")
try:
    source = app.createNode(GENERATOR)
    unlicensed = app.createNode(ACTION_STATUS)
    unlicensed.connectInput(0, source)
    write = app.createNode("fr.inria.built-in.Write")
    write.connectInput(0, unlicensed)
    write.getParam("filename").set(os.path.join(tmp, "out_###.natrontestversion"))
    wait_idle()
    check(write.getParam("encodingPluginID").get() == WRITER,
          "the encoder of the Write node: %r" % write.getParam("encodingPluginID").get())

    def render():
        NatronGuiTest.clearDialogLog()
        app.render(write, 1, 2)  # returns at once in the GUI
        check(app.waitForRenders(60), "the render did not finish in 60 s")
        wait_idle()
        check(NatronGuiTest.getDialogLog() == [], "dialogs shown: %r" % NatronGuiTest.getDialogLog())
        return NatronGuiTest.persistentMessage(write.getScriptName())

    set_test_plugin_counter("ActionStatus.status.render", kOfxStatUnlicensed)
    try:
        message = render()
    finally:
        set_test_plugin_counter("ActionStatus.status.render", 0)
    check(WARNING in message, "the Write node's message after an unlicensed render: %r" % message)
    named = "%s (ActionStatus)" % unlicensed.getScriptName()
    check(named in message, "the warning does not name %r: %r" % (named, message))

    # without the unlicensed node, the next render clears the warning
    write.connectInput(0, source)
    unlicensed.destroy()
    wait_idle()
    message = render()
    check(message == "", "the Write node's message after a licensed render: %r" % message)
finally:
    shutil.rmtree(tmp, ignore_errors=True)
