# Node Graph: a paste (Ctrl+V) of nodes one of which has a plug-in that is missing shows the "Paste error" dialog and
# pastes nothing: the nodes pasted before the error are removed, and no undo step is added (#2294,
# https://github.com/NatronGitHub/Natron/issues/2294). They stayed in the graph, a Group with its nodes included.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

GROUP = "fr.inria.built-in.Group"
MISSING = "net.natron.test.NoSuchPlugin"

require_plugin(GENERATOR)

dot = app.createNode("fr.inria.built-in.Dot")
dot.setPosition(0, 0)
group = app.createNode(GROUP)
group.setPosition(150, 0)
gen = app.createNode(GENERATOR)
gen.setPosition(300, 0)
wait_idle()

# the clipboard of the three nodes, the generator's plug-in replaced by one that doesn't exist
app.setSelection([dot, group, gen])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+C")
wait_idle()
clipboard = QtWidgets.QApplication.clipboard()
text = clipboard.text()
check(GENERATOR in text, "the copied nodes are not in the clipboard as text")
clipboard.setText(text.replace(GENERATOR, MISSING))
wait_idle()

known = set(n.getScriptName() for n in app.getChildren())
inner = len(group.getChildren())
history = app.getUndoHistory()
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["ok"])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
wait_idle()
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["title"] == "Paste error" and MISSING in log[0]["text"], "the dialogs: %r" % log)
pasted = [n.getScriptName() for n in app.getChildren() if n.getScriptName() not in known]
check(pasted == [], "the paste that failed left the nodes %r" % pasted)
check(app.getUndoHistory() == history, "the paste that failed added an undo step: %r" % app.getUndoHistory()[-1:])
check(len(group.getChildren()) == inner, "the nodes of the group: %d, %d before" % (len(group.getChildren()), inner))

# the same clipboard without the missing plug-in pastes the three nodes, in one undo step
clipboard.setText(text)
wait_idle()
NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
wait_idle()
pasted = [n for n in app.getChildren() if n.getScriptName() not in known]
check(sorted(n.getPluginID() for n in pasted) == sorted(["fr.inria.built-in.Dot", GROUP, GENERATOR]),
      "the paste: %r" % [n.getScriptName() for n in pasted])
check(app.getUndoHistory()[-1] == "Add node(s)", "the undo step of the paste: %r" % app.getUndoHistory()[-1:])
