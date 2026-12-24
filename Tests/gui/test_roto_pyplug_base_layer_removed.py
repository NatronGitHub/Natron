# Regression test for https://github.com/NatronGitHub/Natron/issues/2540: the base layer of a Roto node inside a PyPlug
# instance, removed in the Roto panel with its shape, stays removed when the project is reloaded. The script of the
# PyPlug makes the node again, with a base layer and a shape, and the project then replaces them with the Roto context
# that it saved; a Roto node without a layer saved none, so the script's shape came back. A node that the script of a
# PyPlug makes, inside the PyPlug or in a Group inside it, now saves an empty base layer, in the format of the other
# Roto nodes (Natron 2.5 reads it): after the reload, the node has a base layer without shapes; so has the copy that a
# paste of the PyPlug instance makes. The undo of the deletion of an instance brings back the same node, which keeps
# its state without saving it; it is checked as well. A Roto node outside a PyPlug still saves no Roto context without
# a layer, and one with a shape still saves its own.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from NatronEngine import natron
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

ROTO = "fr.inria.built-in.Roto"
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText
# the test PyPlugs (Tests/data/pyplugs), the path of the graph that holds their Roto node, and its script name: a Roto
# node with the shape Square, made by the script inside the PyPlug (NatronTestRotoFrom.py) and inside a Group in it
# (NatronTestRotoInGroup.py)
PYPLUGS = (("fr.natron.test.RotoFrom", "", "Roto"), ("fr.natron.test.RotoInGroup", ".Inner", "InnerRoto"))

require_plugin("net.sf.openfx.RotoPlugin")
for pyplug, _, _ in PYPLUGS:
    check(pyplug in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % pyplug)


def shapes_tree(node):
    """The shape list in the Roto panel of node (open), named for the NatronGuiTest functions."""
    name = "natronTestShapes_" + node.getScriptName()
    panel = settings_panel(node)
    trees = [w for w in panel.findChildren(QtWidgets.QTreeWidget)
             if w.isVisible() and w.parentWidget().metaObject().className() == "Natron::RotoPanel"]
    check(len(trees) == 1, "the shape lists of the Roto panel of %s: %r" % (node.getScriptName(), trees))
    trees[0].setObjectName(name)
    return trees[0]


def delete_base_layer(roto):
    """Delete the base layer of roto, with its shapes, in its Roto panel (open), then close the panel."""
    tree = shapes_tree(roto)
    click_tree_item(tree.objectName(), roto.getRotoContext().getBaseLayer().getLabel())
    press_key(tree, "Delete")
    wait_idle()
    check(roto.getRotoContext().getBaseLayer() is None and roto.getRotoContext().getItemByName("Square") is None,
          "Delete in the shape list did not remove the base layer of %s" % roto.getScriptName())
    check(QtCore.QMetaObject.invokeMethod(settings_panel(roto), "closePanel"), "closePanel() failed")
    wait_idle()


def check_no_shape(name, what):
    """The Roto node name has no shape after what: it has no layer, or an empty base layer."""
    roto = app.getNode(name)
    check(roto is not None, "no node %s after %s" % (name, what))
    base = roto.getRotoContext().getBaseLayer()
    children = [item.getScriptName() for item in base.getChildren()] if base is not None else []
    check(children == [] and roto.getRotoContext().getItemByName("Square") is None,
          "after %s, the Roto node %s has the shapes %r" % (what, name, children))


def saved_roto_contexts(path):
    """The number of nodes of the project file path that saved a Roto context."""
    with open(path, "rb") as f:
        return f.read().count(b"<HasRotoContext>1</HasRotoContext>")


tmpdir = tempfile.mkdtemp(prefix="natron-test-2540-")
try:
    rotos = []  # the full name of each Roto node made by a PyPlug's script
    instances = []  # their script names
    for pyplug, graph_suffix, roto_name in PYPLUGS:
        instance = app.createNode(pyplug, 1)
        check(instance is not None, "createNode(%s) failed" % pyplug)
        instances.append(instance.getScriptName())
        graph = instance.getScriptName() + graph_suffix
        roto = app.getNode(graph + "." + roto_name)
        check(roto is not None and roto.getRotoContext().getItemByName("Square") is not None,
              "the script of %s made no Roto node with the shape Square" % pyplug)
        # The graph of a PyPlug has no button in its panel and takes no keys (it is locked), but a script can show it
        # in a pane (its tab's script name is the path of the graph, with "_" for "."), in the pane of the main graph so
        # that the Properties pane stays shown; a double click on the Roto node opens the node's panel.
        tab = graph.replace(".", "_")
        check(app.moveTab(tab, show_tab("nodeGraph")), "moveTab(%s) failed" % tab)
        show_tab(graph)
        double_click(graph, *node_center(roto))
        delete_base_layer(roto)
        rotos.append(graph + "." + roto_name)
    graph_pane = show_tab("nodeGraph")
    check(graph_pane is not None, "no pane shows the node graph")
    # the copy and paste of a PyPlug instance restores its inner nodes from the same saved state as a project: the
    # deleted base layer stays deleted in the copy
    app.clearSelection()
    app.selectNode(app.getNode(instances[0]), True)
    # (in the main graph: without a group, they use the graph last clicked, the PyPlug's)
    app.copySelectedNodes(app)
    before = {n.getScriptName() for n in app.getChildren()}
    app.pasteNodes(app)
    wait_idle()
    pasted = [n for n in app.getChildren() if n.getScriptName() not in before and n.getPluginID() == PYPLUGS[0][0]]
    check(len(pasted) == 1, "the paste created %d nodes of %s" % (len(pasted), PYPLUGS[0][0]))
    rotos.append(pasted[0].getScriptName() + PYPLUGS[0][1] + "." + PYPLUGS[0][2])  # saved and reloaded too
    check_no_shape(rotos[-1], "the paste of %s" % instances[0])
    app.clearSelection()
    app.selectNode(app.getNode(instances[1]), True)
    # (the undo reactivates the deleted node, without the saved state: this check passes without the fix too)
    NatronGuiTest.sendKey("NodeGraph", "Delete")
    wait_idle()
    check(app.getNode(rotos[1]) is None, "Delete in the node graph left %s" % rotos[1])
    # the tab of the deleted instance's inner graph goes from the pane, which keeps showing the node graph, whose
    # history stays the active one (the pane showed another tab, whose history became the active one under the
    # pointer, and Ctrl+Z undid nothing)
    current = graph_pane.currentWidget()
    check(current is not None and current.objectName() == "nodeGraph",
          "after Delete, the pane of the node graph shows %r" % (current.objectName() if current else None))
    step = undo_action_text()
    check(step == "Undo Remove node(s)", "after Delete in the node graph, Edit > Undo is %r" % step)
    undo("NodeGraph")
    check_no_shape(rotos[1], "the undo of the deletion of %s" % rotos[1])
    # outside a PyPlug: a Roto node whose base layer is deleted, and one with a shape
    empty = app.createNode(ROTO)
    check(empty is not None, "createNode(%s) failed" % ROTO)
    open_settings_panel(empty)
    delete_base_layer(empty)
    shaped = app.createNode(ROTO)
    check(shaped is not None, "createNode(%s) failed" % ROTO)
    shaped.getRotoContext().createRectangle(100., 300., 200., 1).setScriptName("Shape")
    shaped_name = shaped.getScriptName()

    project = os.path.join(tmpdir, "pyplug.ntp")
    check(app.saveProjectAs(project, TEXT), "saveProjectAs(%s) failed" % project)
    check(app.resetProject(), "resetProject() failed")
    wait_idle()

    loaded = app.loadProject(project)
    wait_idle()
    check(loaded is not None and loaded.getAppID() == app.getAppID(), "the project was not loaded in this window")
    for name in rotos:
        check_no_shape(name, "the reload")
        check(app.getNode(name).getRotoContext().getBaseLayer() is not None,
              "the reloaded Roto node %s has no base layer" % name)
    shaped = app.getNode(shaped_name)
    check(shaped is not None and shaped.getRotoContext().getItemByName("Shape") is not None,
          "the reloaded Roto node %s has no shape Shape" % shaped_name)
    # the file has the Roto contexts of the nodes made by the PyPlugs' scripts and of the one with a shape, not that of
    # the Roto node without a layer outside a PyPlug
    saved = saved_roto_contexts(project)
    check(saved == len(rotos) + 1, "the project saved %d Roto contexts, not %d" % (saved, len(rotos) + 1))
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
