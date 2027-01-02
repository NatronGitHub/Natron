# Properties panel (#2316, https://github.com/NatronGitHub/Natron/issues/2316): a parametric parameter (the curves
# of e.g. ColorCorrect's Ranges or ColorLookup) edited in its settings panel as the user does:
# - in its curve view, Ctrl+A selects the control points and Backspace deletes them, and a double click on the curve
#   adds a control point there; each is one undo step of the curve view (Ctrl+Z and the redo key in the view);
# - the Reset button gives the curves selected in the list next to the view their default shape, in one undo step of
#   the panel: one curve, all of them, and two of three, the other one keeping its shape. A regression test: the reset
#   could not be undone (KnobGuiParametric::resetSelectedCurves() reset the curves without an undo command).
import NatronGuiTest
from natrontest import *
from natronpanes import name_for_events

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode("fr.inria.built-in.Group")
check(node is not None, "createNode(Group) failed")
panel = node.getScriptName()
param = node.createParametricParam("tCurves", "Curves", 2)
for dim in range(2):
    param.addControlPoint(dim, 0.0, 0.0)
    param.addControlPoint(dim, 1.0, 1.0)
param.setDefaultCurvesFromCurrentCurves()
param.addControlPoint(0, 0.5, 0.8)  # the edited curve 0; curve 1 keeps its default shape
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")


def points(dim=0):
    """The (position, value) of the control points of curve dim, rounded."""
    out = []
    for i in range(param.getNControlPoints(dim)):
        status, x, y, left, right = param.getNthControlPoint(dim, i)
        out.append((round(x, 3), round(y, 3)))
    return out


def widget_of(class_name, cls=None):
    found = [w for w in param_widgets("tCurves") if w.metaObject().className() == class_name
             or (cls is not None and isinstance(w, cls))]
    check(len(found) == 1, "%s widgets of the parameter: %d" % (class_name, len(found)))
    return found[0]


def select_rows(tree, rows):
    """Selects the top-level rows numbered rows of tree (the list of curves), through its selection model: no
    QTreeWidgetItem wrapper (see tree_rows())."""
    tree.clearSelection()
    for row in rows:
        tree.selectionModel().select(tree.model().index(row, 0), QtCore.QItemSelectionModel.Select
                                     | QtCore.QItemSelectionModel.Rows)


view = name_for_events(widget_of("Natron::CurveWidget"), "ParametricCurves")
edited = points()
default = points(1)
check(edited == [(0.0, 0.0), (0.5, 0.8), (1.0, 1.0)], "the edited curve: %r" % edited)


def view_undo_redo():
    return (lambda: (NatronGuiTest.sendKey(view, "Ctrl+Z"), wait_idle()),
            lambda: (NatronGuiTest.sendKey(view, redo_shortcut()), wait_idle()))


# Ctrl+A and Backspace in the view: all the control points of the shown curves are deleted, in one undo step
NatronGuiTest.sendKey(view, "Ctrl+A")
NatronGuiTest.sendKey(view, "Backspace")
wait_idle()
check(points() == [] and points(1) == [], "Ctrl+A and Backspace left %r and %r" % (points(), points(1)))
check_undo_redo(lambda: (points(), points(1)), (edited, default), ([], []), "the deletion of the control points",
                view_undo_redo(), stack=None)
NatronGuiTest.sendKey(view, "Ctrl+Z")
wait_idle()
check(points() == edited, "the curve after the undo: %r" % points())

# a double click on the curve (the view frames the curves: its centre is on the diagonal of curve 1, and curve 0 is
# above it there) adds a control point to the curve under the pointer
view_widget = widget_of("Natron::CurveWidget")
double_click(view, view_widget.width() / 2, view_widget.height() / 2)
added = points(1)
check(len(added) == len(default) + 1, "the double click on the curve gave %r" % added)
check(points() == edited, "the double click changed the other curve: %r" % points())
check_undo_redo(lambda: points(1), default, added, "the control point added by a double click", view_undo_redo(),
                stack=None)
NatronGuiTest.sendKey(view, "Ctrl+Z")
wait_idle()
check(points(1) == default, "the curve after the undo: %r" % points(1))

# Reset: the selected curve (0, the first row of the list) gets its default shape, in one undo step of the panel
tree = widget_of("QTreeWidget")
select_rows(tree, (0,))
wait_idle()
reset = [w for w in param_widgets("tCurves") if isinstance(w, QtWidgets.QAbstractButton) and w.text() == "Reset"]
check(len(reset) == 1, "Reset buttons: %d" % len(reset))
before = undo_index(panel)
reset[0].click()
wait_idle()
check(points() == default, "Reset gave the curve %r, not its default %r" % (points(), default))
check(undo_index(panel) == before + 1, "Reset added %d commands to the panel's undo stack"
      % (undo_index(panel) - before))
check_undo_redo(points, edited, default, "Reset", panel, undo_again=True)

# Reset of all the curves (both rows selected)
param.addControlPoint(1, 0.5, 0.2)
edited1 = points(1)


def both():
    """The control points of the two curves of tCurves."""
    return (points(), points(1))


select_rows(tree, (0, 1))
wait_idle()
before = undo_index(panel)
reset[0].click()
wait_idle()
check(both() == (default, default), "Reset of all the curves gave %r" % (both(),))
check(undo_index(panel) == before + 1, "Reset of all the curves added %d commands to the panel's undo stack"
      % (undo_index(panel) - before))
check_undo_redo(both, (edited, edited1), (default, default), "Reset of all the curves", panel, undo_again=True)

# Reset of two curves of three (rows 0 and 2): curve 1 keeps its shape
node3 = app.createNode("fr.inria.built-in.Group")
panel3 = node3.getScriptName()
param3 = node3.createParametricParam("tCurves3", "Curves3", 3)
for dim in range(3):
    param3.addControlPoint(dim, 0.0, 0.0)
    param3.addControlPoint(dim, 1.0, 1.0)
param3.setDefaultCurvesFromCurrentCurves()
for dim in range(3):
    param3.addControlPoint(dim, 0.5, 0.1 + 0.3 * dim)
node3.refreshUserParamsGUI()
open_settings_panel(node3)
click_page(node3, "User")


def points3():
    """The control points of the three curves of tCurves3."""
    return [[(round(x, 3), round(y, 3)) for status, x, y, left, right
             in (param3.getNthControlPoint(dim, i) for i in range(param3.getNControlPoints(dim)))] for dim in range(3)]


edited3 = points3()
default3 = [[(0.0, 0.0), (1.0, 1.0)]] * 3
check(all(len(c) == 3 for c in edited3), "the edited curves of tCurves3: %r" % edited3)
trees3 = [w for w in param_widgets("tCurves3") if isinstance(w, QtWidgets.QTreeWidget)]
resets3 = [w for w in param_widgets("tCurves3") if isinstance(w, QtWidgets.QAbstractButton) and w.text() == "Reset"]
check(len(trees3) == 1 and len(resets3) == 1, "tCurves3: %d lists, %d Reset buttons" % (len(trees3), len(resets3)))
select_rows(trees3[0], (0, 2))
wait_idle()
before = undo_index(panel3)
resets3[0].click()
wait_idle()
reset3 = [default3[0], edited3[1], default3[2]]
check(points3() == reset3, "Reset of curves 0 and 2 gave %r, not %r" % (points3(), reset3))
check(undo_index(panel3) == before + 1, "Reset of two curves added %d commands to the panel's undo stack"
      % (undo_index(panel3) - before))
check_undo_redo(points3, edited3, reset3, "Reset of two curves", panel3, undo_again=True)
