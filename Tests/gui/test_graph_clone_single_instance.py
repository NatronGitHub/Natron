# #2702: cloning a single-instance OFX plug-in must not crash when the second instance cannot be created.
# Alt+K (Clone Nodes) used to dereference a null NodeGui from pasteNode().
import NatronGuiTest
from natrontest import *

SINGLE = "net.natron.test.SingleInstance"
require_plugin(SINGLE)

node = app.createNode(SINGLE)
check(node is not None, "createNode(%s) failed" % SINGLE)
name = node.getScriptName()
label = node.getLabel()
check(test_plugin_counter("SingleInstance.live") == 1, "live instances: %d" % test_plugin_counter("SingleInstance.live"))

# A second createNode is refused (Engine path); Clone Nodes must refuse without crashing (GUI path).
second = app.createNode(SINGLE)
check(second is None, "a second single-instance node was created")

NatronGuiTest.clearDialogLog()
app.clearSelection()
app.selectNode(node, True)
known = app.getChildren()
NatronGuiTest.sendKey("NodeGraph", "Alt+K")
wait_idle()

clones = [n for n in app.getChildren() if n.getScriptName() not in set(k.getScriptName() for k in known)]
check(len(clones) == 0, "Alt+K created clone(s) of a single-instance plug-in: %r" % [n.getScriptName() for n in clones])
check(app.getNode(name) is not None, "the original node disappeared after a failed clone")
check(test_plugin_counter("SingleInstance.live") == 1, "live instances after clone: %d" % test_plugin_counter("SingleInstance.live"))

# An error dialog reports the failed clone (message lists the node label).
dialogs = NatronGuiTest.getDialogLog()
check(any(d.get("type") == "dialog" and "could not be cloned" in d.get("text", "").lower() and label in d.get("text", "")
          for d in dialogs),
      "no Clone error dialog after a failed clone: %r" % dialogs)
