# Opening the settings panel of a node adds the node to the Dope Sheet, which expands the row of each parameter that
# has several dimensions. The Dope Sheet view answered each expansion (QTreeWidget::itemExpanded) by recomputing the
# rows of the nodes below it, which lays out the whole tree: with thousands of 2D parameters (a grid of points), opening
# the panel took a time quadratic in their number. The rows are now expanded with the signals of the view blocked, and
# the view is told once per node: the number of itemExpanded signals must not grow with the number of parameters.
# net.natron.test.ManyParams1000 and net.natron.test.ManyParams4000 (Tests/OfxTestPlugin/NatronTestPluginManyParams.cpp)
# have 1000 and 4000 Double2D parameters.
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

SIZES = {"net.natron.test.ManyParams1000": 1000, "net.natron.test.ManyParams4000": 4000}
for plugin_id in SIZES:
    require_plugin(plugin_id)

views = find_widgets(lambda w: w.metaObject().className() == "Natron::HierarchyView")
check(len(views) == 1, "%d Dope Sheet hierarchy views" % len(views))
expanded = []
views[0].itemExpanded.connect(lambda item: expanded.append(item))

signals = {}
for plugin_id in sorted(SIZES, key=SIZES.get):
    node = app.createNode(plugin_id)
    check(node is not None, "createNode(%s) failed" % plugin_id)
    wait_idle()
    del expanded[:]
    start = time.perf_counter()
    open_settings_panel(node)
    elapsed = time.perf_counter() - start
    signals[plugin_id] = len(expanded)
    print("%s: the panel opened in %.3f s, the Dope Sheet expanded %d rows one by one"
          % (plugin_id, elapsed, len(expanded)))
    close_settings_panel(node)
small, large = [signals[p] for p in sorted(SIZES, key=SIZES.get)]
# one per row was 1000 and 4000; the rows of a node are now one signal, and the node's own row another
check(large <= small and large < 10, "the Dope Sheet expanded %d rows one by one with %d parameters, %d with %d"
      % (small, min(SIZES.values()), large, max(SIZES.values())))
