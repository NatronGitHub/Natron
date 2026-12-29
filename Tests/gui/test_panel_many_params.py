# A plug-in with thousands of secret parameters (a grid of points, one animatable 2D parameter per point): opening its
# settings panel takes a time about linear in the number of parameters. It was cubic: after each new row, the panel
# looked for its bottom spacer, the last row of its grid layout, with one QGridLayout::itemAtPosition() (a walk of
# all the items) per row, from the top; and each parameter was looked up in the list of the parameters of the panel.
# net.natron.test.ManyParams1000 and net.natron.test.ManyParams4000 (Tests/OfxTestPlugin/NatronTestPluginManyParams.cpp)
# have 1000 and 4000 secret parameters: the larger panel must not take much more than four times the time of the
# smaller.
# The test also checks the layout that the faster code must keep: one bottom spacer, on the last row of the grid of
# the page, one row per parameter, and the visible parameters in the order of the page.
# NatronGuiTest: timeout 600
# (about 10 s on a Mac at -O2; it was over a minute when opening the panel was cubic)
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

SIZES = {"net.natron.test.ManyParams1000": 1000, "net.natron.test.ManyParams4000": 4000}
for plugin_id in SIZES:
    require_plugin(plugin_id)
SMALL, LARGE = sorted(SIZES, key=SIZES.get)


def check_layout(node, count):
    """The page of the parameters of node, in its panel, has one bottom spacer, on the last row of its grid: one row per
    parameter."""
    panel = settings_panel(node)
    widgets = panel.findChildren(QtWidgets.QWidget)
    amount = [w for w in widgets if w.property("paramName") == "amount"]
    after = [w for w in widgets if w.property("paramName") == "after"]
    check(amount and after, "%s: no widget for the parameter amount or after" % node.getScriptName())
    # each page has its spacer (the Node page too): the one of the page of the parameters
    spacers = [w for w in panel.findChildren(QtWidgets.QWidget, "emptyWidget")
               if w.parentWidget().isAncestorOf(amount[0])]
    check(len(spacers) == 1, "%s: %d bottom spacers in the page of the parameters, expected 1"
          % (node.getScriptName(), len(spacers)))
    page = spacers[0].parentWidget()
    layout = page.layout()
    check(isinstance(layout, QtWidgets.QGridLayout), "the bottom spacer is not in a grid layout: %r" % layout)
    position = tuple(layout.getItemPosition(layout.indexOf(spacers[0])))
    print("%s: the bottom spacer is at %r (row, column, rows, columns) in a grid of %d rows"
          % (node.getScriptName(), position, layout.rowCount()))
    # amount, grid0, the parameters, grid1, after (and the parameters that Natron adds to a generator), then the spacer
    check(position == (layout.rowCount() - 1, 0, 1, 2) and layout.rowCount() >= count + 5,
          "%s: the bottom spacer is at %r (row, column, rows, columns) in a grid of %d rows, expected on the last row "
          "of at least %d" % (node.getScriptName(), position, layout.rowCount(), count + 5))
    # the visible parameters are in the order of the page, above the spacer
    heights = [amount[0].mapTo(page, QtCore.QPoint(0, 0)).y(), after[0].mapTo(page, QtCore.QPoint(0, 0)).y(),
               spacers[0].y()]
    check(heights == sorted(heights), "%s: amount, after and the spacer are at the heights %r"
          % (node.getScriptName(), heights))

times = {SMALL: [], LARGE: []}
# twice each, alternating, keeping the smaller time: a busy machine slows one run, not both
for plugin_id in (SMALL, LARGE, SMALL, LARGE):
    node = app.createNode(plugin_id)
    check(node is not None, "createNode(%s) failed" % plugin_id)
    wait_idle()
    start = time.perf_counter()
    open_settings_panel(node)
    times[plugin_id].append(time.perf_counter() - start)
    check_layout(node, SIZES[plugin_id])
    close_settings_panel(node)
small, large = min(times[SMALL]), min(times[LARGE])
print("opening the panel: %.3f s with %d parameters, %.3f s with %d" % (small, SIZES[SMALL], large, SIZES[LARGE]))
# cubic, it took 15 times longer with four times the parameters (the 0.2 s is for a busy machine)
check(large < 6 * small + 0.2, "opening the panel takes %.3f s with %d parameters, %.3f s with %d: not linear"
      % (large, SIZES[LARGE], small, SIZES[SMALL]))
