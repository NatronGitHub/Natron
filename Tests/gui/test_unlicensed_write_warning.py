# A render to disk from the GUI that used an unlicensed plug-in (#1142,
# https://github.com/NatronGitHub/Natron/issues/1142) warns on its Write node: Natron asks plug-ins to render when
# unlicensed (kOfxImageEffectPropBehaviourWhenUnlicensed = kOfxUnlicensedContinue, OpenFX after 1.5.1), and a plug-in
# that then returns kOfxStatUnlicensed rendered, "typically watermarked or a placeholder". At the end of the render, the
# Write node gets a persistent warning that names the node and its plug-in, and the error log an entry (tested in
# Tests/OfxSuiteStatus_Test.cpp); there is no dialog. The warning stays until the next render of the Write node starts,
# which removes it: a render without an unlicensed node upstream leaves no message, one with an identical node created
# again under the same name warns (that node renders: its frames are not the deleted node's cached images), and a render
# that fails shows its reason (the warning neither hides the encoder's error nor replaces it), and the warning doesn't
# replace one of the writer. With the preference "Fail the render", the error that Natron sets when an unlicensed movie
# writer starts its render goes when the next one starts. The render runs in this process (Preferences > Threading >
# "Render in a separate process" off).
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

ACTION_STATUS = "net.natron.test.ActionStatus"  # its actions return the status a test chose (Tests/OfxTestPlugin)
WRITER = "fr.inria.openfx.WritePFM"  # the test writer, for its "natrontestversion" files
kOfxStatUnlicensed = 15
MOVIE_WRITER = "net.natron.test.ScaledMovieWriter"  # it never clears its messages
WARNING = "may be degraded or watermarked"

require_plugin(GENERATOR, ACTION_STATUS, WRITER, MOVIE_WRITER)

separate = natron.getSettings().getParam("renderNewProcess")
check(separate is not None, "no setting renderNewProcess")
separate.set(False)  # the test mode does not save the settings
behaviour = natron.getSettings().getParam("unlicensedPlugins")
check(behaviour is not None, "no setting unlicensedPlugins")
behaviour.set(0)  # "Render and warn" (kOfxUnlicensedContinue), the default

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

    def render(answers=None, write=write):
        """Render frames 1 and 2 of write to disk; return its message. answers: those of the dialogs it may show
        (see NatronGuiTest.setDialogAnswers()); None: it shows none."""
        NatronGuiTest.clearDialogLog()
        NatronGuiTest.setDialogAnswers(list(answers or []))
        try:
            app.render(write, 1, 2)  # returns at once in the GUI
            check(app.waitForRenders(60), "the render did not finish in 60 s")
            wait_idle()
        finally:
            NatronGuiTest.setDialogAnswers([])
        dialogs = NatronGuiTest.getDialogLog()
        if answers is None:
            check(dialogs == [], "dialogs shown: %r" % dialogs)
        else:
            check([d for d in dialogs if d["type"] == "unexpected"] == [], "unanswered dialogs: %r" % dialogs)
        return NatronGuiTest.persistentMessage(write.getScriptName())

    def render_unlicensed(node):
        """Render with node unlicensed; check the warning that names it and return it."""
        set_test_plugin_counter("ActionStatus.status.render", kOfxStatUnlicensed)
        try:
            message = render()
        finally:
            set_test_plugin_counter("ActionStatus.status.render", 0)
        check(WARNING in message, "the Write node's message after an unlicensed render: %r" % message)
        named = "%s (ActionStatus)" % node.getScriptName()
        check(named in message, "the warning does not name %r: %r" % (named, message))
        return message

    named_first = unlicensed.getScriptName()
    warning = render_unlicensed(unlicensed)
    # it stays after the render
    wait_idle()
    message = NatronGuiTest.persistentMessage(write.getScriptName())
    check(message == warning, "the Write node's message once the render is over: %r" % message)

    # without the unlicensed node, the next render clears the warning
    write.disconnectInput(0)  # (connectInput() doesn't replace an input)
    check(write.connectInput(0, source), "can't connect the Write node to the source")
    unlicensed.destroy()
    wait_idle()
    message = render()
    check(message == "", "the Write node's message after a licensed render: %r" % message)

    # an identical node, created again under the same name, renders (its frames are not the deleted node's cached
    # images) and warns; then a render whose encoder fails shows its reason: the warning of the last render does not
    # keep the encoder from posting its error, and the warning of this one does not replace it
    unlicensed = app.createNode(ACTION_STATUS)
    unlicensed.connectInput(0, source)
    write.disconnectInput(0)
    check(write.connectInput(0, unlicensed), "can't connect the Write node to the new node")
    check(unlicensed.getScriptName() == named_first,
          "the new node is named %r, not %r" % (unlicensed.getScriptName(), named_first))
    renders = test_plugin_counter("ActionStatus.render")
    wait_idle()
    render_unlicensed(unlicensed)
    check(test_plugin_counter("ActionStatus.render") > renders, "the new node did not render")
    set_test_plugin_counter("ActionStatus.status.render", kOfxStatUnlicensed)
    set_test_plugin_counter("VersionWriter.fail", 1)
    try:
        message = render(answers=["ok"] * 4)
    finally:
        set_test_plugin_counter("VersionWriter.fail", 0)
        set_test_plugin_counter("ActionStatus.status.render", 0)
    check("Unknown failure reason" in message, "the Write node's message after a failed render: %r" % message)
    check(WARNING not in message, "the warning replaced the failure: %r" % message)

    # the error that Natron sets when the plug-in is unlicensed at the start of a movie goes with the next render
    movie = app.createNode(MOVIE_WRITER)
    movie.connectInput(0, source)
    movie.getParam("filename").set(os.path.join(tmp, "movie_###.pgm"))
    wait_idle()
    behaviour.set(1)  # "Fail the render" (kOfxUnlicensedFail)
    set_test_plugin_counter("ScaledMovieWriter.beginStatus", kOfxStatUnlicensed)
    try:
        message = render(answers=["ok"] * 4, write=movie)
    finally:
        set_test_plugin_counter("ScaledMovieWriter.beginStatus", 0)
        behaviour.set(0)
    check("is not licensed" in message, "the writer's message after an unlicensed start: %r" % message)
    message = render(write=movie)
    check(message == "", "the writer's message after the render that follows: %r" % message)

    # the warning about unlicensed plug-ins doesn't replace a warning of the writer
    movie.disconnectInput(0)
    check(movie.connectInput(0, unlicensed), "can't connect the movie writer to the unlicensed node")
    wait_idle()
    set_test_plugin_counter("ActionStatus.status.render", kOfxStatUnlicensed)
    set_test_plugin_counter("ScaledMovieWriter.warn", 1)
    try:
        message = render(write=movie)
    finally:
        set_test_plugin_counter("ScaledMovieWriter.warn", 0)
        set_test_plugin_counter("ActionStatus.status.render", 0)
    check("the warning of the writer" in message, "the writer's message after its warning: %r" % message)
finally:
    shutil.rmtree(tmp, ignore_errors=True)
