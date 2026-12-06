# The graph edits that the *Later() functions queue to the main thread are never part of an undo group (#2527): a
# render callback calls destroyLater() on a node and connectInputLater() on another, while the script that started
# the render waits in app.waitForRenders() inside "with app.undoGroup(...)". The main thread makes the queued edits
# while the group is open, but they are not the script's: the node is destroyed, as outside a group, and undoing the
# group's step neither brings the node back nor disconnects the input. (They were part of the group: undo restored the
# node and removed the connection.) Tests/gui/headless_destroy_later.py tests destroyLater() itself.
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


def edit_later(frame, thisNode, app):
    """afterFrameRender, on a render thread: queues a deletion and a connection to the main thread."""
    del thisNode  # unused
    if frame != 1:
        return
    app.getNode(DOOMED).destroyLater()
    app.getNode(TARGET).connectInputLater(0, app.getNode("LaterRead"))


import __main__
__main__.undoGroupEditLater = edit_later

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
    target = app.createNode(DOT)
    check(target.setScriptName(TARGET), "could not rename the target Dot")
    wait_idle()
    history0 = app.getUndoHistory()

    with app.undoGroup("Later"):
        created = app.createNode(DOT)  # the script's edit: the undo step
        createdName = created.getScriptName()
        app.render(write, 1, 1)
        check(app.waitForRenders(60), "the render did not finish in 60 s")
        # the queued edits are made while the group is open
        check(wait_until(lambda: app.getNode(DOOMED) is None and target.getInput(0) is not None, 30),
              "the queued edits were not made")
    wait_idle()

    history = app.getUndoHistory()
    check(len(history) == len(history0) + 1 and history[-1] == "Later", "one undo step 'Later': %r" % history)
    check(same_node(target.getInput(0), read), "connectInputLater() connected the Read node")

    app.undo()
    wait_idle()
    check(app.getNode(createdName) is None, "undo removed the node created in the group")
    check(app.getNode(DOOMED) is None, "undo brought back the node deleted by destroyLater()")
    check(same_node(target.getInput(0), read), "undo removed the connection made by connectInputLater()")
finally:
    shutil.rmtree(outDir, ignore_errors=True)
print("undo groups: the edits queued by the *Later() functions are not part of them")
