# Presets loaded onto a Read node that is being rendered, as one shown in a viewer is when the user loads them, keep
# their values, and so do their Undo and Redo. A preset with another file tells the plug-in of the file first, which
# sets the frame range from the file, and the preset's frame range is then loaded again (Node::notifyKnobChanges(),
# #2423). During a render, the values that the plug-in sets are queued and set when the render ends: before the fix,
# found while fixing #3164, they then replaced the preset's (setQueuedValuesBeforeLoad() and queueLoadedValues() in
# Engine/Node.cpp). The test holds the node as being rendered (NatronGuiTest.holdRenderingOf()) during the load of the
# presets (Settings menu > Import presets), its Undo and its Redo. The values queued during a render are evaluated
# when it ends, also those that the node was told of when they were set (Knob<T>::dequeueValuesSet()): without that,
# the held node loses the preset's frame rate, and the metadata of the node that exports the presets keep the frame
# rate of before. That node is not held: Natron renders it after its file is set, in every run so far (a GUI render
# that the test relies on), so the frame rate set then is queued. Needs openfx-io (its PNG reader).
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

READ = "fr.inria.built-in.Read"


def import_presets_held(node, presets):
    """Import presets onto node, held as being rendered."""
    held(node, lambda: run_action(node, "onImportPresetsActionTriggered", [answer_file_dialog(presets)], wait=False))
    log = dialog_log(node, "onImportPresetsActionTriggered")
    check(len(log) == 1 and log[0]["answer"] == "handler", "dialogs at the import of the presets: %r" % log)


def held(node, action):
    """Runs action() with node held as being rendered, then releases it and waits (no wait while it is held: a held
    node counts as being rendered)."""
    panel_of(node)  # (opened before: opening it waits)
    NatronGuiTest.holdRenderingOf(node.getScriptName())
    try:
        action()
    finally:
        NatronGuiTest.holdRenderingOfNewNodes(False)
    wait_idle()


def state(node):
    """The file, the frame range and the frame rate of a Read node, and what its metadata say: its format and frame
    rate."""
    fmt = node.getOutputFormat()
    return (node.getParam("filename").getValue(), node.getParam("firstFrame").getValue(),
            node.getParam("lastFrame").getValue(), node.getParam("customFps").getValue(),
            node.getParam("frameRate").getValue(), (fmt.x2 - fmt.x1, fmt.y2 - fmt.y1), node.getFrameRate())


require_plugin(READ)
tmpdir = tempfile.mkdtemp(prefix="natron-test-preset-rendering-")
try:
    for frame in (1, 2, 3, 4, 5):
        write_png(os.path.join(tmpdir, "a.%04d.png" % frame))
    for frame in (1, 2, 3):
        write_png(os.path.join(tmpdir, "b.%04d.png" % frame), 6, 3)
    a_file = os.path.join(tmpdir, "a.####.png")
    b_file = os.path.join(tmpdir, "b.####.png")

    # the presets: another file, of 3 frames of another size, of which they keep 1, at 12 frames per second
    source = app.createNode(READ)
    check(source is not None and source.setScriptName("Source"), "cannot create a Read node")
    source.getParam("filename").setValue(b_file)
    wait_idle()
    check(state(source)[1:3] == (1, 3), "the frame range of Source is not that of its file: %r" % (state(source),))
    source.getParam("firstFrame").setValue(2)
    source.getParam("lastFrame").setValue(2)
    source.getParam("customFps").setValue(True)
    source.getParam("frameRate").setValue(12.)
    wait_idle()
    presets = os.path.join(tmpdir, "read.nps")
    log = run_action(source, "onExportPresetsActionTriggered", [answer_file_dialog(presets)])
    check(os.path.isfile(presets), "Export presets wrote no %s: %r" % (presets, log))
    preset_state = (b_file, 2, 2, True, 12., (6, 3), 12.)
    check(state(source) == preset_state, "Source is %r after the export" % (state(source),))

    # a node of a file of 5 frames, of which it keeps 2
    node = app.createNode(READ)
    check(node is not None and node.setScriptName("Target"), "cannot create a Read node")
    node.getParam("filename").setValue(a_file)
    wait_idle()
    check(state(node)[1:3] == (1, 5), "the frame range of Target is not that of its file: %r" % (state(node),))
    node.getParam("firstFrame").setValue(3)
    node.getParam("lastFrame").setValue(4)
    wait_idle()
    before = (a_file, 3, 4, False, 24., (4, 2), 24.)
    check(state(node) == before, "Target is %r" % (state(node),))

    import_presets_held(node, presets)
    check(state(node) == preset_state, "after the presets, rendered: %r, not %r" % (state(node), preset_state))
    held(node, lambda: NatronGuiTest.sendKey(node.getScriptName(), "Ctrl+Z"))  # (undo() waits)
    check(state(node) == before, "after the Undo of the presets, rendered: %r, not %r" % (state(node), before))
    held(node, lambda: NatronGuiTest.sendKey(node.getScriptName(), redo_shortcut()))
    check(state(node) == preset_state,
          "after the Redo of the presets, rendered: %r, not %r" % (state(node), preset_state))
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
