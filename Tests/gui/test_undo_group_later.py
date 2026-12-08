# The graph edits that the *Later() functions queue to the main thread are never part of an undo group (#2527): a
# render callback calls destroyLater() on a node and connectInputLater() on another, while the script that started
# the render waits in app.waitForRenders() inside "with app.undoGroup(...)". The main thread makes the queued edits
# while the group is open, but they are not the script's: the node is destroyed, as outside a group, and undoing the
# group's step neither brings the node back nor disconnects the input. (They were part of the group: undo restored the
# node and removed the connection.) A callback that a queued edit runs still makes its own undo step (#2550): the
# onInputChanged callback of the connected node, in its own undo group, deletes a node, deletes the node that the
# script created in its group, and sets a parameter that the script set in its group. (The callback's group recorded
# nothing while the queued edit ran: the nodes were freed.) Its step comes after the script's, so that undoing both
# gives back the state before the script's group (#2568): the parameter goes back to the callback's value, then to
# the one before the script, and the script's node does not come back. The other way round too: the callback also
# creates a node and sets another parameter, which the script, after the queued edit, deletes and sets: undoing both
# steps gives back the parameter's value before the script's group, and the node does not come back. App.undo() and
# App.redo() raise in the callback, since the script's group is open. Tests/gui/headless_destroy_later.py tests
# destroyLater() itself.
import os
import shutil
import tempfile

from natrontest import *

import natronrunner

require_ocio()
require_plugin("fr.inria.openfx.ReadPNG")
require_plugin("fr.inria.openfx.WritePNG")

DOOMED = "LaterDoomed"
TARGET = "LaterTarget"
VICTIM = "LaterVictim"
MADE = "LaterMade"  # created by the callback, deleted by the script
# what the callback saw, checked by the script: the name of the node the script created, App.undo()/redo() raising
state = {"created": None, "undoRaised": [], "callbackErrors": []}


def edit_later(frame, thisNode, app):
    """afterFrameRender, on a render thread: queues a deletion and a connection to the main thread."""
    del thisNode  # unused
    if frame != 1:
        return
    app.getNode(DOOMED).destroyLater()
    app.getNode(TARGET).connectInputLater(0, app.getNode("LaterRead"))


def input_changed(inputIndex, thisNode, thisGroup, app):
    """onInputChanged of the target, run by the queued connection: edits in its own undo group."""
    del inputIndex, thisGroup  # unused
    victim = app.getNode(VICTIM)
    if victim is None:
        return  # done
    try:
        for function in (app.undo, app.redo):
            try:
                function()
            except RuntimeError:
                state["undoRaised"].append(function.__name__)
        with app.undoGroup("Callback"):
            victim.destroy()
            app.getNode(state["created"]).destroy()
            thisNode.getParam("laterK").set(2)
            made = app.createNode(DOT)
            if not made.setScriptName(MADE):
                raise RuntimeError("could not rename the callback's Dot")
            thisNode.getParam("laterJ").set(7)
    except Exception as e:  # pylint: disable=broad-except
        state["callbackErrors"].append(repr(e))  # a callback's exception is only printed


import __main__
__main__.undoGroupEditLater = edit_later
__main__.undoGroupInputChanged = input_changed

outDir = tempfile.mkdtemp(prefix="natron-undo-group-later-")
try:
    natronrunner.write_png(os.path.join(outDir, "input.png"), 32, 32)
    read = app.createNode("fr.inria.built-in.Read")
    check(read.setScriptName("LaterRead"), "could not rename the Read node")
    read.getParam("filename").set(os.path.join(outDir, "input.png"))
    write = app.createNode("fr.inria.built-in.Write")
    write.connectInput(0, read)
    write.getParam("filename").set(os.path.join(outDir, "out_###.png"))
    write.getParam("afterFrameRender").set("undoGroupEditLater")
    doomed = app.createNode(DOT)
    check(doomed.setScriptName(DOOMED), "could not rename the doomed Dot")
    # a Group with one input: a Dot has no Node page, so no onInputChanged callback
    target = app.createNode("fr.inria.built-in.Group")
    check(target.setScriptName(TARGET), "could not rename the target Group")
    app.createNode("fr.inria.built-in.Input", -1, target)
    victim = app.createNode(DOT)
    check(victim.setScriptName(VICTIM), "could not rename the victim Dot")
    k = target.createIntParam("laterK", "K")
    j = target.createIntParam("laterJ", "J")
    target.getParam("onInputChanged").set("undoGroupInputChanged")
    wait_idle()
    history0 = app.getUndoHistory()

    with app.undoGroup("Later"):
        # the script's edits: a node created, a parameter set
        state["created"] = app.createNode(DOT).getScriptName()
        k.set(1)
        app.render(write, 1, 1)
        check(app.waitForRenders(60), "the render did not finish in 60 s")
        # the queued edits are made while the group is open
        check(wait_until(lambda: app.getNode(DOOMED) is None and target.getInput(0) is not None, 30),
              "the queued edits were not made")
        check(not state["callbackErrors"], "the onInputChanged callback failed: %r" % state["callbackErrors"])
        check(app.getNode(VICTIM) is None, "the onInputChanged callback did not delete its node")
        # after the queued edit, the script changes what the callback made
        check(app.getNode(MADE) is not None and j.getValue() == 7, "the callback created its node and set J")
        j.set(8)
        app.getNode(MADE).destroy()
    wait_idle()
    check(state["undoRaised"] == ["undo", "redo"],
          "App.undo() and App.redo() raise in the callback while the script's group is open: %r" % state["undoRaised"])

    history = app.getUndoHistory()
    check(list(history) == list(history0) + ["Later", "Callback"],
          "the script's undo step 'Later', then the callback's 'Callback': %r" % history)
    check(same_node(target.getInput(0), read), "connectInputLater() connected the Read node")
    check(app.getNode(state["created"]) is None, "the callback deleted the script's node")
    check(k.getValue() == 2, "the callback set K: %r" % k.getValue())

    # the callback's step first: its nodes come back, K is as the callback found it
    app.undo()
    wait_idle()
    check(app.getNode(VICTIM) is not None, "undo did not bring back the node deleted by the callback in its group")
    check(app.getNode(state["created"]) is not None,
          "undo did not bring back the script's node that the callback deleted")
    check(k.getValue() == 1, "undo of the callback's step gives back the script's K: %r" % k.getValue())
    check(j.getValue() == 8, "undo of the callback's step leaves J, which the script set after it: %r" % j.getValue())
    check(app.getNode(MADE) is None, "undo of the callback's step brought back the node that the script deleted")

    # then the script's: as before its group, apart from the queued edits
    app.undo()
    wait_idle()
    check(app.getNode(state["created"]) is None, "undo removed the node created in the group")
    check(k.getValue() == 0, "undo of both steps gives back K as before the script's group: %r" % k.getValue())
    check(j.getValue() == 0, "undo of both steps gives back J as before the script's group: %r" % j.getValue())
    check(app.getNode(MADE) is None, "undo of both steps brought back the callback's node")
    check(app.getNode(VICTIM) is not None, "undo of the script's step deleted the callback's node again")
    check(app.getNode(DOOMED) is None, "undo brought back the node deleted by destroyLater()")
    check(same_node(target.getInput(0), read), "undo removed the connection made by connectInputLater()")

    # redo both: the script's step, then the callback's
    app.redo()
    wait_idle()
    check(app.getNode(state["created"]) is not None and k.getValue() == 1,
          "redo of the script's step: its node and its K (%r)" % k.getValue())
    app.redo()
    wait_idle()
    check(app.getNode(VICTIM) is None and app.getNode(state["created"]) is None and k.getValue() == 2,
          "redo of the callback's step: its deletions and its K (%r)" % k.getValue())
    check(j.getValue() == 8 and app.getNode(MADE) is None, "redo of both: J (%r), the callback's node" % j.getValue())
finally:
    shutil.rmtree(outDir, ignore_errors=True)
print("undo groups: the edits queued by the *Later() functions are not part of them")
