# Node Graph (#2316, https://github.com/NatronGitHub/Natron/issues/2316): dropping a node onto a connection with
# Ctrl held inserts it there, Ctrl+Shift+X extracts it again (its neighbours are reconnected), each with its undo
# and redo; Ctrl+click on a node opens its settings panel; Ctrl+F finds a node by its name and selects it; Shift+X
# switches the first two inputs of a node.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

QtCore, QtGui, QtWidgets = qt_modules()


def dot(name, x, y):
    n = app.createNode(DOT)
    n.setScriptName(name)
    n.setLabel(name)
    n.setPosition(x, y)
    return n


def input_name(node, i):
    inp = node.getInput(i)
    return None if inp is None else inp.getScriptName()


def check_chain(expected, what):
    """expected: the script names from the top, each the input of the next one."""
    for up, down in zip(expected, expected[1:]):
        got = input_name(app.getNode(down), 0)
        check(got == up, "%s: the input of %s is %r, not %r" % (what, down, got, up))


a = dot("A", 0, 0)
b = dot("B", 0, 400)
c = dot("C", 400, 200)
b.connectInput(0, a)
app.clearSelection()
wait_idle()

# Ctrl+drag C onto the middle of the connection A -> B (Ctrl shows the connection hints): it is inserted, A -> C -> B
(x1, y1), (x2, y2) = node_center(a), node_center(b)  # the connection goes from centre to centre
mx, my = (x1 + x2) / 2.0, (y1 + y2) / 2.0
x0, y0 = node_center(c)
NatronGuiTest.drag("NodeGraph", x0, y0, mx, my, steps=20, modifiers="Ctrl")
wait_idle()
check_chain(["A", "C", "B"], "dropping C on A -> B")
undo()  # the insertion
check(c.getInput(0) is None and input_name(b, 0) == "A", "undo of the insertion: C<-%r, B<-%r" % (input_name(c, 0),
      input_name(b, 0)))
redo()
check_chain(["A", "C", "B"], "redo of the insertion")

# Ctrl+Shift+X extracts the selected node: A -> B again, C alone
app.selectNode(c, True)
NatronGuiTest.sendKey("NodeGraph", "Ctrl+Shift+X")
wait_idle()
check(input_name(b, 0) == "A" and c.getInput(0) is None, "Ctrl+Shift+X: B<-%r, C<-%r" % (input_name(b, 0),
      input_name(c, 0)))
undo()
check_chain(["A", "C", "B"], "undo of the extraction")

# Ctrl+click opens the settings panel of a node (as a double click)
def panel_shown(node):
    return len(find_widgets(lambda w: w.metaObject().className() == "Natron::NodeSettingsPanel"
                            and w.objectName() == node.getScriptName() and w.isVisible())) == 1


def dope_sheet_names():
    """The names that the Dope Sheet lists (its nodes and their parameters)."""
    names = []
    for view in find_widgets(lambda w: w.metaObject().className() == "Natron::HierarchyView"):
        items = [view.topLevelItem(i) for i in range(view.topLevelItemCount())]
        while items:
            item = items.pop()
            names.append(item.text(0))
            items += [item.child(i) for i in range(item.childCount())]
    return names


# Return on a Dot, which has no settings panel, opens nothing, and the Dope Sheet does not list the Dot: when it
# had a parameter that can be animated, the Dope Sheet listed it, and read the parameters of its missing panel
# (an assertion failed in the builds with assertions)
check(a.getPluginID() == DOT, "A is not a Dot: %s" % a.getPluginID())
a.createDoubleParam("amount", "Amount")
app.clearSelection()
app.selectNode(a, True)
NatronGuiTest.sendKey("NodeGraph", "Return")
wait_idle()
check(not panel_shown(a), "Return opened a settings panel for the Dot")
check(a.getLabel() not in dope_sheet_names(), "the Dope Sheet lists the Dot: %r" % dope_sheet_names())

gen = app.createNode(GENERATOR)  # a Dot has no settings panel
gen.setPosition(800, 0)
wait_idle()
check(not panel_shown(gen), "the panel of the generator is open before the click")
click("NodeGraph", *node_center(gen), modifiers="Ctrl")
check(panel_shown(gen), "Ctrl+click did not open the panel of the generator")

# Ctrl+F: the find dialog (a popup) selects the node whose name is typed
found = []


def find_c(title, text, class_name):
    check(class_name == "Natron::FindNodeDialog", "Ctrl+F opened a %s" % class_name)
    dialog = QtWidgets.QApplication.activePopupWidget()
    check(dialog is not None, "no find dialog")
    fields = [w for w in dialog.findChildren(QtWidgets.QLineEdit) if w.isVisible()]
    check(len(fields) == 1, "the field of the find dialog: %d" % len(fields))
    type_text(fields[0], "C")
    found.append(selected_names())
    press_key(fields[0], "Escape")  # closes the dialog
    return None


app.clearSelection()
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers([find_c])
NatronGuiTest.sendKey("NodeGraph", "Ctrl+F")
wait_idle()
check(found == [["C"]], "typing C in the find dialog: selection %r (dialogs %r)" % (found,
      NatronGuiTest.getDialogLog()))
check(selected_names() == ["C"], "C is not selected after the find dialog: %r" % selected_names())

# Shift+X switches the first two inputs of the selected node (a Merge of openfx-misc, when it is there)
MERGE = "net.sf.openfx.MergePlugin"
if MERGE in natron.getPluginIDs():
    merge = app.createNode(MERGE)
    merge.setPosition(400, 600)
    merge.connectInput(0, a)
    merge.connectInput(1, c)
    wait_idle()
    app.selectNode(merge, True)
    NatronGuiTest.sendKey("NodeGraph", "Shift+X")
    wait_idle()
    check(input_name(merge, 0) == "C" and input_name(merge, 1) == "A",
          "Shift+X: the inputs of the Merge are %r, %r" % (input_name(merge, 0), input_name(merge, 1)))
else:
    print("no %s: Shift+X is not tested" % MERGE)
