# Edit > Replace With... in the right-click menu of the Node Graph (#784): the node chosen in the node creation dialog
# takes the place of the selected node, with its inputs and its outputs (replaceNode(), Engine/NodeUpgrade.cpp), in one
# undo step.
# NatronGuiTest: timeout 300
# (some twenty replacements, each with its menu and its dialog: over a minute on a busy machine)
import NatronGuiTest
from natrontest import *

MENU_ITEM = "Replace With..."
BLUR = "net.sf.cimg.CImgBlur"
GRADE = "net.sf.openfx.GradePlugin"
MERGE = "net.sf.openfx.MergePlugin"
CONSTANT = "net.sf.openfx.ConstantPlugin"
SOLID = "net.sf.openfx.Solid"
INVERT = "net.sf.openfx.Invert"
TRANSFORM = "net.sf.openfx.TransformPlugin"
CORNERPIN = "net.sf.openfx.CornerPinPlugin"
DOT = "fr.inria.built-in.Dot"
GROUP = "fr.inria.built-in.Group"
TOOLSET = "fr.natron.test.Toolset"  # Tests/data/pyplugs/NatronTestToolset.py

for plugin in (BLUR, GRADE, MERGE, CONSTANT, SOLID, INVERT, TRANSFORM, CORNERPIN):
    require_plugin(plugin)
check(TOOLSET in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % TOOLSET)


def create(plugin, name, x, y):
    node = app.createNode(plugin)
    check(node is not None and node.setScriptName(name), "createNode(%s) failed" % plugin)
    node.setLabel(name)
    node.setPosition(x, y)
    return node


def connect(node, label, source):
    i = [i for i in range(node.getMaxInputCount()) if node.getInputLabel(i) == label]
    check(len(i) == 1, "%s inputs of %s: %r" % (label, node.getScriptName(), i))
    if node.getInput(i[0]) is not None:
        node.disconnectInput(i[0])
    check(node.connectInput(i[0], source), "couldn't connect %s to %s of %s" % (source.getScriptName(), label, node.getScriptName()))


def inputs(node):
    """The connected inputs of node: {label: script name}."""
    return dict((node.getInputLabel(i), node.getInput(i).getScriptName())
                for i in range(node.getMaxInputCount()) if node.getInput(i) is not None)


def graph(group=app):
    """The nodes of the project, or of group, and their connections."""
    return dict((n.getScriptName(), (n.getPluginID(), inputs(n))) for n in group.getChildren())


def focus_main_window():
    """On X11, gives the main window the real focus, which the windows of these tests don't take, as when a user clicks
    in it. When the menu closes, it takes the keyboard focus from Natron: without a window to give it back to, Qt finds
    the application inactive 100 ms later, and closes every popup, the dialog too (seen in one opening in ten or so)."""
    QtGui, QtWidgets = qt_modules()[1:]
    if QtGui.QGuiApplication.platformName() != "xcb":
        return
    window = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui")[0]
    if not window.isActiveWindow():
        window.activateWindow()
        check(wait_until(window.isActiveWindow, 10), "the main window didn't get the focus")


def open_replace_dialog(node, target="NodeGraph"):
    app.clearSelection()
    app.selectNode(node, True)
    wait_idle()
    focus_main_window()
    # the menu, then the popup of the dialog, which is left open (see open_tab_dialog())
    NatronGuiTest.setDialogAnswers([MENU_ITEM, lambda title, text, class_name: None])
    click(target, *node_center(node), button="right")
    wait_idle()
    found = find_widgets(lambda w: w.objectName() == "nodeCreationDialog" and w.isVisible())
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([])
    check(len(found) == 1, "%s opened %d node creation dialogs" % (MENU_ITEM, len(found)))


def held(nodes, action):
    """Runs action() with nodes, and the nodes upstream of them, held as being rendered, then releases them and waits
    (no wait while they are held: a held node counts as being rendered)."""
    for node in nodes:
        NatronGuiTest.holdRenderingOf(node.getScriptName())
    try:
        action()
    finally:
        NatronGuiTest.holdRenderingOfNewNodes(False)  # releases them
    wait_idle()


def replace(node, text, key="Return", answers=(), group=app, target="NodeGraph", rendered=(),
            during=lambda send: send()):
    """Replaces node, of the project or of group, whose graph is target, with the plug-in of the entry text of the
    dialog, while the nodes rendered are being rendered (see held()): during(send) sends the key that does it. Returns
    the node created (None if none)."""
    before = set(graph(group))
    open_replace_dialog(node, target)
    edits = find_widgets(lambda w: w.objectName() == "NodeCreationDialogLineEdit" and w.isVisible())
    check(len(edits) == 1, "%d fields in the dialog" % len(edits))
    edits[0].setText(text)
    wait_idle()
    NatronGuiTest.setDialogAnswers(list(answers))
    held(rendered, lambda: during(lambda: NatronGuiTest.sendKey("NodeCreationDialogLineEdit", key)))
    NatronGuiTest.setDialogAnswers([])
    created = [n for n in group.getChildren() if n.getScriptName() not in before]
    check(len(created) <= 1, "%s created %r" % (text, [n.getScriptName() for n in created]))
    return created[0] if created else None


def check_replace(node, text, plugin, expected_inputs, what):
    """Replaces node, and checks the new node, the outputs, its place, the selection and one undo and one redo."""
    name = node.getScriptName()
    center = node_center(node)
    before = graph()
    new = replace(node, text)
    check(new is not None and new.getPluginID() == plugin, "%s: created %r" % (what, new and new.getPluginID()))
    new_name = new.getScriptName()
    after = graph()
    expected = dict((n, (p, dict((k, new_name if v == name else v) for k, v in i.items())))
                    for n, (p, i) in before.items() if n != name)
    expected[new_name] = (plugin, expected_inputs)
    check(after == expected, "%s: %r instead of %r" % (what, after, expected))
    check(all(abs(a - b) <= 2 for a, b in zip(node_center(new), center)),
          "%s: at %r instead of %r" % (what, node_center(new), center))
    check(selected_names() == [new_name], "%s: selected: %r" % (what, selected_names()))
    check_undo_redo(graph, before, after, "Replace node", "NodeGraph", undo_again=True)
    return new_name


a = create(CONSTANT, "SrcA", -300, -400)
b = create(CONSTANT, "SrcB", 0, -400)
m = create(CONSTANT, "SrcM", 300, -400)
old = create(GRADE, "Old", 0, 0)
down1 = create(BLUR, "Down1", -200, 300)
down2 = create(MERGE, "Down2", 200, 300)
connect(old, "Source", a)
connect(old, "Mask", m)
connect(down1, "Source", old)
connect(down2, "A", old)
connect(down2, "B", old)
viewer = viewer_node(app)
if viewer.getInput(0) is not None:
    viewer.disconnectInput(0)
check(viewer.connectInput(0, old), "couldn't connect the viewer")
wait_idle()

# the menu item needs one node, which isn't a Viewer nor a Backdrop
app.clearSelection()
app.selectNode(old, True)
check(graph_menu_items(*node_center(old)).get(MENU_ITEM) is True, "disabled for a Grade")
app.selectNode(down1, True)
check(graph_menu_items(*node_center(old)).get(MENU_ITEM) is False, "enabled for two nodes")
app.clearSelection()
app.selectNode(viewer, True)
check(graph_menu_items(*node_center(viewer)).get(MENU_ITEM) is False, "enabled for a Viewer")

# the same inputs, and several outputs, two of the same node and a viewer
check_replace(old, "Blur", BLUR, {"Source": "SrcA", "Mask": "SrcM"}, "Grade by Blur")
# another name for the main input: B, the first one, of a Merge
check_replace(app.getNode("Old"), "Merge", MERGE, {"B": "SrcA", "Mask": "SrcM"}, "Grade by Merge")
# no mask input: the mask is dropped (a Constant has an optional Source)
check_replace(app.getNode("Old"), "Constant", CONSTANT, {"Source": "SrcA"}, "Grade by Constant")
# a single input, and a node of another size
before = graph()
dot = replace(app.getNode("Old"), "Dot")
check(dot is not None and dot.getPluginID() == DOT and list(inputs(dot).values()) == ["SrcA"], "Dot: %r" % graph())
check(inputs(down1) == {"Source": dot.getScriptName()}, "the output of the Dot: %r" % inputs(down1))
check_undo_redo(graph, before, graph(), "Replace node", "NodeGraph", undo_again=True)

# a viewer still shows the inputs that it showed: here its input 2 as A, where Old is its input 1
check(viewer.connectInput(1, b), "couldn't connect input 2 of the viewer")
v = app.getViewer("Viewer1")
for a_input, b_input in ((1, 1), (1, 0), (0, 1)):
    v.setAInput(a_input)
    v.setBInput(b_input)
    wait_idle()
    shown = (a_input, b_input)
    check((v.getAInput(), v.getBInput()) == shown, "the inputs of the viewer: %r" % ((v.getAInput(), v.getBInput()),))
    check(replace(app.getNode("Old"), "Blur") is not None, "Old wasn't replaced")
    check((v.getAInput(), v.getBInput()) == shown, "%r after the replacement of %r" % ((v.getAInput(), v.getBInput()), shown))
    undo()
    check((v.getAInput(), v.getBInput()) == shown, "%r after the undo of %r" % ((v.getAInput(), v.getBInput()), shown))
    redo()
    check((v.getAInput(), v.getBInput()) == shown, "%r after the redo of %r" % ((v.getAInput(), v.getBInput()), shown))
    undo()
viewer.disconnectInput(1)

# a Merge by a Grade: B goes to its Source, and A, an image, not to its Mask
merge = create(MERGE, "TwoInputs", 600, 0)
connect(merge, "B", b)
connect(merge, "A", a)
check_replace(merge, "Grade", GRADE, {"Source": "SrcB"}, "Merge by Grade")
# a node without connections, and a Group, whose inputs are made after it
alone = create(GRADE, "Alone", 900, 0)
check_replace(alone, "Blur", BLUR, {}, "a node without connections")
before = graph()
group = replace(app.getNode("Old"), "Group")
check(group is not None and group.getPluginID() == GROUP and "SrcA" in inputs(group).values(),
      "Group: %r" % (group and inputs(group)))
check(inputs(app.getNode("Down1")) == {"Source": group.getScriptName()}, "the output of the Group")
undo()
check(graph() == before, "the undo of the Group: %r" % graph())

# a node inside a Group: in the graph of the Group, and on its undo stack
grp = create(GROUP, "Grp", 1500, 0)
open_settings_panel(grp)
inner = app.createNode(GRADE, -1, grp)
check(inner is not None and inner.setScriptName("Inner"), "createNode in the Group failed")
output = nodes_of(grp, "fr.inria.built-in.Output")[0]
grp_input = nodes_of(grp, "fr.inria.built-in.Input")[0]
if output.getInput(0) is not None:
    output.disconnectInput(0)
connect(inner, "Source", grp_input)
check(output.connectInput(0, inner), "couldn't connect the Output of the Group")
wait_idle()
target = graph_target(grp)
before = graph(grp)
new = replace(inner, "Blur", group=grp, target=target)
check(new is not None and new.getPluginID() == BLUR and inputs(new) == {"Source": grp_input.getScriptName()},
      "inside a Group: %r" % graph(grp))
check(same_node(output.getInput(0), new), "the Output of the Group reads %r" % input_name(output, 0))
check_undo_redo(lambda: graph(grp), before, graph(grp), "Replace node", target, stack=None, undo_again=True)

# the links and the expressions of another node: an undo restores them
old = app.getNode("Old")
linked = create(GRADE, "Linked", 900, 300)
old.getParam("mix").setValue(0.25)
check(linked.getParam("mix").slaveTo(old.getParam("mix"), 0, 0), "slaveTo failed")
check(linked.getParam("gamma").setExpression("Old.mix.get()", False, 0), "setExpression failed")
wait_idle()


def reads_old():
    """Whether the link and the expression of Linked follow Old.mix."""
    for value in (0.5, 0.25):
        app.getNode("Old").getParam("mix").setValue(value)
        if linked.getParam("mix").getValue() != value or linked.getParam("gamma").getValue(0) != value:
            return False
    return True


check(reads_old(), "Linked doesn't read Old")
check(replace(old, "Constant") is not None, "Old wasn't replaced")
undo()
check(reads_old(), "the undo didn't restore the link and the expression")
redo()
undo()
check(reads_old(), "the second undo didn't restore the link and the expression")


# a node that has the linked parameter: the link goes to it. A clone becomes independent, as when its original is
# deleted: none of its parameters is linked to the new node, and an undo makes it a clone again.
def follows(param, node):
    """Whether param follows the mix of node."""
    mix = node.getParam("mix")
    mix.setValue(0.75)
    if param.getValue() != 0.75:
        return False
    mix.setValue(0.25)
    return param.getValue() == 0.25


old = app.getNode("Old")
clone = create(GRADE, "Clone", 1200, 300)
check(clone.setCloneOf(old) and follows(clone.getParam("mix"), old), "Clone isn't a clone of Old")
blur = replace(old, "Blur")
check(blur is not None and blur.getPluginID() == BLUR, "Old wasn't replaced with a Blur")


def check_replaced(what):
    check(follows(linked.getParam("mix"), blur), "%s: Linked.mix doesn't follow the new node" % what)
    check(clone.getCloneOf() is None, "%s: Clone is a clone" % what)
    check(not follows(clone.getParam("mix"), blur), "%s: Clone.mix is linked to the new node" % what)
    check(clone.getParam("mix").getValue() == 0.25, "%s: Clone.mix is %r" % (what, clone.getParam("mix").getValue()))


def check_undone(what):
    old = app.getNode("Old")
    check(reads_old(), "%s: Linked doesn't read Old" % what)
    original = clone.getCloneOf()
    check(original is not None and same_node(original, old), "%s: Clone isn't a clone of Old" % what)
    for name in ("mix", "clampBlack", "premult"):
        param = old.getParam(name)
        value = param.getValue()
        param.setValue(0.5 if name == "mix" else not value)
        check(clone.getParam(name).getValue() == param.getValue(), "%s: Clone.%s doesn't follow Old" % (what, name))
        param.setValue(value)


check_replaced("replaced with a Blur")
undo()
check_undone("undo")
redo()
check_replaced("redo")
undo()
check_undone("second undo")


# the parameters that plug-ins set from an input that the user connects: the nodes that read the replaced node keep
# theirs, and so does the undo. The new source has another size and is opaque.
def values(node):
    """The values of the parameters of node: {script name: a tuple, or the value of a parameter of one dimension (the
    ID of its option for a menu)}."""
    return dict((p.getScriptName(), p.getValueIDAtTime(1) if hasattr(p, "getValueIDAtTime")
                 else p.getValueAtTime(1) if p.getNumDimensions() == 1
                 else tuple(p.getValueAtTime(1, d) for d in range(p.getNumDimensions())))
                for p in node.getParams() if hasattr(p, "getValueAtTime"))


source = create(CONSTANT, "SrcSmall", -900, 0)
source.getParam("extent").set("size")
source.getParam("size").set(200, 100)
source.getParam("bottomLeft").set(0, 0)
readers = [create(TRANSFORM, "DownTransform", -1100, 300), create(CORNERPIN, "DownPin", -900, 300),
           create(GRADE, "DownGrade", -700, 300)]
for reader in readers:
    connect(reader, "Source", source)
readers[0].getParam("rotate").setValue(30)
# both adapt once to an input that the user connects, then turn a flag on: as if a PyPlug's script had connected them,
# they still set their center and their points from the next input
readers[0].getParam("transformCenterChanged").setValue(False)
readers[1].getParam("srcClipChanged").setValue(False)
wait_idle()
check(values(readers[0])["center"] == (100, 50), "center of the Transform: %r" % (values(readers[0])["center"],))
check(values(readers[1])["to3"] == (200, 100), "to3 of the CornerPin: %r" % (values(readers[1])["to3"],))
check(values(readers[2])["premult"] is True, "(Un)premult of the Grade is off")
before = [values(reader) for reader in readers]
solid = replace(source, "Solid")
check(solid is not None and solid.getPluginID() == SOLID, "SrcSmall wasn't replaced")


def changed():
    return [(r.getScriptName(), name, old[name], new) for r, old in zip(readers, before)
            for name, new in values(r).items() if new != old[name]]


check(changed() == [], "the replacement changed %r" % changed())
undo()
check(changed() == [], "the undo changed %r" % changed())
redo()
check(changed() == [], "the redo changed %r" % changed())
undo()

# the same while the readers and the viewer, which shows its input 2, are being rendered: they take their new input once
# the render ends (Node::dequeueActions()), and are not told of it as of one that the user connects then either
check(viewer.connectInput(1, source) and viewer.connectInput(2, b), "couldn't connect inputs 2 and 3 of the viewer")
v.setAInput(2)
v.setBInput(2)
readers[0].getParam("transformCenterChanged").setValue(False)
readers[1].getParam("srcClipChanged").setValue(False)
wait_idle()
before = [values(reader) for reader in readers]
rendered = readers + [viewer]


def check_rendered(expected, what):
    check([inputs(r).get("Source") for r in readers] == [expected] * 3 and input_name(viewer, 1) == expected,
          "%s during a render: the readers read %r" % (what, [inputs(r) for r in readers + [viewer]]))
    check(changed() == [], "%s during a render changed %r" % (what, changed()))
    check((v.getAInput(), v.getBInput()) == (2, 2),
          "%s during a render: the viewer shows %r" % (what, (v.getAInput(), v.getBInput())))


solid = replace(source, "Solid", rendered=rendered)
check(solid is not None and solid.getPluginID() == SOLID, "SrcSmall wasn't replaced during a render")
check_rendered(solid.getScriptName(), "the replacement")
held(rendered, lambda: NatronGuiTest.sendKey("NodeGraph", "Ctrl+Z"))
check_rendered("SrcSmall", "the undo")
held(rendered, lambda: NatronGuiTest.sendKey("NodeGraph", redo_shortcut()))
check_rendered(solid.getScriptName(), "the redo")
undo()


def press_undo():
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+Z")


def press_redo():
    NatronGuiTest.sendKey("NodeGraph", redo_shortcut())


# the same with the undo, then the redo, before the render that they started in ends
index = undo_index("NodeGraph")
check(replace(source, "Solid", rendered=rendered, during=lambda send: (send(), press_undo())) is None,
      "the undo during the render of the replacement did nothing")
check(undo_index("NodeGraph") == index, "undo index: %r instead of %r" % (undo_index("NodeGraph"), index))
check_rendered("SrcSmall", "the replacement and its undo")
solid = replace(source, "Solid", rendered=rendered, during=lambda send: (send(), press_undo(), press_redo()))
check(solid is not None, "the redo during the render of the replacement did nothing")
check_rendered(solid.getScriptName(), "the replacement, its undo and its redo")
held(rendered, lambda: (press_undo(), press_redo()))
check_rendered(solid.getScriptName(), "the undo and the redo")
undo()

# a reader that the user connects during the render that the node is then replaced in reads the new node too
number = [i for i in range(readers[2].getMaxInputCount()) if readers[2].getInputLabel(i) == "Source"][0]


def replace_connected(after, what):
    """Connects the Grade to SrcSmall, replaces it and calls after(), during a render; returns the new node."""
    readers[2].disconnectInput(number)
    wait_idle()
    new = replace(source, "Solid", rendered=rendered,
                  during=lambda send: (readers[2].connectInput(number, source), send(), after()))
    expected = new.getScriptName() if new is not None else "SrcSmall"
    check(inputs(readers[2]).get("Source") == expected, "%s: the reader reads %r" % (what, inputs(readers[2])))
    return new


check(replace_connected(lambda: None, "connected, then replaced during a render") is not None,
      "SrcSmall wasn't replaced")
undo()
check(inputs(readers[2]).get("Source") == "SrcSmall", "after the undo, the reader reads %r" % inputs(readers[2]))
check(replace_connected(press_undo, "connected, replaced and undone during a render") is None, "the undo did nothing")
viewer.disconnectInput(1)
viewer.disconnectInput(2)

# the viewer renders the new node: a red image, then its inverse
source.getParam("color").set(1, 0, 0, 1)
shown = create(GRADE, "Shown", -500, 300)
connect(shown, "Source", source)
viewer.disconnectInput(0)
check(viewer.connectInput(0, shown), "couldn't connect the viewer to Shown")
v.setAInput(0)
v.setBInput(0)
wait_idle()
fit_viewer()
check(displayed_red(100, 50) == 255, "the viewer shows %r instead of Shown" % displayed_red(100, 50))
check(replace(shown, "Invert") is not None, "Shown wasn't replaced")
check(displayed_red(100, 50) == 0, "after the replacement, the viewer shows %r" % displayed_red(100, 50))
undo()
check(displayed_red(100, 50) == 255, "after the undo, the viewer shows %r" % displayed_red(100, 50))
redo()
check(displayed_red(100, 50) == 0, "after the redo, the viewer shows %r" % displayed_red(100, 50))
undo()
viewer.disconnectInput(0)
check(viewer.connectInput(0, app.getNode("Old")), "couldn't connect the viewer to Old")
wait_idle()


def cancel(title, text, class_name):
    """The answer that cancels the file dialog of a Read."""
    check(title == "Open Sequence", "the dialog of a Read: %r" % title)
    qt_modules()[2].QApplication.activeModalWidget().reject()


# nothing changes, and there is no undo step: a dialog cancelled, an unknown name, a Read
# whose file dialog is cancelled, a plug-in or a toolset that can't take the place of a node
before = graph()
index = undo_index("NodeGraph")
check(replace(app.getNode("Old"), "Blur", key="Escape") is None and graph() == before, "Escape: %r" % graph())
check(replace(app.getNode("Old"), "no such node") is None and graph() == before, "unknown name: %r" % graph())
check(replace(app.getNode("Old"), "Read", answers=[cancel]) is None and graph() == before, "Read, cancelled: %r" % graph())
NatronGuiTest.clearDialogLog()
check(replace(app.getNode("Old"), "Backdrop", answers=["OK"]) is None and graph() == before, "Backdrop: %r" % graph())
log = list(NatronGuiTest.getDialogLog())
check(len(log) == 1 and "can't be replaced" in log[0]["text"], "Backdrop: %r" % log)
# a toolset, which would add its nodes and leave the old one
NatronGuiTest.clearDialogLog()
check(replace(app.getNode("Old"), "NatronTestToolset", answers=["OK"]) is None and graph() == before, "toolset: %r" % graph())
log = list(NatronGuiTest.getDialogLog())
check(len(log) == 1 and "a toolset" in log[0]["text"], "toolset: %r" % log)
check(undo_index("NodeGraph") == index, "an undo step without a change")
check_no_traceback("replacing nodes")
print("PASS")
