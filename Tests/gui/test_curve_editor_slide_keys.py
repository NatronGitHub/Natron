# Regression test: a drag of a slider whose every value makes the plug-in rewrite the keys of many parameters from its
# kOfxActionInstanceChanged, outside an edit block, takes a time proportional to the number of parameters, not to its
# square. A warp grid does this when its number of divisions changes: it deletes the keys of its points and sets new
# ones, at each value of the drag. Each key set or deleted made the Curve Editor walk the rows and the curves of the
# node, and a drag of the Divisions slider from 5 to 20 on a keyed grid took minutes. The integer parameter "slide" of
# net.natron.test.ManyKeys (Tests/OfxTestPlugin/NatronTestPluginManyKeys.cpp) deletes all the keys of its 600 2D
# parameters and sets two keys of each at each user edit; net.natron.test.ManyKeysSmall does the same with 150. The
# test drags the slider of each plug-in, pixel by pixel, from 0 to STEPS, and undoes it, twice, in turn, and keeps the
# shortest time of each: the ratio of the times must stay well below that of the square of the parameters. The rows of
# the parameters are shown and their keys have the last value after the drag and after its undo.
# NatronGuiTest: timeout 400 (four values of a slider that rewrite the keys of 600 parameters, twice)
# NatronGuiTest: serial (a ratio of two times, which the tests running beside it would change)
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

MANY = "net.natron.test.ManyKeys"
MANY_SMALL = "net.natron.test.ManyKeysSmall"
TREE = "CurveEditorTree"
N = 600  # the parameters of MANY
SMALL = 150  # those of MANY_SMALL
STEPS = 4  # the last value of the drag of "slide", from 0
# the most that the time of the drag with N parameters may be, as a multiple of the time with SMALL parameters:
# N / SMALL = 4 for a time proportional to the parameters, 16 for their square; 3.6 to 4.8 measured with the fix (7
# runs), 15.7 to 16.2 without (3 runs; Debug -O1, Linux)
MAX_RATIO = 8.0
ROUNDS = 2  # the measurements of each plug-in, in turn
T = 1  # the frame of the keys, and T + 10
require_plugin(GENERATOR)
require_plugin(MANY)
require_plugin(MANY_SMALL)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
fit_viewer()
show_tab("CurveEditor")
cx, cy = rod_center(gen)
v = app.getViewer("Viewer1")


def shown_rows():
    """The number of rows of the Curve Editor's tree named p<i>, not hidden."""
    view = find_widget(TREE)
    n = 0
    for text, index in tree_rows(view):
        if text and text.startswith("p") and text[1:].isdigit() and not view.isRowHidden(index.row(), index.parent()):
            n += 1
    return n


def check_keys(node, n, value, what):
    """The n parameters of node have keys at T and T + 10, both dimensions, of value, and their rows are shown."""
    params = [node.getParam("p%d" % i) for i in range(n)]
    for t in (T, T + 10):
        keys = sum(1 for p in params for d in range(2) if p.getKeyIndex(t, d) >= 0)
        check(keys == 2 * n, "%s: %d keys at frame %d, not %d" % (what, keys, t, 2 * n))
        wrong = [p.getScriptName() for p in params
                 if p.getValueAtTime(t, 0) != value or p.getValueAtTime(t, 1) != value]
        check(not wrong, "%s: %d parameters are not %g at frame %d, e.g. %s" % (what, len(wrong), value, t, wrong[:3]))
    check(shown_rows() == n, "%s: %d rows of the Curve Editor are shown, not %d" % (what, shown_rows(), n))


def drag_slider(node, last):
    """Drags the slider of "slide" from its left end, pixel by pixel, until its value is last; returns the values seen
    and the time of the drag, until the GUI is idle."""
    w = param_widgets("slide", "ScaleSliderQWidget")
    check(len(w) == 1, "%d sliders of slide" % len(w))
    w = w[0]
    left, none = QtCore.Qt.LeftButton, QtCore.Qt.NoButton
    value = node.getParam("slide").getValue
    seen = [value()]

    def send(kind, x, button, buttons):
        q = QtCore.QPointF(x, w.height() // 2)
        QtWidgets.QApplication.sendEvent(w, QtGui.QMouseEvent(kind, q, QtCore.QPointF(w.mapToGlobal(q.toPoint())),
                                                              button, buttons, QtCore.Qt.NoModifier))
        QtCore.QCoreApplication.processEvents()
        if seen[-1] != value():
            seen.append(value())

    start = time.monotonic()
    x = 0
    send(QtCore.QEvent.MouseButtonPress, x, left, left)
    while value() != last and x < w.width():
        x += 1
        send(QtCore.QEvent.MouseMove, x, none, left)
    send(QtCore.QEvent.MouseButtonRelease, x, left, none)
    wait_idle(600.0)
    return seen, time.monotonic() - start


def create(plugin, n):
    """A node of plugin, with n parameters p<i>."""
    node = app.createNode(plugin)
    check(node is not None, "createNode(%s) failed" % plugin)
    check(node.connectInput(0, gen), "%s: input not connected" % plugin)
    check(node.getParam("p%d" % (n - 1)) is not None and node.getParam("p%d" % n) is None,
          "%s has not %d parameters p<i>" % (plugin, n))
    return node


def run(node, n):
    """Drags the slider of node (n parameters) from 0 to STEPS and undoes it, each timed, and checks the keys after
    each. Returns the total time."""
    # (connectInput() returns False if the input is connected already: the viewer would show another node, and this
    # one's overlay would get no key)
    check(viewer.connectInput(0, node), "%s not connected to the viewer" % node.getScriptName())
    open_settings_panel(node)
    v.seek(T)
    wait_idle()
    check(node.getParam("slide").getValue() == 0, "slide is %d, not 0" % node.getParam("slide").getValue())
    set_test_plugin_counter("ManyKeys.slides", 0)
    seen, total = drag_slider(node, STEPS)
    print("TIMING the drag of slide with %d parameters, values %r: %.2f s" % (n, seen, total))
    check(seen[-1] == STEPS, "the drag of slide stopped at %d: %r" % (seen[-1], seen))
    slides = test_plugin_counter("ManyKeys.slides")
    check(slides == len(seen) - 1, "the plug-in saw %d changes of slide, not %d (%r)" % (slides, len(seen) - 1, seen))
    check_keys(node, n, STEPS, "after the drag")
    start = time.monotonic()
    NatronGuiTest.sendKey(node.getScriptName(), "Ctrl+Z")  # in its settings panel
    wait_idle(600.0)
    elapsed = time.monotonic() - start
    print("TIMING its undo: %.2f s" % elapsed)
    total += elapsed
    check(node.getParam("slide").getValue() == 0, "the undo left slide at %d" % node.getParam("slide").getValue())
    check_keys(node, n, 0, "after the undo")
    close_settings_panel(node)
    viewer.disconnectInput(0)
    wait_idle()
    return total


small_node = create(MANY_SMALL, SMALL)
large_node = create(MANY, N)
small = large = None
for r in range(ROUNDS):
    s = run(small_node, SMALL)
    small = s if small is None else min(small, s)
    s = run(large_node, N)
    large = s if large is None else min(large, s)
ratio = large / small
print("TIMING ratio %d / %d parameters, shortest of %d: %.1f (%.2f s, %.2f s)"
      % (N, SMALL, ROUNDS, ratio, large, small))
check(ratio < MAX_RATIO, "the drags of %d parameters took %.1f times as long as those of %d (%.2f s, %.2f s), more "
      "than %g" % (N, ratio, SMALL, large, small, MAX_RATIO))
