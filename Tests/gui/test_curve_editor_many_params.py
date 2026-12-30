# A plug-in with thousands of secret parameters (a grid of points, one animatable 2D parameter per point): its first
# keyframe, set while its settings panel is open, takes a time about linear in the number of parameters. It was
# quadratic: the first keyframe of a node selects its row in the Curve Editor, and the rows under it (one per
# parameter, the secret ones included) were then selected one after the other, each merged into the selection so far
# and each found by a walk of all the rows of the node. net.natron.test.ManyParams1000 and
# net.natron.test.ManyParams4000 (Tests/OfxTestPlugin/NatronTestPluginManyParams.cpp) have 1000 and 4000 secret
# parameters: the larger one must not take much more than four times the time of the smaller. The test also checks the
# selection that the faster code must keep: the row of the node and every row under it, and the rows shown.
# NatronGuiTest: timeout 600
# (about 15 s on a Mac at -O2, most of it opening the panels)
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

SIZES = {"net.natron.test.ManyParams1000": 1000, "net.natron.test.ManyParams4000": 4000}
for plugin_id in SIZES:
    require_plugin(plugin_id)
SMALL, LARGE = sorted(SIZES, key=SIZES.get)


def curve_editor_tree():
    trees = find_widgets(lambda w: w.objectName() == "CurveEditorTree")
    check(len(trees) == 1, "%d Curve Editor trees" % len(trees))
    return trees[0]


def tree_items(item):
    """item and every item under it."""
    items = [item]
    for i in range(item.childCount()):
        items += tree_items(item.child(i))
    return items


def first_key(node, count):
    """Sets the first keyframe of a parameter of node, its panel open; checks the rows that it selects and shows in the
    Curve Editor; then sets a second keyframe, with the rows of the node selected. Returns the times they took."""
    tree = curve_editor_tree()
    tree.clearSelection()
    wait_idle()
    param = node.getParam("p%d" % (count // 2))
    start = time.perf_counter()
    param.setValueAtTime(1.0, 1, 0)
    wait_idle()
    elapsed = time.perf_counter() - start
    tops = [tree.topLevelItem(i) for i in range(tree.topLevelItemCount())]
    nodes = [item for item in tops if item.text(0) == node.getLabel()]
    check(len(nodes) == 1, "%d rows for %s in the Curve Editor" % (len(nodes), node.getLabel()))
    rows = tree_items(nodes[0])
    # the row of the animated dimension is shown, with its parents; the rows of the other parameters stay hidden
    shown = [item for item in rows if not item.isHidden()]
    check([item.text(0) for item in shown] == [node.getLabel(), param.getLabel(), "x"],
          "%s: the rows shown in the Curve Editor are %r" % (node.getLabel(), [item.text(0) for item in shown]))
    # the row of the node, and every row under it (the hidden ones too), are selected
    unselected = [item.text(0) for item in rows if not item.isSelected()]
    check(not unselected, "%s: %d of the %d rows of the node are not selected: %r"
          % (node.getLabel(), len(unselected), len(rows), unselected[:5]))
    selected = tree.selectedItems()
    check(sorted(id(item) for item in selected) == sorted(id(item) for item in shown),
          "%s: QTreeWidget.selectedItems() has %d rows, expected the %d shown"
          % (node.getLabel(), len(selected), len(shown)))
    start = time.perf_counter()
    param.setValueAtTime(2.0, 10, 0)
    wait_idle()
    second = time.perf_counter() - start
    # the rows are deleted with the panel
    forget_wrappers(tops + rows)
    return elapsed, second


times = {SMALL: [], LARGE: []}
# twice each, alternating, keeping the smaller time: a busy machine slows one run, not both
for plugin_id in (SMALL, LARGE, SMALL, LARGE):
    node = app.createNode(plugin_id)
    check(node is not None, "createNode(%s) failed" % plugin_id)
    open_settings_panel(node)
    times[plugin_id].append(first_key(node, SIZES[plugin_id]))
    # the Curve Editor shows only the nodes whose panel is open
    close_settings_panel(node)
small, large = [[min(t[k] for t in times[plugin_id]) for k in (0, 1)] for plugin_id in (SMALL, LARGE)]
for k, what in enumerate(("first", "second")):
    print("the %s keyframe: %.3f s with %d parameters, %.3f s with %d"
          % (what, small[k], SIZES[SMALL], large[k], SIZES[LARGE]))
# quadratic, it took 11 times longer with four times the parameters (the 0.2 s is for a busy machine)
check(large[0] < 6 * small[0] + 0.2, "the first keyframe takes %.3f s with %d parameters, %.3f s with %d: not linear"
      % (large[0], SIZES[LARGE], small[0], SIZES[SMALL]))
# the second takes about the same time at both sizes; with a selection of one range per row of a parameter (made
# without QItemSelectionModel::Rows) it took 5 times longer with four times the parameters
check(large[1] < 2 * small[1] + 0.3, "the second keyframe takes %.3f s with %d parameters, %.3f s with %d"
      % (large[1], SIZES[LARGE], small[1], SIZES[SMALL]))
