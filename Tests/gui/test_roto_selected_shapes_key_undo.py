# Regression test for https://github.com/NatronGitHub/Natron/issues/2613: two Roto shapes are selected together, A
# first (the Roto node's Opacity shows A's animation, with keyframes at 1 and 10) and B, which keeps its own Opacity
# (0.7, not animated). An edit of the node's Opacity gives its value to both shapes, and its undo must give B its own
# value back, as the undo of a panel edit does (#2533). These undos left B with the node's former value (A's
# animation):
# - Set expression... and Clear expression, in the menu of the node's Opacity (SetExpressionCommand);
# - a drag of the clip of a group in the Dope Sheet, which moves the keyframes of the nodes inside it, those of a Roto
#   node's parameters too (DSMoveKeysAndNodesCommand).
# After each edit B follows the node; after its undo, A and B have their values again; the redo and a second undo
# change them the same way.
# The issue's own steps, a drag of A's keyframe in the Curve Editor, edit A's parameter, not the node's: B keeps its
# own value through the drag, its undo and its redo. The node's Opacity shows A's moved keyframe at once
# (https://github.com/NatronGitHub/Natron/issues/3142: it kept the curve from before the drag).
# A shape's parameter has no holder, so it can't have an expression: when the node's Opacity gets an expression, the
# selected shapes get its value from the node's parameter, which they follow, and no copy of the expression, which
# Python ran as a function call at each evaluation, also after the shapes were deselected
# (https://github.com/NatronGitHub/Natron/issues/3141; Tests/CMakeLists.txt fails this test on its error message).
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

ROTO = "fr.inria.built-in.Roto"
DS = "dopeSheetEditor"  # the keyframe view of the Dope Sheet: x is a time, y the row y (getTreeItemPosition)
DS_TREE = "DopeSheetHierarchy"
CE = "curveEditor"  # the curves, in curve coordinates (time, value)
CE_TREE = "CurveEditorTree"
FRAMES = (1, 3, 5, 8, 10, 12, 15, 20)

require_plugin("net.sf.openfx.RotoPlugin")
require_plugin(GENERATOR)


def make_shapes(node):
    """Two shapes of the Roto node: A's opacity animated (0.3 at 1, 0.5 at 10), B's 0.7."""
    context = node.getRotoContext()
    a = context.createRectangle(100., 100., 50., 1)
    b = context.createRectangle(200., 100., 50., 1)
    check(a is not None and b is not None, "createRectangle() failed")
    a.getOpacityParam().setValueAtTime(0.3, 1)
    a.getOpacityParam().setValueAtTime(0.5, 10)
    b.getOpacityParam().set(0.7)
    return a, b


def shapes_tree(node):
    """The shape list in the Roto panel of node (open), named for the NatronGuiTest functions."""
    name = "natronTestShapes_" + node.getScriptName()
    panel = settings_panel(node)
    trees = [w for w in panel.findChildren(QtWidgets.QTreeWidget)
             if w.isVisible() and w.parentWidget().metaObject().className() == "Natron::RotoPanel"]
    check(len(trees) == 1, "the shape lists of the Roto panel of %s: %r" % (node.getScriptName(), trees))
    trees[0].setObjectName(name)
    return trees[0]


def select(node, shapes):
    """Select the shapes in the shape list of the Roto panel of node: nothing selected (as a click below the items
    does), then a click on the first shape and a Ctrl+click on each of the others."""
    widget = shapes_tree(node)
    widget.clearSelection()
    wait_idle()
    tree = widget.objectName()
    context = node.getRotoContext()
    layer = context.getBaseLayer().getLabel()
    for i, shape in enumerate(shapes):
        click_tree_item(tree, "%s/%s" % (layer, shape.getLabel()), modifiers="Ctrl" if i else "")
    wait_idle()
    selected = sorted(i.getScriptName() for i in context.getSelectedItems())
    check(selected == sorted(s.getScriptName() for s in shapes), "the selected shapes are %r" % selected)


def values(shape):
    """The opacity of shape at each of FRAMES."""
    p = shape.getOpacityParam()
    return [p.getValueAtTime(t) for t in FRAMES]


def check_no_expression(shapes, what):
    """The parameters of the shapes have no expression (#3141)."""
    for shape in shapes:
        expr = shape.getOpacityParam().getExpression(0)[0]
        check(expr == "", "after %s, the opacity of %s has the expression %r" % (what, shape.getLabel(), expr))


def check_values(a, b, a0, b0, what):
    """After what, the opacities of the shapes A and B are a0 and b0, and the shapes have no expression."""
    check(values(a) == a0, "after %s, A's opacity is %r, not %r" % (what, values(a), a0))
    check(values(b) == b0, "after %s, B's opacity is %r, not its own %r" % (what, values(b), b0))
    check_no_expression((a, b), what)


def check_undo_redo(node, a, b, a0, b0, undo_target, what):
    """After the edit what of the Opacity of node, whose shapes A and B had the opacities a0 and b0: B follows the
    node. The undo (on undo_target) gives each shape its value back, the redo makes B follow the node again, and a
    second undo gives the values back again."""
    opacity = node.getParam("opacity")
    edited = values(b)
    check(edited == [opacity.getValueAtTime(t) for t in FRAMES], "after %s, B does not follow the node" % what)
    check(edited != b0, "%s left B's opacity %r" % (what, edited))
    check_no_expression((a, b), what)
    n = undo_index(undo_target)
    undo(undo_target)
    check(undo_index(undo_target) == n - 1, "the undo of %s undid no command" % what)
    check_values(a, b, a0, b0, "the undo of " + what)
    redo(undo_target)
    check(values(b) == edited, "after the redo of %s, B's opacity is %r, not %r" % (what, values(b), edited))
    check_no_expression((a, b), "the redo of " + what)
    undo(undo_target)
    check(undo_index(undo_target) == n - 1, "the second undo of %s undid no command" % what)
    check_values(a, b, a0, b0, "the second undo of " + what)


def opacity_menu(item):
    """Choose item in the right-click menu of the Opacity field of the open Roto panel."""
    fields = param_widgets("opacity", "SpinBox")
    check(len(fields) == 1, "the Opacity fields of the open panels: %r" % fields)
    NatronGuiTest.clearDialogLog()
    context_menu(fields[0], item)
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["answer"] == item, "the menu of Opacity did not run %r: %r" % (item, log))


roto = app.createNode(ROTO)
check(roto is not None, "createNode(%s) failed" % ROTO)
a, b = make_shapes(roto)
opacity = roto.getParam("opacity")
panel = roto.getScriptName()
open_settings_panel(roto)
select(roto, [a, b])
check(opacity.getNumKeys(0) == 2,
      "the node's Opacity does not show A's animation: %d keyframes" % opacity.getNumKeys(0))
a0, b0 = values(a), values(b)
check(b0 == [0.7] * len(FRAMES) and a0 != b0, "the opacities of A and B are %r and %r" % (a0, b0))

# the issue's steps: a drag of A's keyframe at 10 to 15 in the Curve Editor, A and B selected
show_tab("CurveEditor")
click_tree_item(CE_TREE, "%s/%s/%s" % (roto.getLabel(), a.getLabel(), a.getOpacityParam().getLabel()))
NatronGuiTest.sendKey(CE, "A")  # frame the curve
wait_idle()
n = undo_index(CE)
NatronGuiTest.drag(CE, 10, 0.5, 15, 0.5, steps=10)
wait_idle()
check(undo_index(CE) == n + 1, "the drag is not one undo command: %r" % (NatronGuiTest.getUndoStack(CE),))
moved = values(a)
times = [t for t, _ in key_frames(a.getOpacityParam())]
check(times == [1.0, 15.0], "the drag left A's keyframes at %r" % (times,))
check(values(b) == b0, "after the drag of A's keyframe, B's opacity is %r, not its own %r" % (values(b), b0))
# the node's Opacity, which A follows, has A's moved curve: at 10 it is between the keyframes at 1 and 15, not the
# 0.5 of the keyframe that was there (#3142)
for what, value in (("A's opacity", values(a)[FRAMES.index(10)]), ("the node's Opacity", opacity.getValueAtTime(10))):
    check(0.3 < value < 0.5, "after the drag of A's keyframe, %s at 10 is %r, not between 0.3 and 0.5" % (what, value))
check([opacity.getValueAtTime(t) for t in FRAMES] == moved,
      "after the drag of A's keyframe, the node's Opacity is %r, not A's %r"
      % ([opacity.getValueAtTime(t) for t in FRAMES], moved))
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check_values(a, b, a0, b0, "the undo of the drag of A's keyframe")
check([opacity.getValueAtTime(t) for t in FRAMES] == a0, "after the undo of the drag of A's keyframe, the node's "
      "Opacity is %r, not A's %r" % ([opacity.getValueAtTime(t) for t in FRAMES], a0))
redo(CE)
check_values(a, b, moved, b0, "the redo of the drag of A's keyframe")
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check_values(a, b, a0, b0, "the second undo of the drag of A's keyframe")
show_tab("nodeGraph")  # the main node graph again

# Set expression... on the node's Opacity, in the expression dialog
opacity_menu("Set expression...")
dialogs = find_widgets(lambda w: w.metaObject().className() == "Natron::EditExpressionDialog" and w.isVisible())
check(len(dialogs) == 1, "expression dialogs: %d" % len(dialogs))
edits = [w for w in dialogs[0].findChildren(QtWidgets.QWidget)
         if w.metaObject().className() == "Natron::InputScriptTextEdit"]
check(len(edits) == 1, "the expression field of the dialog: %r" % edits)
edits[0].setPlainText("0.25")
buttons = [w for w in dialogs[0].findChildren(QtWidgets.QPushButton) if w.text().replace("&", "") in ("OK", "Ok")]
check(len(buttons) == 1, "the OK button of the expression dialog: %r" % [w.text() for w in buttons])
buttons[0].click()
wait_idle()
check(opacity.getExpression(0)[0] == "0.25", "the expression of Opacity: %r" % (opacity.getExpression(0)[0],))
check(undo_action_text() == "Undo Set expression", "the undo step of Set expression: %r" % undo_action_text())
check_undo_redo(roto, a, b, a0, b0, panel, "Set expression")

# Clear expression: only A selected, a script sets an expression on the node's Opacity (A follows it), then B is
# selected too (it keeps its own opacity)
select(roto, [a])
opacity.setExpression("0.25", False)
wait_idle()
select(roto, [a, b])
a0 = values(a)
check(a0 == [0.25] * len(FRAMES) and values(b) == b0, "the opacities of A and B are %r and %r" % (a0, values(b)))
opacity_menu("Clear expression")
check(opacity.getExpression(0)[0] == "", "Clear expression left %r" % (opacity.getExpression(0)[0],))
check(undo_action_text() == "Undo Clear expression", "the undo step of Clear expression: %r" % undo_action_text())
check_undo_redo(roto, a, b, a0, b0, panel, "Clear expression")
close_settings_panel(roto)

# a script sets an expression on the Opacity of a Roto node with two shapes selected: the shapes follow its value
# without a copy of the expression; deselected, they keep the node's curve, still without an expression (#3141)
roto = app.createNode(ROTO)
check(roto is not None, "createNode(%s) failed" % ROTO)
a, b = make_shapes(roto)
opacity = roto.getParam("opacity")
open_settings_panel(roto)
select(roto, [a, b])
a0 = values(a)
opacity.setExpression("0.25", False)
wait_idle()
check([opacity.getValueAtTime(t) for t in FRAMES] == [0.25] * len(FRAMES),
      "the node's Opacity with the expression 0.25 is %r" % ([opacity.getValueAtTime(t) for t in FRAMES],))
for shape in (a, b):
    check(values(shape) == [0.25] * len(FRAMES),
          "with the node's expression, the opacity of %s is %r" % (shape.getLabel(), values(shape)))
check_no_expression((a, b), "the expression set on the node's Opacity")
select(roto, [])
check_no_expression((a, b), "the deselection of the shapes")
# deselected, each shape keeps the curve that the node's Opacity had under its expression, A's animation (B followed
# the node), not the expression's value, which a shape can't compute; the reads print no error (see
# Tests/CMakeLists.txt)
for shape in (a, b):
    check(values(shape) == a0, "after the deselection, the opacity of %s is %r, not A's animation %r"
          % (shape.getLabel(), values(shape), a0))
close_settings_panel(roto)

# a drag of the clip of a group in the Dope Sheet moves the keyframes of the nodes inside it, the Roto node's too (the
# clip spans the keyframes of the nodes that have a row: a Roto node has none, the generator has). The Roto node's
# keyframes are those of the selection: the drag moves them, and B follows the node as after any edit of the node's
# parameter. That is what the drag does today, not a statement that a time shift should move only the selected
# shapes' keyframes; the test checks that its undo gives each shape its own value back.
group = app.createNode("fr.inria.built-in.Group")
check(group is not None, "createNode(Group) failed")
inner = app.createNode(ROTO, -1, group)
check(inner is not None, "createNode(%s) in the group failed" % ROTO)
inner.setScriptName("InnerRoto")  # settings_panel() finds a panel by the end of its name: not Roto1's
gen = app.createNode(GENERATOR, -1, group)
check(gen is not None, "createNode(%s) in the group failed" % GENERATOR)
gen.getParam("par").setValueAtTime(1.0, 1)
gen.getParam("par").setValueAtTime(2.0, 10)
a, b = make_shapes(inner)
opacity = inner.getParam("opacity")
open_settings_panel(group)
# the panel of a node in a group opens from the graph of the group (Return), named by the path of the group
graphs = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph"
                      and w.objectName() == group.getScriptName())
check(len(graphs) == 1, "the node graph of %s: %r" % (group.getScriptName(), graphs))
for member in (gen, inner):
    app.clearSelection()
    app.selectNode(member, True)
    press_key(graphs[0], "Return")
    wait_idle()
select(inner, [a, b])
a0, b0 = values(a), values(b)
check(opacity.getNumKeys(0) == 2 and b0 == [0.7] * len(FRAMES), "the inner Roto: %d keyframes of Opacity, B %r"
      % (opacity.getNumKeys(0), b0))
show_tab("DopeSheetEditor")
NatronGuiTest.sendKey(DS, "Ctrl+A")
NatronGuiTest.sendKey(DS, "F")  # frame the keyframes
wait_idle()
clip = NatronGuiTest.getDopeSheetClip(group.getScriptName())
check(clip is not None and clip[0] <= 1 and clip[1] >= 10, "the clip of the group in the Dope Sheet is %r" % (clip,))
y = NatronGuiTest.getTreeItemPosition(DS_TREE, group.getLabel())[1]
middle = (clip[0] + clip[1]) / 2.0
click(DS, clip[1] + 20, y)  # no selection
NatronGuiTest.drag(DS, middle, y, middle + 5, y, steps=10)
wait_idle()
check(opacity.getKeyIndex(15, 0) >= 0, "the drag of the group did not move the keyframes of the inner Roto: %r"
      % (key_frames(opacity),))
check_undo_redo(inner, a, b, a0, b0, DS, "the drag of a group in the Dope Sheet")
