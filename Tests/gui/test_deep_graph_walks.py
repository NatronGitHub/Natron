# The walks of the node graph and of the dope sheet, on the main thread, along a chain of 10000 Dot nodes: they were
# recursions as deep as the chain. Making room below a new node (NodeGui::moveBelowPositionRecursively(): the nodes
# below the selected node move down, one after the other); the dope sheet's search for the time node downstream of a
# Read (a change of its frame range), for the Read upstream of a time node (a change of the TimeOffset), and for the
# nodes upstream of a time node (its settings panel opened again). The last one visited a node once per path to it,
# and listed it as many times: exponential on a chain of diamonds, here 40 Merge nodes. The rows of the dope sheet
# are checked: the Read and the Merge nodes under their TimeOffset, each once, in the order the recursion gave (a node
# has a row once its settings panel was created).
# NatronGuiTest: timeout 600
# (about 45 s on a Mac at -O1, most of it creating the 10000 Dot nodes, which is linear: kept at 10000, the size that
# crashed; a slow CI runner with software OpenGL may take several times longer)
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

DOT = "fr.inria.built-in.Dot"
READ = "fr.inria.built-in.Read"
TIMEOFFSET = "net.sf.openfx.timeOffset"
MERGE = "net.sf.openfx.MergePlugin"
LENGTH = 10000
DIAMONDS = 40
OFFSET_BETWEEN_NODES = 30  # NodeGui::DEFAULT_OFFSET_BETWEEN_NODES

require_plugin(READ)
require_plugin(TIMEOFFSET)
require_plugin(MERGE)


def create(plugin_id, name):
    n = app.createNode(plugin_id)
    check(n is not None, "createNode(%s) failed" % plugin_id)
    n.setScriptName(name)
    n.setLabel(name)  # the text of its row in the dope sheet
    return n


def dope_sheet_rows(label):
    """The texts of the rows under the row of the node labelled label in the dope sheet (node and parameter rows)."""
    views = [w for w in all_widgets() if w.metaObject().className() == "Natron::HierarchyView"]
    check(views, "no dope sheet")
    # iterative, not a recursive nested function: its reference cycle would keep the item wrappers after the rows
    # are deleted (see all_widgets())
    found = []
    for view in views:
        items = [view.topLevelItem(i) for i in range(view.topLevelItemCount())]
        while items:
            item = items.pop()
            if item.text(0) == label:
                found.append(item)
            items += [item.child(i) for i in range(item.childCount())]
    check(len(found) == 1, "%d rows for %s in the dope sheet" % (len(found), label))
    item = found[0]
    return [item.child(i).text(0) for i in range(item.childCount())]


def reopen_settings_panel(node):
    """Closes the settings panel of node and opens it again: the node is added to the dope sheet again."""
    open_settings_panel(node)
    panels = [w for w in all_widgets()
              if w.metaObject().className() in ("Natron::NodeSettingsPanel", "Natron::DockablePanel")
              and w.objectName() == node.getScriptName()]
    check(panels, "no settings panel for %s" % node.getScriptName())
    check(QtCore.QMetaObject.invokeMethod(panels[0], "closePanel"), "closePanel() failed")
    wait_idle()
    open_settings_panel(node)


def timed(what, f):
    start = time.monotonic()
    f()
    wait_idle(120.0)
    print("%s: %.1f s" % (what, time.monotonic() - start))


# Read -> LENGTH Dots, in a column, each one OFFSET_BETWEEN_NODES below the previous one -> TimeOffset
start = time.monotonic()
read = create(READ, "deepRead")
read.setPosition(0, 0)
dot_height = None
previous = read
dots = []
for i in range(LENGTH):
    dot = app.createNode(DOT)
    check(dot is not None, "createNode(Dot) failed")
    if dot_height is None:
        dot_height = dot.getSize()[1]
        y = read.getPosition()[1] + read.getSize()[1] + OFFSET_BETWEEN_NODES
    else:
        y += dot_height + OFFSET_BETWEEN_NODES
    dot.setPosition(0, y)
    check(dot.connectInput(0, previous), "Dot %d not connected" % i)
    dots.append(dot)
    previous = dot
offset = create(TIMEOFFSET, "deepTimeOffset")
offset.setPosition(0, y + dot_height + OFFSET_BETWEEN_NODES)
check(offset.connectInput(0, previous), "TimeOffset not connected")
wait_idle(120.0)
print("chain of %d Dots built: %.1f s" % (LENGTH, time.monotonic() - start))

# the dope sheet, downstream of the Read and upstream of the TimeOffset
timed("Read's frame range changed", lambda: read.getParam("firstFrame").setValue(2))
timed("TimeOffset changed", lambda: offset.getParam("timeOffset").setValue(3))
timed("TimeOffset's settings panel opened again", lambda: reopen_settings_panel(offset))
timed("Read's settings panel opened again", lambda: reopen_settings_panel(read))
rows = dope_sheet_rows("deepTimeOffset")
check(rows.count("deepRead") == 1, "the Read is not once under the TimeOffset in the dope sheet: %r" % rows)

# a Dot inserted below the first Dot, with the keyboard shortcut: the Dots below it move down, the last one too
last_y = dots[-1].getPosition()[1]
app.clearSelection()
app.selectNode(dots[0], True)
timed("Dot inserted", lambda: NatronGuiTest.sendKey("NodeGraph", "."))
check(dots[1].getInput(0) is not None and not same_node(dots[1].getInput(0), dots[0]),
      "no Dot inserted between the first two Dots: %r" % (dots[1].getInput(0),))
check(dots[-1].getPosition()[1] > last_y, "the last Dot did not move down: y %r, was %r" % (dots[-1].getPosition()[1], last_y))

# a chain of diamonds: top -> (a, b) -> Merge -> (a, b) -> Merge ... -> TimeOffset
start = time.monotonic()
top = create(READ, "diamondRead")
previous = top
merges = []
for i in range(DIAMONDS):
    a = app.createNode(DOT)
    b = app.createNode(DOT)
    merge = create(MERGE, "diamondMerge%d" % i)
    merges.append(merge.getScriptName())
    check(a is not None and b is not None and merge is not None, "diamond %d not created" % i)
    a.connectInput(0, previous)
    b.connectInput(0, previous)
    check(merge.connectInput(0, a) and merge.connectInput(1, b), "diamond %d not connected" % i)
    previous = merge
diamond_offset = create(TIMEOFFSET, "diamondTimeOffset")
check(diamond_offset.connectInput(0, previous), "TimeOffset not connected below the diamonds")
wait_idle(120.0)
print("chain of %d diamonds built: %.1f s" % (DIAMONDS, time.monotonic() - start))
# A node is in the dope sheet once its settings panel was created: the TimeOffset first, then the Read and the Merge
# nodes, each of which finds the TimeOffset downstream (all the panels stay open)
max_panels = natron.getSettings().getParam("maxPanels")
saved_max_panels = max_panels.getValue()
max_panels.setValue(0)  # unlimited: a closed panel removes its node from the dope sheet
open_settings_panel(diamond_offset)
timed("Read and Merge nodes added to the dope sheet", lambda: [open_settings_panel(app.getNode(n)) for n in ["diamondRead"] + merges])
timed("TimeOffset below the diamonds: settings panel opened again", lambda: reopen_settings_panel(diamond_offset))
timed("TimeOffset below the diamonds changed", lambda: diamond_offset.getParam("timeOffset").setValue(3))
# each node once, from the TimeOffset up: the Merge nodes from the last one, then the Read (the Dots have no row)
expected = list(reversed(merges)) + ["diamondRead"]
rows = [r for r in dope_sheet_rows("diamondTimeOffset") if r in expected]
check(rows == expected, "rows under the TimeOffset below the diamonds: %r, expected %r" % (rows, expected))
max_panels.setValue(saved_max_panels)

# A drag of the clip of a TimeOffset node in the dope sheet moves it: its offset, a double parameter in the TimeOffset
# plug-in of openfx-misc (version 2), was cast to an integer parameter, which failed an assertion
# (moveTimeOffset()), as the placement of its clip did (computeTimeOffsetRange()).
drag_read = create(READ, "dragRead")
drag_read.getParam("firstFrame").setValue(1)
drag_read.getParam("lastFrame").setValue(100)
drag_offset = create(TIMEOFFSET, "dragTimeOffset")
check(drag_offset.connectInput(0, drag_read), "TimeOffset not connected below the Read")
wait_idle()
max_panels.setValue(0)
open_settings_panel(drag_offset)
open_settings_panel(drag_read)
dope_sheet_tab = False
for i in range(1, 20):
    pane = app.getTabWidget("pane%d" % i)
    for t in range(pane.count() if pane is not None else 0):
        if pane.getTabLabel(t) == "Dope Sheet":
            pane.setCurrentIndex(t)
            dope_sheet_tab = True
check(dope_sheet_tab, "no Dope Sheet tab")
wait_idle()
views = [w for w in all_widgets() if w.metaObject().className() == "Natron::DopeSheetView"]
check(len(views) == 1 and views[0].isVisible(), "no visible dope sheet view")
views[0].setObjectName("natronTestDopeSheetView")
NatronGuiTest.sendKey("natronTestDopeSheetView", "F")  # frame the clips
wait_idle()
hierarchy = [w for w in all_widgets() if w.metaObject().className() == "Natron::HierarchyView"][0]
rows = []
items = [hierarchy.topLevelItem(k) for k in range(hierarchy.topLevelItemCount())]
while items:
    item = items.pop()
    if item.text(0) == "dragTimeOffset":
        rows.append(item)
    items += [item.child(k) for k in range(item.childCount())]
check(len(rows) == 1, "%d rows for dragTimeOffset" % len(rows))
y = hierarchy.visualItemRect(rows[0]).center().y()
del rows, item  # no item wrapper outlives its use (see all_widgets())
x = views[0].width() // 2
offset_param = drag_offset.getParam("timeOffset")
before = offset_param.getValue()
NatronGuiTest.penEvent("natronTestDopeSheetView", "press", x, y)
NatronGuiTest.penEvent("natronTestDopeSheetView", "move", x + 40, y)
NatronGuiTest.penEvent("natronTestDopeSheetView", "move", x + 80, y)
NatronGuiTest.penEvent("natronTestDopeSheetView", "release", x + 80, y)
wait_idle()
check(offset_param.getValue() > before, "the drag did not move the TimeOffset: offset %r, was %r" % (offset_param.getValue(), before))
max_panels.setValue(saved_max_panels)
