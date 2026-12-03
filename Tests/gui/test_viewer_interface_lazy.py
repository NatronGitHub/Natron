# The viewer interface of a node (the toolbar and the row of parameters that a Roto, RotoPaint or Tracker node
# puts in the viewer) is created in each viewer when it is first shown there, that is when the settings panel of
# the node is open. It was created for each such node in each viewer when the node or the viewer was created,
# shown or not: a project with 70 Roto nodes and 16 viewers created 1100 toolbars when it was loaded, which took
# minutes. This test fails if the interfaces are created before they are shown.
# https://github.com/NatronGitHub/Natron/pull/2314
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


def toolbars():
    """The toolbars of the viewer interfaces (found through allWidgets(), not parentWidget(), whose temporary
    wrapper invalidates its children's in PySide2)."""
    buttons = tool_buttons()
    return [w for w in QtWidgets.QApplication.allWidgets()
            if isinstance(w, QtWidgets.QToolBar) and any(w.isAncestorOf(b) for b in buttons)]


def shown_toolbars():
    return [w for w in toolbars() if not w.isHidden()]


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

# the first panel again: nothing is created twice
open_settings_panel(rotos[0])
check(len(tool_buttons()) == 2 * per_node, "%d tool buttons after the first panel was selected again, expected %d"
      % (len(tool_buttons()), 2 * per_node))
check(len(shown_toolbars()) == 2, "%d toolbars are shown after the first panel was selected again, expected 2"
      % len(shown_toolbars()))
print("viewer interface: %d tool buttons per node in two viewers, created on demand" % per_node)
