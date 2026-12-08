# Properties panel (#2316, https://github.com/NatronGitHub/Natron/issues/2316): Ctrl+drag of a parameter label
# onto another links it, and Ctrl+Shift+drag sets an expression on the target that reads the source. The
# expression names the source node with the shortest name in the target's scope (see the scope of an expression
# in Documentation/source/devel/paramExpressions.rst): thisGroup for the group of the target, its path from the
# target's group for a node in it or in a group inside it (Node, Group1.Node), and its path from the project of the
# instance that evaluates the expression (thisApp.Group1.Node) otherwise. It used to take the prefix from the source's group: from a group to the main
# graph the expression ("thisGroup.Node...") was invalid.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

QtCore, QtGui, QtWidgets = qt_modules()

GROUP = "fr.inria.built-in.Group"


def new_node(name, group=None):
    """A node with a settings panel (a Dot has none)."""
    n = app.createNode(GENERATOR, -1, group) if group is not None else app.createNode(GENERATOR)
    check(n is not None, "createNode(%s) failed" % GENERATOR)
    n.setScriptName(name)
    return n


def add_param(node, name, value):
    p = node.createDoubleParam(name, name)
    p.set(value)
    node.refreshUserParamsGUI()
    return p


def open_panel(node, graph=None):
    """Open the settings panel of node, as Return in its node graph does (graph: the path of its group)."""
    if graph is None:
        open_settings_panel(node)
        return
    app.selectNode(node, True)
    graphs = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph"
                          and w.objectName() == graph)  # a group's graph is named by the path of the group
    check(len(graphs) == 1, "the node graph of %s: %r" % (graph, graphs))
    press_key(graphs[0], "Return")
    wait_idle()


def label_target(param_name):
    """A pen event target for the label of a parameter in the open panels (the label has no name: name it)."""
    labels = find_widgets(lambda w: w.property("paramName") == param_name and w.isVisible()
                          and w.metaObject().className() == "Natron::ClickableLabel")
    check(len(labels) == 1, "%d labels for %s" % (len(labels), param_name))
    name = "natronTestLabel_" + param_name
    labels[0].setObjectName(name)
    return name


def drag_param(src, dst, modifiers):
    """Drag the label of the parameter src onto the label of the parameter dst, with modifiers held."""
    s, d = label_target(src), label_target(dst)
    NatronGuiTest.penEvent(s, "move", 5, 5, button="none", modifiers=modifiers)
    NatronGuiTest.penEvent(s, "press", 5, 5, button="left", modifiers=modifiers)
    for i in range(1, 5):
        NatronGuiTest.penEvent(s, "move", 5 + 10 * i, 5, button="none", modifiers=modifiers)  # starts the drag
    NatronGuiTest.penEvent(d, "move", 6, 5, button="none", modifiers=modifiers)
    NatronGuiTest.penEvent(d, "move", 5, 5, button="none", modifiers=modifiers)
    NatronGuiTest.penEvent(d, "release", 5, 5, button="left", modifiers=modifiers)
    wait_idle()


group = app.createNode(GROUP)
check(group is not None, "createNode(Group) failed")
group.setScriptName("Group1")
top_src = new_node("TopSrc")
top_dst = new_node("TopDst")
in_src = new_node("InSrc", group)
in_dst = new_node("InDst", group)
sub = app.createNode(GROUP, -1, group)
check(sub is not None, "createNode(Group) in Group1 failed")
sub.setScriptName("Sub")
deep_src = new_node("DeepSrc", sub)
params = {
    "srcTop": add_param(top_src, "srcTop", 3.0),
    "srcIn": add_param(in_src, "srcIn", 5.0),
    "srcGroup": add_param(group, "srcGroup", 7.0),
    "srcDeep": add_param(deep_src, "srcDeep", 11.0),
    "srcSame": add_param(top_dst, "srcSame", 13.0),
}
targets = {}
for name in ("dstSame", "dstTopTop", "dstInTop", "dstDeepTop", "dstLink"):
    targets[name] = add_param(top_dst, name, 2.0)
text = top_dst.createStringParam("dstText", "dstText")  # a parameter that a Double cannot link to
text.set("abc")
top_dst.refreshUserParamsGUI()
for name in ("dstInIn", "dstTopIn", "dstGroupIn", "dstDeepIn"):
    targets[name] = add_param(in_dst, name, 2.0)
wait_idle()
for node, graph in ((top_src, None), (top_dst, None), (group, None), (in_src, "Group1"), (in_dst, "Group1"),
                    (deep_src, "Group1.Sub")):
    open_panel(node, graph)
    click_page(node, "User")  # the user parameters are on the User page

# Ctrl+Shift+drag: an expression valid from the target's scope, for each placement of the source and the target
cases = [
    # (source, target, expected expression, expected value: source * the target's own value)
    ("srcSame", "dstSame", "thisNode.srcSame.getValue() * curve(frame,dimension)", 13.0 * 2.0),  # the same node
    # a node of a group inside the target's group: its path from there
    ("srcDeep", "dstDeepIn", "Sub.DeepSrc.srcDeep.getValue() * curve(frame,dimension)", 11.0 * 2.0),
    ("srcDeep", "dstDeepTop", "Group1.Sub.DeepSrc.srcDeep.getValue() * curve(frame,dimension)", 11.0 * 2.0),
    ("srcTop", "dstTopTop", "TopSrc.srcTop.getValue() * curve(frame,dimension)", 3.0 * 2.0),  # both in the project
    ("srcIn", "dstInIn", "InSrc.srcIn.getValue() * curve(frame,dimension)", 5.0 * 2.0),  # both in the group
    ("srcIn", "dstInTop", "Group1.InSrc.srcIn.getValue() * curve(frame,dimension)", 5.0 * 2.0),  # group -> project
    # project -> group: out of the target's scope, only the path from the project reaches it (thisApp, not app1,
    # which would read app1 when the project is in another instance)
    ("srcTop", "dstTopIn", "thisApp.TopSrc.srcTop.getValue() * curve(frame,dimension)", 3.0 * 2.0),
    # the group -> a node in it
    ("srcGroup", "dstGroupIn", "thisGroup.srcGroup.getValue() * curve(frame,dimension)", 7.0 * 2.0),
]
for src, dst, expected_expr, expected_value in cases:
    drag_param(src, dst, "Ctrl+Shift")
    expr = targets[dst].getExpression(0)[0]
    check(expr == expected_expr, "Ctrl+Shift+drag %s onto %s: the expression is %r, expected %r" % (src,
          dst, expr, expected_expr))
    check_close(targets[dst].getValue(), expected_value, 1e-9, "the value of %s with the expression %r" % (dst, expr))
    params[src].set(params[src].get() + 1.0)  # the target follows the source
    wait_idle()
    check_close(targets[dst].getValue(), expected_value + 2.0, 1e-9, "%s after changing %s" % (dst, src))
    params[src].set(params[src].get() - 1.0)

# the expression is one undo step of the target's panel
undo("TopDst")
check(targets["dstInTop"].getExpression(0)[0] == "", "undo did not remove the expression of dstInTop: %r"
      % targets["dstInTop"].getExpression(0)[0])
check_close(targets["dstInTop"].getValue(), 2.0, 1e-9, "dstInTop after the undo")
redo("TopDst")
check(targets["dstInTop"].getExpression(0)[0].startswith("Group1.InSrc"), "redo did not set the expression again")

# Ctrl+drag onto a parameter that it cannot link to (a String): the target refuses the drag, so no link and no
# dialog
NatronGuiTest.clearDialogLog()
drag_param("srcTop", "dstText", "Ctrl")
check(text.get() == "abc" and text.getExpression(0)[0] == "", "the refused drag changed dstText: %r" % text.get())
check(NatronGuiTest.getDialogLog() == [], "the refused drag showed %r" % NatronGuiTest.getDialogLog())

# Ctrl+drag: a link, the target follows the source
drag_param("srcTop", "dstLink", "Ctrl")
check(targets["dstLink"].getExpression(0)[0] == "", "Ctrl+drag set an expression")
check_close(targets["dstLink"].getValue(), 3.0, 1e-9, "the linked dstLink")
params["srcTop"].set(4.5)
wait_idle()
check_close(targets["dstLink"].getValue(), 4.5, 1e-9, "the linked dstLink after changing srcTop")
undo("TopDst")  # the target gets its value back and no longer follows the source
check_close(targets["dstLink"].getValue(), 2.0, 1e-9, "dstLink after the undo of the link")
params["srcTop"].set(3.25)
wait_idle()
check(abs(targets["dstLink"].getValue() - 3.25) > 1e-6, "undo did not unlink dstLink: it follows srcTop")
redo("TopDst")  # linked again
check_close(targets["dstLink"].getValue(), 3.25, 1e-9, "dstLink after the redo of the link")
params["srcTop"].set(3.5)
wait_idle()
check_close(targets["dstLink"].getValue(), 3.5, 1e-9, "the dstLink linked again after changing srcTop")
