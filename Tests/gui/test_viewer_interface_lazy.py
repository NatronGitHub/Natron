# The viewer interface of a node (the toolbar and the row of parameters that a Roto, RotoPaint or Tracker node
# puts in the viewer) is created in each viewer when it is first shown there, that is when the settings panel of
# the node is open. It was created for each such node in each viewer when the node or the viewer was created,
# shown or not: a project with 70 Roto nodes and 16 viewers created 1100 toolbars when it was loaded, which took
# minutes. This test fails if the interfaces are created before they are shown. It also checks that an interface
# created after the tool of its node was chosen in another viewer shows that tool, and that undoing the deletion
# of the node shows its interface again.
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
    return [w for w in all_widgets() if w.metaObject().className().endswith("ViewerToolButton")]


def toolbars():
    """The toolbars of the viewer interfaces (found through allWidgets(), not parentWidget(), whose temporary
    wrapper invalidates its children's in PySide2)."""
    buttons = tool_buttons()
    return [w for w in all_widgets()
            if isinstance(w, QtWidgets.QToolBar) and any(w.isAncestorOf(b) for b in buttons)]


def shown_toolbars():
    """The toolbars shown in their viewer: neither they nor the scroll area that holds them hidden (isVisibleTo() their
    ViewerTab, not isVisible(): the second viewer is in a tab that is not the current one)."""
    tabs = [w for w in all_widgets() if w.metaObject().className().endswith("ViewerTab")]
    return [w for w in toolbars() if any(tab.isAncestorOf(w) and w.isVisibleTo(tab) for tab in tabs)]


def shown_interface_labels():
    """The node labels of the rows of parameters shown in the viewers, sorted."""
    names = set(r.getLabel() for r in rotos)
    rows = [w for w in all_widgets()
            if w.metaObject().className().endswith("ColoredFrame") and not w.isHidden()]
    labels = [w for w in all_widgets()
              if w.metaObject().className().endswith("Label") and w.text() in names]
    return sorted(label.text() for label in labels for row in rows if row.isAncestorOf(label))


def selected_tool(bar):
    """The (role, tool) of the selected tool of a toolbar: the default action of its pressed button."""
    down = [b for b in tool_buttons() if bar.isAncestorOf(b) and b.isDown()]
    check(len(down) == 1, "%d tool buttons are pressed in a toolbar, expected 1" % len(down))
    action = down[0].defaultAction()
    check(action is not None, "the pressed tool button has no default action")
    return tuple(action.data())


viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
rotos = []
for i in range(3):
    r = app.createNode(ROTOPAINT)
    check(r is not None, "createNode(%s) failed" % ROTOPAINT)
    r.connectInput(0, gen)
    rotos.append(r)
viewer.connectInput(0, rotos[0])
# a viewer created after the nodes
viewer2 = app.createNode("fr.inria.built-in.Viewer")
check(viewer2 is not None, "no second viewer")
viewer2.connectInput(0, rotos[1])
# and a node created after the viewers
r = app.createNode(ROTOPAINT)
r.connectInput(0, gen)
rotos.append(r)
wait_idle()

# app.createNode() does not open the settings panels: no interface is shown, so none is created
check(len(tool_buttons()) == 0, "%d tool buttons exist though no settings panel is open" % len(tool_buttons()))

# the first panel: the interface of this node is created in the two viewers, and shown
open_settings_panel(rotos[0])
per_node = len(tool_buttons())
check(per_node > 0, "no tool button after the settings panel of %s was opened" % rotos[0].getScriptName())
check(per_node % 2 == 0, "%d tool buttons for one node in two viewers" % per_node)
check(len(toolbars()) == 2, "%d toolbars for one node in two viewers" % len(toolbars()))
check(len(shown_toolbars()) == 2, "%d of the 2 toolbars are shown" % len(shown_toolbars()))

# a second panel: one more interface per viewer, which replaces the first one in the viewers
open_settings_panel(rotos[3])
check(len(tool_buttons()) == 2 * per_node, "%d tool buttons with two settings panels open, expected %d"
      % (len(tool_buttons()), 2 * per_node))
check(len(toolbars()) == 4, "%d toolbars with two settings panels open, expected 4" % len(toolbars()))
check(len(shown_toolbars()) == 2, "%d toolbars are shown with two settings panels open, expected 2"
      % len(shown_toolbars()))
check(shown_interface_labels() == [rotos[3].getLabel()] * 2, "the viewers show the interfaces of %r, expected %s"
      % (shown_interface_labels(), rotos[3].getLabel()))

# the first panel again: nothing is created twice
open_settings_panel(rotos[0])
check(len(tool_buttons()) == 2 * per_node, "%d tool buttons after the first panel was selected again, expected %d"
      % (len(tool_buttons()), 2 * per_node))
check(len(shown_toolbars()) == 2, "%d toolbars are shown after the first panel was selected again, expected 2"
      % len(shown_toolbars()))
check(shown_interface_labels() == [rotos[0].getLabel()] * 2, "the viewers show the interfaces of %r, expected %s"
      % (shown_interface_labels(), rotos[0].getLabel()))

# a tool of another role chosen in one viewer: the toolbar of the node in the other viewer follows
bar = shown_toolbars()[0]
before = selected_tool(bar)
actions = [a for b in tool_buttons() if bar.isAncestorOf(b) for a in b.actions()
           if len(tuple(a.data())) == 2 and tuple(a.data())[0] != before[0]]
check(actions, "no tool of a role other than %r in the toolbar" % (before[0],))
tool = tuple(actions[0].data())
actions[0].trigger()
wait_idle()
check([selected_tool(b) for b in shown_toolbars()] == [tool] * 2, "the shown toolbars select %r after %r was chosen"
      % ([selected_tool(b) for b in shown_toolbars()], tool))

# a viewer created now creates the interface of the node, whose panel is open: it shows the chosen tool, which only
# the parameters of the node remember
viewer3 = app.createNode("fr.inria.built-in.Viewer")
check(viewer3 is not None, "no third viewer")
wait_idle()
check(len(tool_buttons()) == 3 * per_node, "%d tool buttons after a third viewer, expected %d"
      % (len(tool_buttons()), 3 * per_node))
check(shown_interface_labels() == [rotos[0].getLabel()] * 3, "the three viewers show the interfaces of %r, expected %s"
      % (shown_interface_labels(), rotos[0].getLabel()))
check([selected_tool(b) for b in shown_toolbars()] == [tool] * 3, "the shown toolbars select %r, expected %r"
      % ([selected_tool(b) for b in shown_toolbars()], tool))

# the deletion of the node (it closes its panel and removes its interface from the viewers), then its undo
app.clearSelection()
app.selectNode(rotos[0], True)
NatronGuiTest.sendKey("NodeGraph", "Backspace")
wait_idle()
check(rotos[0].getLabel() not in shown_interface_labels(), "the viewers show the interface of the deleted node")
app.undo()
wait_idle()
check(shown_interface_labels() == [rotos[0].getLabel()] * 3, "after the undo, the viewers show the interfaces of %r, "
      "expected %s" % (shown_interface_labels(), rotos[0].getLabel()))
check([selected_tool(b) for b in shown_toolbars()] == [tool] * 3, "after the undo, the shown toolbars select %r, "
      "expected %r" % ([selected_tool(b) for b in shown_toolbars()], tool))
check(len(tool_buttons()) == 3 * per_node, "%d tool buttons after the undo, expected %d (nothing created twice)"
      % (len(tool_buttons()), 3 * per_node))
print("viewer interface: %d tool buttons per node in two viewers, created on demand; tool %r kept" % (per_node, tool))
