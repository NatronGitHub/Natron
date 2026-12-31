# Regression test: a plug-in's edit that sets a key of many parameters at once, its undo, its redo and the deletion of
# the keys take a time proportional to the number of parameters, not to its square. Each new key made the Curve Editor
# show the row of its parameter and its curve: it walked the selected rows and all the curves of the node
# (NodeCurveEditorElement::checkVisibleState(), CurveWidget::showCurvesAndHideOthers()), and its selection change
# walked them all again, for every key; the Dope Sheet looked for an animated parameter of the node at each key. Set Key
# on a warp grid of 24 x 24 points froze Natron for a minute and a half, and its undo for more than a minute. In the
# viewer, the overlay of net.natron.test.ManyKeys (Tests/OfxTestPlugin/NatronTestPluginManyKeys.cpp) sets a key of all
# its 600 2D parameters when K is pressed, and deletes them when L is pressed, each in one edit block;
# net.natron.test.ManyKeysSmall does the same with 150 parameters. The test times the edits of each plug-in twice, in
# turn, and keeps the shortest time of each: four times the parameters took 3.4 to 4.1 times as long with the fix (each
# key costs about the same time; 7 runs), and 10.3 to 11.0 times as long with it reverted (3 runs; Debug -O1, Linux).
# The rows of the parameters are shown and their curves drawn (Select All in the Curve Editor selects their keys) after
# each edit, as before.
# NatronGuiTest: timeout 300 (the edits of 600 parameters, twice: about 60 s with the fix in a Debug build)
# NatronGuiTest: serial (a ratio of two times, which the tests running beside it would change)
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

MANY = "net.natron.test.ManyKeys"
MANY_SMALL = "net.natron.test.ManyKeysSmall"
CE = "curveEditor"
TREE = "CurveEditorTree"
N = 600  # the parameters of MANY
SMALL = 150  # those of MANY_SMALL
# the most that the time of the edits with N parameters may be, as a multiple of the time with SMALL parameters:
# N / SMALL = 4 for a time proportional to the parameters, 16 for their square; 3.4 to 4.1 measured with the fix, 10.3
# to 11.0 without: under 2 times of margin on each side. If a loaded runner ever makes it fail, loosen it rather than
# retry: test_curve_editor_slide_keys.py catches the same regression with a wider margin.
MAX_RATIO = 7.0
ROUNDS = 2  # the measurements of each plug-in, in turn
require_plugin(GENERATOR)
require_plugin(MANY)
require_plugin(MANY_SMALL)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
fit_viewer()
show_tab("CurveEditor")
cx, cy = rod_center(gen)
v = app.getViewer("Viewer1")
params = []  # the parameters of the node of run()


def timed(what, step, target="Viewer1"):
    """Runs step (a key in target), waits until the GUI is idle, and returns how long it took."""
    start = time.monotonic()
    NatronGuiTest.sendKey(target, step)
    wait_idle(600.0)
    elapsed = time.monotonic() - start
    print("TIMING %s: %.2f s" % (what, elapsed))
    return elapsed


def keys_at(t):
    """The number of (parameter, dimension) with a key at frame t."""
    return sum(1 for p in params for d in range(2) if p.getKeyIndex(t, d) >= 0)


def focus_viewer():
    """The mouse over the viewer: the keys go to it again (Select All in the Curve Editor took the focus)."""
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
    wait_idle()


def shown_rows():
    """The number of rows of the Curve Editor's tree named p<i>, not hidden."""
    view = find_widget(TREE)
    n = 0
    for text, index in tree_rows(view):
        if text and text.startswith("p") and text[1:].isdigit() and not view.isRowHidden(index.row(), index.parent()):
            n += 1
    return n


def selected_keys():
    """The keys that Select All selects in the Curve Editor: those of the curves it shows."""
    NatronGuiTest.sendKey(CE, "Ctrl+A")
    wait_idle()
    return len(NatronGuiTest.getCurveEditorSelection())


def create(plugin, n):
    """A node of plugin, with n parameters p<i>, its settings panel not opened."""
    node = app.createNode(plugin)
    check(node is not None, "createNode(%s) failed" % plugin)
    check(node.connectInput(0, gen), "%s: input not connected" % plugin)
    check(all(node.getParam("p%d" % i) is not None for i in range(n)), "%s has not %d parameters p<i>" % (plugin, n))
    check(node.getParam("p%d" % n) is None, "%s has more than %d parameters p<i>" % (plugin, n))
    return node


def run(node, n, t, first):
    """With node (n parameters) in the viewer and its panel open, sets keys on its parameters at frame t, undoes,
    redoes, deletes them and undoes the deletion, each timed, and checks the keys and the rows of the Curve Editor after
    each; then removes the keys (not timed) and closes the panel. The first time, an edit and its undo come first, not
    timed: the first keys build the rows of the node in the Curve Editor and the Dope Sheet. Returns the total time of
    the edits."""
    # (connectInput() returns False if the input is connected already: the viewer would show another node, and this
    # one's overlay would get no key)
    check(viewer.connectInput(0, node), "%s not connected to the viewer" % node.getScriptName())
    open_settings_panel(node)
    params[:] = [node.getParam("p%d" % i) for i in range(n)]
    focus_viewer()
    v.seek(t)
    wait_idle()
    if first:
        for step in ("K", "Ctrl+Z"):
            NatronGuiTest.sendKey("Viewer1", step)
            wait_idle(600.0)
    check(keys_at(t) == 0 and shown_rows() == 0, "before K: %d keys, %d rows shown" % (keys_at(t), shown_rows()))
    total = timed("Set Key on %d 2D parameters" % n, "K")
    check(keys_at(t) == 2 * n, "K set %d keys, not %d" % (keys_at(t), 2 * n))
    check(shown_rows() == n, "after K, %d rows of the Curve Editor are shown, not %d" % (shown_rows(), n))
    check(selected_keys() == 2 * n,
          "after K, the Curve Editor shows the curves of %d keys, not %d" % (selected_keys(), 2 * n))
    focus_viewer()
    total += timed("its Undo", "Ctrl+Z")
    check(keys_at(t) == 0, "the undo of K left %d keys" % keys_at(t))
    check(shown_rows() == 0, "after the undo of K, %d rows are still shown" % shown_rows())
    total += timed("its Redo", redo_shortcut())
    check(keys_at(t) == 2 * n, "the redo of K set %d keys" % keys_at(t))
    check(shown_rows() == n, "after the redo of K, %d rows are shown, not %d" % (shown_rows(), n))
    total += timed("Delete Key", "L")
    check(keys_at(t) == 0, "L left %d keys" % keys_at(t))
    check(shown_rows() == 0, "after L, %d rows are still shown" % shown_rows())
    total += timed("its Undo", "Ctrl+Z")
    check(keys_at(t) == 2 * n, "the undo of L gave back %d keys" % keys_at(t))
    check(shown_rows() == n, "after the undo of L, %d rows are shown, not %d" % (shown_rows(), n))
    print("TIMING the edits with %d parameters: %.2f s" % (n, total))
    for p in params:  # not on the undo stack: the next round's K is a new step
        p.removeAnimation(0)
        p.removeAnimation(1)
    wait_idle(600.0)
    check(keys_at(t) == 0, "removeAnimation() left %d keys" % keys_at(t))
    close_settings_panel(node)
    viewer.disconnectInput(0)
    wait_idle()
    return total


small_node = create(MANY_SMALL, SMALL)
large_node = create(MANY, N)
small = large = None
for r in range(ROUNDS):
    t = 1 + 10 * r
    s = run(small_node, SMALL, t, r == 0)
    small = s if small is None else min(small, s)
    s = run(large_node, N, t, r == 0)
    large = s if large is None else min(large, s)
ratio = large / small
print("TIMING ratio %d / %d parameters, shortest of %d: %.1f (%.2f s, %.2f s)"
      % (N, SMALL, ROUNDS, ratio, large, small))
check(ratio < MAX_RATIO, "the edits of %d parameters took %.1f times as long as those of %d (%.2f s, %.2f s), more "
      "than %g" % (N, ratio, SMALL, large, small, MAX_RATIO))
