# Regression test for #2316 (https://github.com/NatronGitHub/Natron/issues/2316): a change to a saved project marks
# it modified at once (Project::triggerAutoSave()). It was marked modified only when the auto-save ran, 5 seconds
# later by default, later still during a playback (which delays the auto-save), and never without auto-saves (test
# mode): closing, reloading or quitting before that didn't ask whether to save the change, which was lost. The window
# shows the change (windowModified, the "*" of its title), and a save clears it. Checked for:
# - a node created, a parameter edited, and the graph edits of the Python API (connectInput(), disconnectInput(),
#   setScriptName(), setLabel(), setPosition(), setSize(), setColor(), destroy()), which marked nothing, even with
#   auto-saves; the same edits setting the values that the node has change nothing, and mark nothing;
# - a new project, the one of a new session and the one left after discarding a modified project: its first change
#   showed no "*" (it counted as modified from the start, so the change marked nothing);
# - a key deleted from Python while its node renders (here held as being rendered), with its settings panel open: the
#   edit goes to the curve that the panel shows and reaches the parameter when the render ends, which then marks the
#   project (the key edits of the Curve Editor and the Dope Sheet take the same path, useGuiCurveForKeyframeEdit(),
#   which this test doesn't drive);
# - a Save As in another folder while a node with a file in [Project] renders: the path, rewritten for the new folder,
#   reaches the parameter when the render ends, which doesn't change the project;
# - closing a saved project whose settings are not the defaults, which showed the new project as modified;
# (A change in a project that loaded modified, which made the project count as saved: OfxProjectLoad_Test.cpp.)
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *


def main_windows():
    return [w for w in find_widgets(lambda w: w.metaObject().className() == "Natron::Gui") if w.isVisible()]


def resets_ask(a, what):
    """resetProject() with Cancel asks whether to save the change, and keeps the project."""
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["cancel"])
    check(not a.resetProject(), "resetProject() with Cancel returned True (%s)" % what)
    log = [d.get("answer") for d in NatronGuiTest.getDialogLog()]
    check(log == ["cancel"], "resetProject() after %s: dialogs %r" % (what, log))


require_plugin(GENERATOR)
root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-project-modified-"))
try:
    check(len(main_windows()) == 1, "main windows: %d" % len(main_windows()))
    window = main_windows()[0]

    # the new project of the session: not modified, and its first change shows at once
    check(not window.isWindowModified(), "the new project is shown as modified: %s" % window.windowTitle())
    app.createNode(DOT)
    wait_idle()
    check(window.isWindowModified(), "the window doesn't show the first change of the new project")
    # the new project left after discarding the modified one: the same
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["discard"])
    check(app.resetProject(), "resetProject() with Discard failed")
    wait_idle()
    log = [d.get("answer") for d in NatronGuiTest.getDialogLog()]
    check(log == ["discard"], "resetProject() of the modified new project: dialogs %r" % log)
    check(not window.isWindowModified(), "the project left after Discard is shown as modified: %s" % window.windowTitle())
    app.createNode(DOT)
    wait_idle()
    check(window.isWindowModified(), "the window doesn't show the first change of the project left after Discard")
    NatronGuiTest.setDialogAnswers(["discard"])
    check(app.resetProject(), "resetProject() with Discard failed")
    wait_idle()

    saved = app.createNode(DOT)
    saved.setScriptName("Saved")
    value = saved.createDoubleParam("value", "Value")
    other = app.createNode(DOT)
    other.setScriptName("Other")
    path = os.path.join(root, "comp.ntp")

    def save(what):
        check(app.saveProjectAs(path), "saveProjectAs(%s) failed" % path)
        wait_idle()
        check(not window.isWindowModified(), "the saved project is shown as modified (before %s)" % what)

    def changes(what, edit):
        save(what)
        edit()
        wait_idle()
        check(window.isWindowModified(), "the window doesn't show the change: %s" % what)

    # a node created: modified at once, so a reset asks whether to save it; Cancel keeps the project
    changes("a node created", lambda: app.createNode(DOT).setScriptName("Unsaved"))
    resets_ask(app, "a node created")
    check(app.getNode("Unsaved") is not None, "the reset, cancelled, removed the change")
    app.getNode("Unsaved").destroy()

    # a parameter edited, and the graph edits of the Python API
    changes("a parameter edited", lambda: value.set(2.))
    changes("connectInput()", lambda: saved.connectInput(0, other))
    changes("disconnectInput()", lambda: saved.disconnectInput(0))
    changes("setScriptName()", lambda: other.setScriptName("Renamed"))
    changes("setLabel()", lambda: other.setLabel("A label"))
    changes("setPosition()", lambda: other.setPosition(other.getPosition()[0] + 50., other.getPosition()[1]))
    sized = app.createNode(GENERATOR)  # a Dot keeps its size
    changes("setSize()", lambda: sized.setSize(sized.getSize()[0] + 50., sized.getSize()[1]))
    changes("setColor()", lambda: other.setColor(0.2, 0.4, 0.6))

    def unchanged(what, edit):
        save(what)
        edit()
        wait_idle()
        check(not window.isWindowModified(), "the window shows a change for an edit that changes nothing: %s" % what)

    # the same edits, setting the values that the node has: no change
    unchanged("setLabel() of its label", lambda: other.setLabel(other.getLabel()))
    unchanged("setPosition() at its position", lambda: other.setPosition(*other.getPosition()))
    unchanged("setSize() of its size", lambda: sized.setSize(*sized.getSize()))
    unchanged("setSize() of a Dot, which keeps its size", lambda: other.setSize(other.getSize()[0] + 50., other.getSize()[1]))
    unchanged("setColor() of its color", lambda: other.setColor(*other.getColor()))
    changes("destroy()", lambda: other.destroy())

    # a key deleted while the node renders, with its settings panel open: the key is removed from the curve that the
    # panel shows, and from the parameter when the render ends, which changes the project then (a plug-in's
    # parameter: a user parameter of a Dot is edited at once)
    gen = app.createNode(GENERATOR)
    par = gen.getParam("par")
    par.setValueAtTime(1., 1)
    par.setValueAtTime(3., 10)
    open_settings_panel(gen)
    wait_idle()
    save("a key deleted during a render")
    NatronGuiTest.holdRenderingOf(gen.getScriptName())
    try:
        par.deleteValueAtTime(10)
        # no wait_idle() in the hold: the held render never ends
        in_hold = (par.getKeyIndex(10, 0), window.isWindowModified())
    finally:
        NatronGuiTest.holdRenderingOfNewNodes(False)  # releases the hold
    check(in_hold == (1, False), "during the render, the key at 10 is %d and the window is modified %r: the deletion "
          "didn't wait for the render (the case doesn't test the end of the render)" % in_hold)
    wait_idle()
    check(par.getKeyIndex(10, 0) == -1, "the key at frame 10 is still there")
    check(window.isWindowModified(), "the window doesn't show the key deleted during a render")

    # a Save As in another folder while the node renders: its file path is rewritten when the render ends, no change
    image = gen.createFileParam("image", "Image")
    image.set("[Project]/image.png")
    save("a Save As during a render")
    os.mkdir(os.path.join(root, "other"))
    NatronGuiTest.holdRenderingOf(gen.getScriptName())
    try:
        check(app.saveProjectAs(os.path.join(root, "other", "comp.ntp")), "the Save As during a render failed")
    finally:
        NatronGuiTest.holdRenderingOfNewNodes(False)  # releases the hold
    wait_idle()
    check(image.get() == "[Project]/../image.png", "the file path after the Save As: %s" % image.get())
    check(not window.isWindowModified(), "a Save As during a render left the project modified")

    # a save: no longer modified
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+S")
    wait_idle()
    check(not window.isWindowModified(), "the saved project is still shown as modified")

    # closing a saved project whose settings are not the defaults: the reset of its settings is no change of the new
    # project, whose window isn't shown as modified, and which closes without asking
    app.getProjectParam("lockRange").set(True)
    save("a reset")
    NatronGuiTest.clearDialogLog()
    check(app.resetProject(), "resetProject() of the saved project failed")
    wait_idle()
    check(not window.isWindowModified(), "the new project is shown as modified: %s" % window.windowTitle())
    check(app.resetProject(), "resetProject() of the new project failed")
    log = [d.get("answer") for d in NatronGuiTest.getDialogLog()]
    check(log == [], "the resets asked: %r" % log)
finally:
    shutil.rmtree(root, ignore_errors=True)
