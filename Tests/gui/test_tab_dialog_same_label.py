# Node Graph, Tab dialog (#2972, https://github.com/NatronGitHub/Natron/issues/2972): plug-ins with the same label in
# subgroups of one top-level group (net.natron.test.SameLabelA and SameLabelC in Other/Test/A, SameLabelB in
# Other/Test/B) used to get the same entry, "SameLabel  [Other]", and every one of these entries created the first
# plug-in. The colliding entries now show their whole grouping, or their plug-in ID where the grouping is the same
# too (A and C); each entry creates its own plug-in, and the entries that collide with no other keep their names
# ("<label>  [<top-level group>]").
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

SAME_A = "net.natron.test.SameLabelA"
SAME_B = "net.natron.test.SameLabelB"
SAME_C = "net.natron.test.SameLabelC"
EXPECTED = {"SameLabel  [%s]" % SAME_A: SAME_A, "SameLabel  [Other/Test/B]": SAME_B, "SameLabel  [%s]" % SAME_C: SAME_C}
for plugin_id in (SAME_A, SAME_B, SAME_C):
    require_plugin(plugin_id)


def visible_widget(name):
    for w in all_widgets():
        if w.objectName() == name and w.isVisible():
            return w
    return None


def open_dialog(query):
    """Open the Tab dialog, type query; return the completions listed, in their order."""
    click("NodeGraph", 300, 300)
    NatronGuiTest.sendKey("NodeGraph", "Tab")
    wait_idle()
    dialog = visible_widget("nodeCreationDialog")
    check(dialog is not None, "Tab did not open the node creation dialog")
    NatronGuiTest.sendKey("NodeCreationDialogLineEdit", ", ".join(query))
    wait_idle()
    lists = [w for w in dialog.findChildren(QtWidgets.QListView) if w.isVisible()]
    check(len(lists) == 1, "the completions of the Tab dialog: %d lists" % len(lists))
    model = lists[0].model()
    return [model.index(row, 0).data() for row in range(model.rowCount())]


def close_dialog():
    NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Escape")
    wait_idle()
    check(visible_widget("nodeCreationDialog") is None, "Escape did not close the node creation dialog")


def create(query, row):
    """Create the plug-in of the completion at row (Down row + 1 times, then Return); return its plug-in ID."""
    names = open_dialog(query)
    before = set(n.getScriptName() for n in app.getChildren())
    NatronGuiTest.sendKey("NodeCreationDialogLineEdit", ", ".join(["Down"] * (row + 1) + ["Return"]))
    wait_idle()
    check(visible_widget("nodeCreationDialog") is None, "Return did not close the node creation dialog")
    created = [n for n in app.getChildren() if n.getScriptName() not in before]
    check(len(created) == 1, "%s created %d nodes" % (names[row], len(created)))
    return created[0].getPluginID()


# the labels equal to the query come first (then the labels that contain its letters)
names = open_dialog("SameLabel")
close_dialog()
check(sorted(names[:len(EXPECTED)]) == sorted(EXPECTED), "the completions of SameLabel: %r" % names)
check(not [name for name in names[len(EXPECTED):] if name.startswith("SameLabel  [")],
      "more SameLabel completions: %r" % names)
created = [create("SameLabel", row) for row in range(len(EXPECTED))]
expected = [EXPECTED[name] for name in names[:len(EXPECTED)]]
check(created == expected, "the entries %r created %r, not %r" % (names[:len(EXPECTED)], created, expected))

# the next opening of the dialog shows the entry of the plug-in created last, its whole name: Return creates it again
click("NodeGraph", 300, 300)
NatronGuiTest.sendKey("NodeGraph", "Tab")
wait_idle()
edit = visible_widget("NodeCreationDialogLineEdit")
check(edit is not None, "Tab did not open the node creation dialog")
last = names[len(EXPECTED) - 1]
check(edit.text() == last, "the dialog opened with %r, not %r" % (edit.text(), last))
before = set(n.getScriptName() for n in app.getChildren())
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Return")
wait_idle()
again = [n.getPluginID() for n in app.getChildren() if n.getScriptName() not in before]
check(again == [EXPECTED[last]], "Return on %r created %r" % (last, again))

# an entry that collides with no other keeps its name
names = open_dialog("Dot")
close_dialog()
check("Dot  [Other]" in names, "the completions of Dot: %r" % names)
