# Regression test: a plug-in push button that sets keys from kOfxActionInstanceChanged, in an edit block, pressed at
# frame 1 then at frame 10, makes two undo steps, and one Undo removes only the keys of frame 10, as a warp grid's Set
# Key button pressed at two frames must. The push button "setKey" of net.natron.test.ManyKeysSmall
# (Tests/OfxTestPlugin/NatronTestPluginManyKeys.cpp) sets a key of its first "count" parameters at the time of the
# press. The panel pushes the block in a step of its own (EditorUndoStepCommand), which merges as the block does: the
# drags of a slider, and a plug-in's edit blocks that repeat the same changes at the same time, still merge
# (Tests/gui/test_param_edit.py, Tests/gui/test_overlay_key_undo.py).
import NatronGuiTest
from natrontest import *

SMALL = "net.natron.test.ManyKeysSmall"
COUNT = 3
require_plugin(GENERATOR)
require_plugin(SMALL)


def stack(node):
    """The index and the commands of the undo stack of the settings panel of node."""
    s = NatronGuiTest.getUndoStack(node)
    return s["index"], s["commands"]


gen = app.createNode(GENERATOR)
node = app.createNode(SMALL)
check(node is not None, "createNode(%s) failed" % SMALL)
check(node.connectInput(0, gen), "the input of %s was connected already" % SMALL)
node.getParam("count").setValue(COUNT)  # from Python: not on the undo stack
open_settings_panel(node)
params = [node.getParam("p%d" % i) for i in range(COUNT)]
v = app.getViewer("Viewer1")


def keys():
    """The frames of the keys of the parameters, for each (parameter, dimension)."""
    return sorted(set(tuple(p.getKeyTime(i, d)[1] for i in range(p.getNumKeys(d))) for p in params for d in range(2)))


def press_set_key():
    """A click on the push button "setKey" in the settings panel."""
    buttons = param_widgets("setKey", "QPushButton")  # Natron::Button has no Q_OBJECT
    check(len(buttons) == 1, "setKey: %d buttons" % len(buttons))
    b = buttons[0]
    b.setObjectName("b_setKey")
    click(b.objectName(), b.width() / 2.0, b.height() / 2.0)
    wait_idle()


index0, commands0 = stack(node)
for frame in (1, 10):
    v.seek(frame)
    wait_idle()
    press_set_key()
print("after Set Key at frames 1 and 10: %r, panel %r" % (keys(), stack(node)))
check(keys() == [(1.0, 10.0)], "Set Key at frames 1 and 10 set the keys %r" % (keys(),))
check(stack(node)[0] == index0 + 2, "Set Key at frames 1 and 10: the panel %r, not two more steps than %r"
      % (stack(node), (index0, commands0)))
undo(node.getScriptName())
check(keys() == [(1.0,)], "one undo of Set Key at frame 10 left the keys %r, not those of frame 1" % (keys(),))
undo(node.getScriptName())
check(keys() == [()], "the undo of Set Key at frame 1 left the keys %r" % (keys(),))
redo(node.getScriptName())
redo(node.getScriptName())
check(keys() == [(1.0, 10.0)], "the redos gave the keys %r" % (keys(),))
