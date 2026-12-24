"""The splitters and the windows of the panes from Python (PyTabWidget, GuiApp.restoreDefaultLayout()).

A split pane is in a splitter: getSplitterOrientation() tells whether the two panes are side by side or one above the
other, getSplitterSizes() gives the sizes of its sides and setSplitterSizes() changes them. A pane that fills its window
has no splitter: the three raise RuntimeError for it. isFloating(), getWindowGeometry() and setWindowGeometry() give and change the window of a pane, the
main window or a floating one. restoreDefaultLayout() brings back the default layout.
"""
import NatronEngine
from natronpanes import *

Orientation = NatronEngine.Natron.OrientationEnum
default = layout_description()


def check_raises(error, call, what):
    try:
        call()
    except error:
        return
    check(False, "%s did not raise %s" % (what, error.__name__))


home = app.getTabWidget(pane_of(NODE_GRAPH_LABEL)[0])
check(not home.isFloating(), "the pane of the node graph is floating")

# a pane split side by side, then one above the other: the two sides of each splitter
beside = keep(home.splitHorizontally())
wait_idle()
check(home.getSplitterOrientation() == Orientation.eOrientationHorizontal,
      "splitHorizontally(): %r" % home.getSplitterOrientation())
check(beside.getSplitterOrientation() == Orientation.eOrientationHorizontal, "the new pane's splitter")
sizes = home.getSplitterSizes()
check(len(sizes) == 2 and all(s > 0 for s in sizes), "the splitter sizes %r" % sizes)
check(beside.getSplitterSizes() == sizes, "the new pane has another splitter: %r" % beside.getSplitterSizes())
below = keep(beside.splitVertically())
wait_idle()
check(below.getSplitterOrientation() == Orientation.eOrientationVertical,
      "splitVertically(): %r" % below.getSplitterOrientation())
check(beside.getSplitterOrientation() == Orientation.eOrientationVertical, "the split pane's splitter")
# (the heights: the panes side by side may be at their minimum widths in a small window)
sizes = beside.getSplitterSizes()
total = sum(sizes)
wanted = [total // 4, total - total // 4]
beside.setSplitterSizes(wanted)
wait_idle()
got = beside.getSplitterSizes()
print("splitter sizes: %r -> %r (asked %r)" % (sizes, got, wanted))
check(abs(got[0] - wanted[0]) <= 2 and abs(got[1] - wanted[1]) <= 2, "setSplitterSizes(%r): %r" % (wanted, got))
check(below.getSplitterSizes() == got, "the other side of the splitter has %r" % below.getSplitterSizes())
check(pane_widget(beside.getScriptName()).height() < pane_widget(below.getScriptName()).height(),
      "the top pane is not lower than the bottom one")
check_raises(ValueError, lambda: beside.setSplitterSizes([100]), "setSplitterSizes() with one size")
check_raises(ValueError, lambda: beside.setSplitterSizes([0, 100]), "setSplitterSizes() with a size 0")

# a floating pane fills its window: no splitter; its window moves and resizes
below.floatPane()
wait_idle()
check(below.isFloating(), "floatPane(): not floating")
check_raises(RuntimeError, below.getSplitterSizes, "getSplitterSizes() of a pane that fills its window")
check_raises(RuntimeError, below.getSplitterOrientation, "getSplitterOrientation() of a pane that fills its window")
check_raises(RuntimeError, lambda: below.setSplitterSizes([100, 100]), "setSplitterSizes() of a pane that fills its window")
below.setWindowGeometry(120, 140, 400, 300)
wait_idle()
geometry = below.getWindowGeometry()
print("floating window geometry: %r" % (geometry,))
check(geometry[2:] == [400, 300], "the size of the floating window: %r" % (geometry,))
window = win(pane_widget(below.getScriptName()))
check(class_name(window) == "Natron::FloatingWidget", "the window of the floating pane is a %s" % class_name(window))
check((window.width(), window.height()) == (400, 300), "the floating window is %dx%d" % (window.width(), window.height()))
check_raises(ValueError, lambda: below.setWindowGeometry(0, 0, 0, 300), "setWindowGeometry() of width 0")
# the main window
main_geometry = home.getWindowGeometry()
check(main_geometry[2:] == [main_window().width(), main_window().height()], "the main window geometry %r" % (main_geometry,))

# restoreDefaultLayout(): the floating window is closed and the default panes are back
app.restoreDefaultLayout()
process_deferred_deletes()
check(floating_windows() == [], "a floating window after restoreDefaultLayout(): %r" % floating_windows())
check(layout_description() == default, "restoreDefaultLayout(): %r, not %r" % (layout_description(), default))
check_raises(RuntimeError, below.getWindowGeometry, "getWindowGeometry() of a pane that restoreDefaultLayout() closed")
