# Two Roto shapes are selected together, A first (the Roto node's Opacity shows A's animation, with keyframes at 1 and
# 10) and B, which keeps its own Opacity (0.7, not animated). While selected, each shape follows the node's parameter.
# A drag of A's keyframe in the Curve Editor edits A's parameter, not the node's: B keeps its own value through the
# drag, its undo and its redo (the steps of https://github.com/NatronGitHub/Natron/issues/2613), and the node's
# Opacity shows A's moved keyframe at once (https://github.com/NatronGitHub/Natron/issues/3142: it kept the curve
# from before the drag).
# A shape's parameter has no holder, so it can't have an expression: when a script sets an expression on the node's
# Opacity, the selected shapes get its value from the node's parameter, which they follow, and no copy of the
# expression, which Python ran as a function call at each evaluation, also after the shapes were deselected
# (https://github.com/NatronGitHub/Natron/issues/3141; Tests/CMakeLists.txt fails this test on its error message).
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

ROTO = "fr.inria.built-in.Roto"
CE = "curveEditor"  # the curves, in curve coordinates (time, value)
CE_TREE = "CurveEditorTree"
FRAMES = (1, 3, 5, 8, 10, 12, 15, 20)

require_plugin("net.sf.openfx.RotoPlugin")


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


roto = app.createNode(ROTO)
check(roto is not None, "createNode(%s) failed" % ROTO)
a, b = make_shapes(roto)
opacity = roto.getParam("opacity")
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
