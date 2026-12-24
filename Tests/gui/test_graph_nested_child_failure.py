# Node Graph (#2822, https://github.com/NatronGitHub/Natron/issues/2822): a node inside a group inside the nodes of a
# command that can't be created makes the command do what it does when one of its own nodes can't be created, instead
# of making that group without the node. Group From Selection (Ctrl+G) and Expand Group (Ctrl+Alt+G) change nothing and
# add no undo step (#2794, #2799), when the create-instance action of the node fails; a paste (Ctrl+V) of a group whose
# inner group has a node of a missing plug-in pastes nothing and shows the "Paste error" dialog (#2294).
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

GROUP = "fr.inria.built-in.Group"
ACTION_STATUS = "net.natron.test.ActionStatus"  # its actions return the status a test chose (Tests/OfxTestPlugin)
MISSING = "net.natron.test.NoSuchPlugin"
kOfxStatFailed = 1

require_plugin(ACTION_STATUS)
require_plugin(GENERATOR)


def nested(x, plugin):
    """A group at x, with a group inside it, with a node of plugin inside that one: (outer, inner, node)."""
    outer = app.createNode(GROUP)
    check(outer is not None, "createNode(Group) failed")
    outer.setPosition(x, 0)
    inner = app.createNode(GROUP, -1, outer)
    check(inner is not None, "createNode(Group) in %s failed" % outer.getScriptName())
    node = app.createNode(plugin, -1, inner)
    check(node is not None, "createNode(%s) in %s failed" % (plugin, inner.getScriptName()))
    wait_idle()
    return outer, inner, node


def names(group):
    return sorted(n.getScriptName() for n in group.getChildren())


def done_steps():
    return app.getUndoHistory()[:app.getUndoIndex()]


def run_failing(key, answers):
    """Sends key with the create-instance action of ActionStatus failing; returns the dialogs shown."""
    set_test_plugin_counter("ActionStatus.status.createInstance", kOfxStatFailed)
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(answers)
    try:
        NatronGuiTest.sendKey("NodeGraph", key)
        wait_idle()
    finally:
        set_test_plugin_counter("ActionStatus.status.createInstance", 0)
        NatronGuiTest.setDialogAnswers([])
    return NatronGuiTest.getDialogLog()


def check_unchanged(what, outer, inner, top_before, outer_before, inner_before, done):
    check(names(app) == top_before, "%s: the nodes %r, before %r" % (what, names(app), top_before))
    check(names(outer) == outer_before, "%s: the outer group %r, before %r" % (what, names(outer), outer_before))
    check(names(inner) == inner_before, "%s: the inner group %r, before %r" % (what, names(inner), inner_before))
    check(done_steps() == done and app.getUndoIndex() == len(done), "%s added an undo step: %r" % (what, done_steps()))


# Ctrl+G of a group whose inner group has a node that can't be copied: no group is made
outer, inner, failing = nested(0, ACTION_STATUS)
top_before, outer_before, inner_before, done = names(app), names(outer), names(inner), done_steps()
app.setSelection([outer])
log = run_failing("Ctrl+G", ["ok"])
check(len(log) == 1 and log[0]["type"] == "dialog", "Ctrl+G with a failed copy inside: the dialogs %r" % log)
check_unchanged("Ctrl+G with a failed copy inside", outer, inner, top_before, outer_before, inner_before, done)

# Ctrl+Alt+G of that group: its inner group can't be pasted out of it, with the node inside it
app.setSelection([outer])
log = run_failing("Ctrl+Alt+G", ["ok"])
check(len(log) == 1 and log[0]["type"] == "dialog", "Ctrl+Alt+G with a failed paste inside: the dialogs %r" % log)
check_unchanged("Ctrl+Alt+G with a failed paste inside", outer, inner, top_before, outer_before, inner_before, done)

# Ctrl+V of a group whose inner group has a node of a missing plug-in: nothing is pasted
outer2, inner2, gen = nested(300, GENERATOR)
app.setSelection([outer2])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+C")
wait_idle()
clipboard = QtWidgets.QApplication.clipboard()
text = clipboard.text()
check(GENERATOR in text, "the copied group is not in the clipboard as text")
clipboard.setText(text.replace(GENERATOR, MISSING))
wait_idle()
top_before, done = names(app), done_steps()
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["ok"])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
wait_idle()
NatronGuiTest.setDialogAnswers([])
log = NatronGuiTest.getDialogLog()
check(len(log) == 1 and log[0]["title"] == "Paste error" and MISSING in log[0]["text"], "Ctrl+V: the dialogs %r" % log)
check(names(app) == top_before, "Ctrl+V of a group with a missing plug-in inside: the nodes %r, before %r" % (names(app), top_before))
check(done_steps() == done and app.getUndoIndex() == len(done), "Ctrl+V added an undo step: %r" % done_steps())
