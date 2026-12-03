# The viewer interface of a node (its toolbar and its row of parameters in each viewer) is deleted with the node.
# Its widgets used to stay alive, hidden, until the viewer was closed: deleting nodes left their tool
# buttons and parameter widgets behind. This test fails if the widgets of a deleted node's interface still exist.
# It also checks that undoing the deletion of a node whose settings panel is closed does not show its interface in
# place of the one of a node whose panel is open.
# https://github.com/NatronGitHub/Natron/pull/2314
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

ROTOPAINT = "fr.inria.built-in.RotoPaint"
require_plugin(GENERATOR)
# the items of a RotoPaint are made of openfx-misc nodes
require_plugin("net.sf.openfx.MergePlugin")
require_plugin("net.sf.openfx.RotoPlugin")


def tool_buttons():
    """The tool buttons of all the viewer interfaces that exist, shown or not."""
    return [w for w in QtWidgets.QApplication.allWidgets() if w.metaObject().className().endswith("ViewerToolButton")]


def interface_rows():
    """The rows of parameters of all the viewer interfaces that exist, shown or not."""
    return [w for w in QtWidgets.QApplication.allWidgets() if w.metaObject().className().endswith("ColoredFrame")]


def shown_interface_labels(nodes):
    """The labels of the nodes whose rows of parameters are shown in the viewers, sorted."""
    names = set(n.getLabel() for n in nodes)
    rows = [w for w in interface_rows() if not w.isHidden()]
    labels = [w for w in QtWidgets.QApplication.allWidgets()
              if w.metaObject().className().endswith("Label") and w.text() in names]
    return sorted(label.text() for label in labels for row in rows if row.isAncestorOf(label))


viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
viewer2 = app.createNode("fr.inria.built-in.Viewer")
check(viewer2 is not None, "no second viewer")
wait_idle()
rows0 = len(interface_rows())

# the interface of a node is created in the two viewers when its panel is opened, and deleted with the node
r = app.createNode(ROTOPAINT)
check(r is not None, "createNode(%s) failed" % ROTOPAINT)
r.connectInput(0, gen)
viewer.connectInput(0, r)
open_settings_panel(r)
check(len(tool_buttons()) > 0, "no tool button after the settings panel of %s was opened" % r.getScriptName())
check(len(interface_rows()) == rows0 + 2, "%d rows of parameters for one node in two viewers, expected %d"
      % (len(interface_rows()), rows0 + 2))
r.destroy()
wait_idle()
check(len(tool_buttons()) == 0, "%d tool buttons are left after the node was deleted" % len(tool_buttons()))
check(len(interface_rows()) == rows0, "%d rows of parameters are left after the node was deleted, expected %d"
      % (len(interface_rows()), rows0))

# undoing the deletion of a node whose panel is closed: the viewers keep the interface of the node whose panel is
# open, and the interface of the restored node is not created
shown = app.createNode(ROTOPAINT)
shown.connectInput(0, gen)
closed = app.createNode(ROTOPAINT)
closed.connectInput(0, gen)
open_settings_panel(shown)
n_buttons = len(tool_buttons())
check(shown_interface_labels([shown, closed]) == [shown.getLabel()] * 2, "the viewers show the interfaces of %r, "
      "expected %s" % (shown_interface_labels([shown, closed]), shown.getLabel()))
app.clearSelection()
app.selectNode(closed, True)
NatronGuiTest.sendKey("NodeGraph", "Backspace")
wait_idle()
app.undo()
wait_idle()
check(shown_interface_labels([shown, closed]) == [shown.getLabel()] * 2, "after the undo of the deletion of %s, whose "
      "panel is closed, the viewers show the interfaces of %r, expected %s"
      % (closed.getLabel(), shown_interface_labels([shown, closed]), shown.getLabel()))
check(len(tool_buttons()) == n_buttons, "%d tool buttons after the undo, expected %d"
      % (len(tool_buttons()), n_buttons))
print("viewer interface: deleted with its node, not shown by the undo of a deletion with the panel closed")
