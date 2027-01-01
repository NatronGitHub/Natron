# Helpers shared by the GUI tests (Natron --test test_*.py); see Documentation/source/devel/guitesting.rst.
# The test script directory is on sys.path, so a test does "from natrontest import *".
import ctypes
import ctypes.util
import gc
import importlib
import math
import os
import struct
import sys
import time
import zlib

import NatronGui
import NatronGuiTest
# the helpers that the GUI tests use as the headless tests do
from natronheadless import TRACKER_PLUGINS, check_raises, input_index, set_option  # noqa: F401

natron = NatronGui.natron

# In CI, the GUI tests only run where the job enables them (NATRON_GUI_TESTS=1): Natron --test skips
# them itself (exit status 77) before it starts.

GENERATOR = "net.natron.test.Generator"  # fills its output with 0.5 (Tests/OfxTestPlugin)


def require_plugin(*plugin_ids):
    """Skip the test if one of the plug-ins is not available (e.g. openfx-misc is not on OFX_PLUGIN_PATH, or a PyPlug
    not on NATRON_PLUGIN_PATH).

    A missing test plug-in fails the test under ctest, which puts them on the paths: an OFX one (net.natron.test.*) on
    OFX_PLUGIN_PATH, a PyPlug (fr.natron.test.*, Tests/data/pyplugs) on NATRON_PLUGIN_PATH. The plug-ins are checked in
    order: the first one missing fails or skips the test.
    """
    available = natron.getPluginIDs()
    for plugin_id in plugin_ids:
        if plugin_id in available:
            continue
        check(not (plugin_id.startswith("net.natron.test.") and os.environ.get("NATRON_TESTS_OFX_PLUGIN_BINARY")),
              "test plug-in %s not found: the build of Tests/OfxTestPlugin is broken" % plugin_id)
        check(not (plugin_id.startswith("fr.natron.test.") and os.environ.get("NATRON_PLUGIN_PATH")),
              "test PyPlug %s not found on NATRON_PLUGIN_PATH=%s: it doesn't load"
              % (plugin_id, os.environ.get("NATRON_PLUGIN_PATH")))
        NatronGuiTest.skip("plug-in %s not found (OFX_PLUGIN_PATH=%s, NATRON_PLUGIN_PATH=%s)"
                           % (plugin_id, os.environ.get("OFX_PLUGIN_PATH", ""),
                              os.environ.get("NATRON_PLUGIN_PATH", "")))


def require_ocio():
    """Skip the test without an OpenColorIO config: the Write nodes of openfx-io fail ("Invalid OCIO config")."""
    if not os.environ.get("OCIO"):
        NatronGuiTest.skip("OCIO is not set to an OpenColorIO config")


def qt_modules():
    """QtCore, QtGui and QtWidgets, from the PySide that NatronGui loaded (the one of Natron's Qt).

    Not QT_API: Python reads the environment before Natron sets it.
    """
    pyside = "PySide6" if "PySide6.QtCore" in sys.modules else "PySide2"
    return tuple(importlib.import_module(pyside + "." + name) for name in ("QtCore", "QtGui", "QtWidgets"))


def _widgets_only(widgets):
    """The elements of widgets (a list from QApplication) that are QWidget wrappers.

    Shiboken finds the wrapper of a C++ object by its address. The wrapper of an object that is not a QObject (e.g. a
    QTreeWidgetItem of the dope sheet) stays registered after C++ deletes the object, while Python still references
    it, and a widget made later at that address comes back as that wrapper, which has no metaObject(). gc.collect()
    first frees the wrappers that only a reference cycle keeps (e.g. a recursive nested function); a widget whose
    address still matches a stale wrapper is missing from the list.
    """
    QtWidgets = qt_modules()[2]
    return [w for w in widgets if isinstance(w, QtWidgets.QWidget)]


def all_widgets():
    """QApplication.allWidgets(), without the stale wrappers of other objects (see _widgets_only())."""
    gc.collect()
    return _widgets_only(qt_modules()[2].QApplication.allWidgets())


def top_level_widgets():
    """QApplication.topLevelWidgets(), without the stale wrappers of other objects (see _widgets_only())."""
    gc.collect()
    return _widgets_only(qt_modules()[2].QApplication.topLevelWidgets())


def tree_rows(view):
    """The (text, QModelIndex) pairs of the rows of view, a QTreeView.

    Every row at any depth, not in the view's order. Read through the model, with no QTreeWidgetItem wrapper (see
    the GUI testing guide); use an index before the rows change.
    """
    model = view.model()
    rows = []
    parents = [qt_modules()[0].QModelIndex()]  # the root
    while parents:
        parent = parents.pop()
        for row in range(model.rowCount(parent)):
            index = model.index(row, 0, parent)
            rows.append((index.data(), index))
            parents.append(index)
    return rows


def tree_children(index):
    """The texts of the rows under the row at index (a QModelIndex from tree_rows())."""
    model = index.model()
    return [model.index(row, 0, index).data() for row in range(model.rowCount(index))]


def _test_plugin_library():
    """The test plug-in library that Natron loaded (same counters); skips the test if it is not known."""
    path = os.environ.get("NATRON_TESTS_OFX_PLUGIN_BINARY")
    if not path or not os.path.exists(path):
        NatronGuiTest.skip("NATRON_TESTS_OFX_PLUGIN_BINARY is not set")
    return ctypes.CDLL(path)


def test_plugin_counter(name):
    """A counter of the test plug-in (see Tests/OfxTestPlugin/NatronTestPlugin.cpp), e.g. "Generator.render"."""
    lib = _test_plugin_library()
    lib.NatronTestPluginGetCounter.restype = ctypes.c_int
    lib.NatronTestPluginGetCounter.argtypes = [ctypes.c_char_p]
    return lib.NatronTestPluginGetCounter(name.encode("utf-8"))


def set_test_plugin_counter(name, value):
    """Sets a counter of the test plug-in (see test_plugin_counter()), e.g. to 0 before counting."""
    lib = _test_plugin_library()
    lib.NatronTestPluginSetCounter.restype = None
    lib.NatronTestPluginSetCounter.argtypes = [ctypes.c_char_p, ctypes.c_int]
    lib.NatronTestPluginSetCounter(name.encode("utf-8"), value)


def synthetic_focus():
    """True with the harness's synthetic keyboard focus, False with the real one (NATRON_TEST_NO_FOCUS=0)."""
    return NatronGuiTest.syntheticFocus()


def wait_idle(timeout=30.0):
    """Wait until no render runs and the events are processed; fail on timeout."""
    check(NatronGuiTest.waitIdle(timeout), "the GUI was not idle after %g s" % timeout)


def wait_until(predicate, timeout, step=lambda: NatronGuiTest.waitIdle(0.2)):
    """Calls step() until predicate() is true; returns False if it is still false after timeout seconds."""
    deadline = time.monotonic() + timeout
    while not predicate():
        if time.monotonic() > deadline:
            return False
        step()
    return True


def _settings_panels(node):
    """The settings panels (Natron::NodeSettingsPanel) named for node: their name is its fully qualified name."""
    name = node.getScriptName()
    return find_widgets(lambda w: w.metaObject().className() == "Natron::NodeSettingsPanel"
                        and (w.objectName() == name or w.objectName().endswith("." + name)))


def process(seconds):
    """Processes the events for seconds without waiting until the GUI is idle (e.g. during a playback, which never
    is)."""
    qt_core = qt_modules()[0]
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        qt_core.QCoreApplication.processEvents(qt_core.QEventLoop.AllEvents, 50)
        time.sleep(0.01)


def check_playback_runs(app, what, timeout=5.0):
    """Fails unless a playback runs: the current frame changes within timeout seconds."""
    frame = app.timelineGetTime()
    check(wait_until(lambda: app.timelineGetTime() != frame, timeout, step=lambda: process(0.05)),
          "%s: no playback runs (the frame stays %r for %g s)" % (what, frame, timeout))


def check_playback_stopped(app, what, timeout=10.0):
    """Fails unless the playback stops within timeout seconds: the GUI is idle, and the frame stays the same."""
    check(NatronGuiTest.waitIdle(timeout), "%s: the playback did not stop" % what)
    frame = app.timelineGetTime()
    process(0.5)
    check(app.timelineGetTime() == frame,
          "%s: the playback still runs (frame %r, then %r)" % (what, frame, app.timelineGetTime()))


def park_pointer():
    """With the real focus, puts the real pointer where no widget takes the keyboard focus from it: over the main
    window's menu bar, or on macOS (whose menu bar is the system's) at the top left corner of the screen, in the system
    menu bar. Inside Natron the focus follows the mouse, and a widget that appears under the real pointer, wherever an
    earlier test left it, gets a real Enter and the focus (e.g. a new viewer), which a test that moves the mouse with
    the harness's events doesn't expect."""
    qt_core, qt_gui, qt_widgets = qt_modules()
    windows = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui")
    check(len(windows) == 1, "main windows: %r" % windows)
    bar = windows[0].menuBar()
    if bar.isVisible() and not bar.isNativeMenuBar():
        # (right of its last menu)
        point = bar.mapToGlobal(qt_core.QPoint(bar.width() - 5, bar.height() // 2))
    else:
        point = qt_gui.QGuiApplication.primaryScreen().geometry().topLeft()
    qt_gui.QCursor.setPos(point)
    process(0.3)


def open_settings_panel(node):
    """Opens the settings panel of node, as the Return key does in the node graph.

    A viewer has no settings panel: Return shows its tab. Fails if no panel of node is shown then (Return opens the
    panel of the selected node only when it is the only one).
    """
    app = natron.getGuiInstance(0)
    app.clearSelection()
    app.selectNode(node, True)
    NatronGuiTest.sendKey("NodeGraph", "Return")
    wait_idle()
    if node.getPluginID() == "fr.inria.built-in.Viewer":
        return
    check(any(not p.isHidden() for p in _settings_panels(node)),
          "Return in the node graph did not open the settings panel of %s (selected: %r)"
          % (node.getScriptName(), [n.getScriptName() for n in app.getSelectedNodes()]))


def close_settings_panel(node):
    """Closes the settings panel of node (in a group too), as its close button does."""
    QtCore = qt_modules()[0]
    check(QtCore.QMetaObject.invokeMethod(settings_panel(node), "closePanel"), "closePanel() failed")
    wait_idle()


def check(cond, msg):
    if not cond:
        raise AssertionError(msg)


def check_no_traceback(what):
    """Fails if a Python traceback was printed (to sys.stderr, e.g. by an expression that Natron evaluated) since the
    test started or since the last call; what says what was done meanwhile."""
    text = NatronGuiTest.stderrText()
    NatronGuiTest.clearStderrText()
    check("Traceback" not in text, "%s printed a Python traceback:\n%s" % (what, text))


def check_close(value, expected, tol, what):
    check(abs(value - expected) <= tol, "%s: %r, expected %r +/- %r" % (what, value, expected, tol))


def same_node(a, b):
    """Whether two Effect objects are the same node (each getNode()/getInput() call makes a new Effect)."""
    if a is None or b is None:
        return a is None and b is None
    return a.getScriptName() == b.getScriptName()


def viewer_node(app):
    v = app.getNode("Viewer1")
    check(v is not None, "no Viewer1 in the project")
    return v


def rod_center(node):
    """The centre of the region of definition of node at frame 1, in canvas coordinates."""
    rod = node.getRegionOfDefinition(1, 0)
    return ((rod.left() + rod.right()) / 2.0, (rod.bottom() + rod.top()) / 2.0)


def pane_widgets():
    """The panes (Natron::TabWidget widgets) alive, closed ones included: a closed pane stays alive until it is deleted.

    GuiApp.getTabWidget(name) gives the pane of an open one (name: its objectName()).
    """
    return [w for w in all_widgets() if w.metaObject().className() == "Natron::TabWidget"]


def give_room(widget, share=0.75, width_share=None):
    """Gives the docked pane that contains widget share of the height of the window (the vertical splitter it is in),
    and width_share (if given) of its width (the horizontal splitter around that one), as drags of the splitters'
    handles do.

    The default layout shares the height of the main window between the viewers' pane and the Node Graph's, and its
    width between them and the Properties bin: on a small screen (the macOS CI runner's is 1024x768, against
    1280x1024 under Xvfb on Linux) a viewer is then about 160 pixels high, where shapes and overlays of a few hundred
    pixels of the image cover each other, and the node graph shows a few nodes. A test that needs room in one of them
    calls this first (see give_viewer_room() and give_graph_room()).
    """
    QtCore, _, QtWidgets = qt_modules()
    child = widget
    while child is not None and child.metaObject().className() != "Natron::TabWidget":
        child = child.parentWidget()
    check(child is not None, "%s is in no pane" % widget.objectName())
    shares = {QtCore.Qt.Vertical: share, QtCore.Qt.Horizontal: width_share}
    while child is not None and not child.isWindow():
        splitter = child.parentWidget()
        if isinstance(splitter, QtWidgets.QSplitter) and shares.get(splitter.orientation()) is not None:
            sizes = splitter.sizes()
            total = sum(sizes)
            mine = int(total * shares[splitter.orientation()])
            index = splitter.indexOf(child)
            others = max(1, len(sizes) - 1)
            splitter.setSizes([mine if i == index else (total - mine) // others for i in range(len(sizes))])
            shares[splitter.orientation()] = None  # the innermost splitter of each orientation
        child = splitter
    wait_idle()


def give_viewer_room(name="Viewer1", share=0.75, width_share=None):
    """Gives the pane of the viewer share of the height of the window, and width_share of its width if given (see
    give_room()); fit_viewer() after it fits the image to the new size."""
    viewers = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerTab" and w.objectName() == name]
    check(len(viewers) == 1, "%d viewer tabs named %s" % (len(viewers), name))
    give_room(viewers[0], share, width_share)


def give_graph_room(share=0.75, width_share=None):
    """Gives the pane of the node graph of the project share of the height of the window, and width_share of its
    width if given (see give_room())."""
    graphs = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph" and w.isVisible()]
    check(len(graphs) == 1, "%d node graphs shown" % len(graphs))
    give_room(graphs[0], share, width_share)


def fit_viewer(name="Viewer1"):
    """Fit the image in the viewer (the F key)."""
    NatronGuiTest.sendKey(name, "F")
    wait_idle()


def align_viewer(name, size, x, y, full_name=None):
    """Zoom the viewer out to 1 / size (a power of 2), centred within a pixel of (x, y), multiples of size, so that each
    widget pixel covers one pixel of the image's mipmap level, size x size canvas units, whatever the viewer's size.

    The position of a mouse event is that of a widget pixel, several canvas units in a zoomed-out viewer, and the colours
    are read from the mipmap level. After F (fit_viewer()), the zoom depends on the size of the viewer, thus on the
    screen, and the pixel picked may be the one next to the pixel aimed at. In an aligned viewer, a click picks the pixel
    of the level that contains the point, whose centre is pixel_center(), and a drag between multiples of size picks the
    average of the pixels between them. This is for square pixels: with another pixel aspect ratio, a pixel of the level
    is size x the ratio wide.
    full_name is the fully qualified name of a Viewer that is in a Group.
    """
    wait_idle()
    ui = natron.getGuiInstance(0).getViewer(full_name or name)
    width, height = NatronGuiTest.getWidgetPosition(name, x, y)[2:]
    # 1 / 64 of a pixel off the edges: a rounding error there would change the pixels of a rectangle
    offset = size / 64.0
    # just below 1 / size: a rounding error above it would select the mipmap level before
    ui.setZoom((1.0 - 1e-9) / size)
    ui.setCenter(x + offset + (size / 2.0 if width % 2 else 0.0), y + offset + (size / 2.0 if height % 2 else 0.0))
    wait_idle()
    pos = ui.canvasToWidget(x + offset, y + offset)
    check(all(abs(p - round(p)) < 1e-4 for p in pos),
          "%s (%dx%d, zoom %r) is not aligned: %r" % (name, width, height, ui.getZoom(), pos))


def pixel_center(x, size):
    """The centre of the pixel of size canvas units that contains x."""
    return (math.floor(x / float(size)) + 0.5) * size


def displayed_red(x, y, viewer="Viewer1"):
    """The red value (0-255) that the viewer displays at the canvas coordinates (x, y), once redrawn: the alpha when the
    viewer shows the alpha channel (the A key), in grey."""
    natron.getGuiInstance(0).getViewer(viewer).redraw()
    wait_idle()
    return NatronGuiTest.getDisplayedPixel(viewer, x, y)[0]


def roto_items(context):
    """The items of the base layer of a Roto context, as BezierCurve or StrokeItem objects.

    getChildren() gives ItemBase objects.
    """
    return [context.getItemByName(i.getScriptName()) for i in context.getBaseLayer().getChildren()]


def control_points(curve, frame=1):
    """The (x, y) positions of the control points of a Bezier curve at frame."""
    return [tuple(curve.getControlPointPosition(i, frame)[:2]) for i in range(curve.getNumControlPoints())]


def roto_tool():
    """The label of the current Roto/RotoPaint tool (e.g. "Ellipse Tool"): the action of the viewer's tool button
    that is down, or None."""
    for w in all_widgets():
        if w.metaObject().className() == "Natron::ViewerToolButton" and w.isVisible() and w.isDown():
            return w.defaultAction().text()
    return None


def select_roto_tool(key, label, viewer="Viewer1"):
    """Presses the key of a tool button of the Roto/RotoPaint viewer toolbar (e.g. V for the shape tools) until
    the tool labelled label is the current one (a key goes to the last tool used of its button, then to the next
    one)."""
    for _ in range(8):
        if roto_tool() == label:
            return
        NatronGuiTest.sendKey(viewer, key)
        wait_idle()
    check(roto_tool() == label, "%s does not select the %s: %r" % (key, label, roto_tool()))


def srgb8(linear):
    """The 8-bit sRGB value of a linear value, as displayed by the viewer."""
    if linear <= 0.0031308:
        v = 12.92 * linear
    else:
        v = 1.055 * linear ** (1.0 / 2.4) - 0.055
    return int(round(v * 255.0))


# ---- Node graph, properties panel and project helpers (#2316)

DOT = "fr.inria.built-in.Dot"


def node_center(node):
    """The centre of node in the node graph coordinates of NatronGuiTest.penEvent()."""
    x, y = node.getPosition()
    w, h = node.getSize()
    return (x + w / 2.0, y + h / 2.0)


def click(target, x, y, button="left", modifiers=""):
    """A click (move, press, release) at (x, y) in target (see NatronGuiTest.penEvent()), then wait."""
    NatronGuiTest.penEvent(target, "move", x, y, button="none", modifiers=modifiers)
    NatronGuiTest.penEvent(target, "press", x, y, button=button, modifiers=modifiers)
    NatronGuiTest.penEvent(target, "release", x, y, button=button, modifiers=modifiers)
    wait_idle()


def graph_menu_items(x, y):
    """Opens the right-click menu of the Node Graph at x, y, and closes it: {item text: enabled}, submenus included."""
    QtWidgets = qt_modules()[2]
    items = {}

    def handler(title, text, className):
        del title, text, className  # unused
        menu = QtWidgets.QApplication.activePopupWidget()
        actions = list(menu.actions())
        while actions:
            a = actions.pop(0)
            if a.menu() is not None:
                actions += list(a.menu().actions())
            elif not a.isSeparator():
                items[a.text().replace("&", "")] = a.isEnabled()
        menu.close()
        return None

    NatronGuiTest.setDialogAnswers([handler])
    click("NodeGraph", x, y, button="right")  # the menu runs in the press
    NatronGuiTest.setDialogAnswers([])
    return items


def open_tab_dialog(answers=()):
    """Press Tab in the node graph; return the node creation dialog.

    The dialog is a popup, which a callable must answer (see NatronGuiTest.setDialogAnswers()); it is not left in the
    dialog log. answers are the answers of the dialogs that the creation of the node shows then.
    """
    NatronGuiTest.setDialogAnswers([lambda title, text, class_name: None])
    NatronGuiTest.sendKey("NodeGraph", "Tab")
    wait_idle()
    dialogs = [w for w in top_level_widgets() if w.objectName() == "nodeCreationDialog" and w.isVisible()]
    check(len(dialogs) == 1, "Tab opened %d node creation dialogs" % len(dialogs))
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(list(answers))
    return dialogs[0]


def redo_shortcut():
    """The Edit > Redo shortcut of this platform (QKeySequence::Redo: Ctrl+Shift+Z or Ctrl+Y)."""
    QtGui = qt_modules()[1]
    return QtGui.QKeySequence(QtGui.QKeySequence.Redo).toString(QtGui.QKeySequence.PortableText)


def line_start_key():
    """The key that moves the cursor of a line edit to the start of the line on this platform
    (QKeySequence::MoveToStartOfLine: Home, or Control+Left on macOS, where Home goes to the start of the document)."""
    QtGui = qt_modules()[1]
    return QtGui.QKeySequence(QtGui.QKeySequence.MoveToStartOfLine).toString(QtGui.QKeySequence.PortableText)


def document_end_key():
    """The key that moves the cursor of a text edit to the end of its text on this platform
    (QKeySequence::MoveToEndOfDocument: Ctrl+End, or Command+Down on macOS)."""
    QtGui = qt_modules()[1]
    return QtGui.QKeySequence(QtGui.QKeySequence.MoveToEndOfDocument).toString(QtGui.QKeySequence.PortableText)


def line_end_key():
    """The key that moves the cursor of a line edit to the end of the line on this platform
    (QKeySequence::MoveToEndOfLine: End, or Control+Right on macOS, where End goes to the end of the document)."""
    QtGui = qt_modules()[1]
    return QtGui.QKeySequence(QtGui.QKeySequence.MoveToEndOfLine).toString(QtGui.QKeySequence.PortableText)


def undo(target="NodeGraph"):
    """Ctrl+Z in target (Edit > Undo, on the undo stack of target), then wait."""
    NatronGuiTest.sendKey(target, "Ctrl+Z")
    wait_idle()


def redo(target="NodeGraph"):
    """The redo shortcut in target (Edit > Redo), then wait."""
    NatronGuiTest.sendKey(target, redo_shortcut())
    wait_idle()


def held(nodes, action):
    """Runs action() with nodes, and the nodes upstream of them, held as being rendered, then releases them and waits
    (no wait while they are held: a held node counts as being rendered). A node in a Group is given by its fully
    qualified name."""
    try:
        for node in nodes:
            NatronGuiTest.holdRenderingOf(node if isinstance(node, str) else node.getScriptName())
        action()
    finally:
        NatronGuiTest.holdRenderingOfNewNodes(False)  # releases them
    wait_idle()


def nodes_of(group, plugin_id):
    """The nodes of a plug-in in group (app or a Group node)."""
    return [n for n in group.getChildren() if n.getPluginID() == plugin_id]


def input_name(node, i):
    """The script name of the node connected to input i of node, or None."""
    inp = node.getInput(i)
    return None if inp is None else inp.getScriptName()


def edge_point(node, input_nb, t):
    """A point of the arrow of input input_nb of node (-1: its output arrow), at t from its end at the node (0) to
    its other end (1), in the node graph's widget coordinates."""
    line = NatronGuiTest.getEdgeLine(node.getScriptName(), input_nb)
    check(line is not None, "the input %d arrow of %s is hidden" % (input_nb, node.getScriptName()))
    (x1, y1), (x2, y2) = line
    return (x1 + (x2 - x1) * t, y1 + (y2 - y1) * t)


def dot(name, x, y):
    """Creates a Dot named name (its script name and label) at (x, y) in the project's node graph."""
    n = natron.getGuiInstance(0).createNode(DOT)
    check(n is not None, "createNode(Dot) failed")
    n.setScriptName(name)
    n.setLabel(name)
    n.setPosition(x, y)
    return n


def selected_names():
    """The script names of the selected nodes of the project's node graph, sorted."""
    return sorted(n.getScriptName() for n in natron.getGuiInstance(0).getSelectedNodes())


def graph_to_global(x, y):
    """The global (screen) position of the node graph coordinates (x, y) (those of the root group, as node positions
    and NatronGuiTest.penEvent()), to the pixel, as the pen events put the pointer there."""
    QtCore = qt_modules()[0]
    graph = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph" and w.isVisible())[0]
    # getWidgetPosition() gives the coordinates of the view, not those of its viewport; rounded as qRound() does
    wx, wy = NatronGuiTest.getWidgetPosition("NodeGraph", x, y)[:2]
    return graph.mapToGlobal(QtCore.QPoint(int(math.floor(wx + 0.5)), int(math.floor(wy + 0.5))))


def rename_dialogs():
    """The rename dialogs (N in the node graph or the dope sheet) that are shown; a closed one is deleted later."""
    return [w for w in top_level_widgets()
            if w.metaObject().className() == "Natron::EditNodeNameDialog" and w.isVisible()]


def open_rename_dialog(target="NodeGraph"):
    """Press N in target (the node graph or the dope sheet), with one node selected; return the rename dialog.

    The dialog is a popup (#3140), which a callable must answer (see NatronGuiTest.setDialogAnswers()); it is not
    left in the dialog log.
    """
    NatronGuiTest.setDialogAnswers([lambda title, text, class_name: None])
    NatronGuiTest.sendKey(target, "N")
    wait_idle()
    dialogs = rename_dialogs()
    check(len(dialogs) == 1, "N in %s opened %d rename dialogs" % (target, len(dialogs)))
    NatronGuiTest.clearDialogLog()
    return dialogs[0]


def click_outside(popup):
    """A click outside of a popup, in another window too: Qt sends it to the popup, with a position out of it."""
    mouse_click(popup, -20, -20)
    wait_idle()


def press_key(widget, key, modifiers=0):
    """Send a key press and release to a PySide widget (key: a Qt.Key name without "Key_", e.g. "Return")."""
    QtCore, QtGui, QtWidgets = qt_modules()
    k = getattr(QtCore.Qt, "Key_" + key)
    mods = QtCore.Qt.KeyboardModifiers(modifiers) if modifiers else QtCore.Qt.NoModifier
    for event_type in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
        QtWidgets.QApplication.sendEvent(widget, QtGui.QKeyEvent(event_type, k, mods))
    QtCore.QCoreApplication.processEvents()


def type_text(widget, text):
    """Type text in a PySide widget (a line edit, a text edit, a spin box), one key event per character."""
    QtCore, QtGui, QtWidgets = qt_modules()
    for ch in text:
        if ch == "\n":
            press_key(widget, "Return")
            continue
        code = ord(ch.upper()) if ch.isalnum() and ord(ch) < 128 else 0
        for event_type in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
            QtWidgets.QApplication.sendEvent(widget, QtGui.QKeyEvent(event_type, code, QtCore.Qt.NoModifier, ch))
    QtCore.QCoreApplication.processEvents()


def _shiboken():
    QtCore = qt_modules()[0]
    return importlib.import_module("shiboken6" if QtCore.__name__.startswith("PySide6") else "shiboken2")


def delete_object(obj):
    """Deletes the C++ object of a PySide wrapper now, e.g. a QObject that Qt keeps a connection to until it exits,
    after Python is finalized."""
    _shiboken().delete(obj)


def forget_wrappers(objs):
    """Drops the PySide wrappers of objects that are not QObjects (e.g. QTreeWidgetItem), before Qt deletes them:
    PySide is not told of their deletion, and would give their stale wrapper to the next object made at the same
    address (e.g. a node: "selectNode(QTreeWidgetItem, bool)")."""
    for obj in objs:
        if _shiboken().isValid(obj):
            _shiboken().invalidate(obj)


def alive(widget):
    """Whether the C++ object of a PySide wrapper still exists."""
    return _shiboken().isValid(widget)


_kept_wrappers = []


def find_widgets(predicate):
    """The widgets w of QApplication.allWidgets() for which predicate(w) is true.

    With PySide, deleting the Python wrapper of a widget can invalidate the wrappers of its children ("Internal
    C++ object already deleted", although the widget exists): the wrappers made here are kept until Natron exits.
    """
    widgets = all_widgets()
    _kept_wrappers.append(widgets)
    return [w for w in widgets if alive(w) and predicate(w)]


def dialog_title(window):
    """The title a dialog was given: its window title, or for a message box on macOS, which ignores its title
    (QMessageBox::setWindowTitle()), the one that Natron kept (GuiTest::setMessageBoxTitle())."""
    kept = window.property("_natron_messageBoxTitle")
    return kept if kept else window.windowTitle()


def find_dialogs(title):
    """The visible windows given the title title (see dialog_title())."""
    return find_widgets(lambda w: w.isWindow() and w.isVisible() and dialog_title(w) == title)


def _has_ancestor(w, predicate):
    while w is not None:
        if predicate(w):
            return True
        w = w.parentWidget()
    return False


def param_widgets(param_name, class_name=None):
    """The visible widgets of a parameter in the open settings panels (the widgets with its paramName property and
    their children), of a class (e.g. "SpinBox", without the namespace) if given, from left to right."""
    def match(w):
        if class_name is not None and w.metaObject().className().split("::")[-1] != class_name:
            return False
        return w.isVisible() and _has_ancestor(w, lambda a: a.property("paramName") == param_name)

    def position(w):
        p = w.mapTo(w.window(), qt_modules()[0].QPoint(0, 0))
        return (p.y(), p.x())
    return sorted(find_widgets(match), key=position)


def param_field(param_name, class_name="SpinBox", dimension=0, count=None):
    """The field (a widget of class_name) of dimension of a parameter in the open settings panels, named
    f_<param>_<dimension> so that the NatronGuiTest functions can target it. With count, fails unless the parameter
    has exactly count fields of that class (count=1: the parameter is shown once, with one field)."""
    widgets = param_widgets(param_name, class_name)
    if count is None:
        check(len(widgets) > dimension, "%s: %d %s" % (param_name, len(widgets), class_name))
    else:
        check(len(widgets) == count and count > dimension,
              "%s: %d %s instead of %d" % (param_name, len(widgets), class_name, count))
    widgets[dimension].setObjectName("f_%s_%d" % (param_name, dimension))
    return widgets[dimension]


def click_param_field(param_name, class_name="SpinBox", dimension=0, count=None):
    """A click in the middle of a parameter's field (see param_field()), as the user does: it gets the focus. With the
    real focus, the click goes through the window system (penEvent(windowSystem=True)): Qt gives the click focus only
    for a click of the window system, and the harness's own events are not, so the field would get the focus only
    from the mouse coming over it, which a field keeping the focus prevents."""
    w = param_field(param_name, class_name, dimension, count)
    x, y = w.width() / 2.0, w.height() / 2.0
    if synthetic_focus():
        click(w.objectName(), x, y)
    else:
        for kind, button in (("move", "none"), ("press", "left"), ("release", "left")):
            NatronGuiTest.penEvent(w.objectName(), kind, x, y, button=button, windowSystem=True)
        wait_idle()
    return w


def field_keys(widget, sequence):
    """Keys sent to a field named by param_field() (a comma-separated QKeySequence, see NatronGuiTest.sendKey())."""
    NatronGuiTest.sendKey(widget.objectName(), sequence)
    wait_idle()


def mouse_click(widget, x=5, y=5, button="left", modifiers=None):
    """A click (press, release) on a PySide widget, at its widget coordinates (x, y)."""
    QtCore, QtGui, QtWidgets = qt_modules()
    b = {"left": QtCore.Qt.LeftButton, "right": QtCore.Qt.RightButton, "middle": QtCore.Qt.MiddleButton}[button]
    mods = modifiers if modifiers is not None else QtCore.Qt.NoModifier
    pos = QtCore.QPointF(x, y)
    glob = QtCore.QPointF(widget.mapToGlobal(QtCore.QPoint(x, y)))
    for event_type, buttons in ((QtCore.QEvent.MouseButtonPress, b),
                                (QtCore.QEvent.MouseButtonRelease, QtCore.Qt.NoButton)):
        QtWidgets.QApplication.sendEvent(widget, QtGui.QMouseEvent(event_type, pos, glob, b, buttons, mods))
    QtCore.QCoreApplication.processEvents()


# ---- Project Settings panel

def in_project_panel(w):
    """Whether w is in the Project Settings panel (a Natron::DockablePanel; node panels are NodeSettingsPanels)."""
    while w is not None:
        if w.metaObject().className() == "Natron::DockablePanel":
            return True
        w = w.parentWidget()
    return False


def project_panel_widgets(predicate):
    """The widgets of the Project Settings panel for which predicate(w) is true."""
    return find_widgets(lambda w: predicate(w) and in_project_panel(w))


def project_panel_button(text, visible_only=False):
    """The button of the Project Settings panel with text in its tooltip, or with that text (Natron::Button has no
    Q_OBJECT: its metaObject() is the one of QPushButton); only a visible one with visible_only."""
    buttons = project_panel_widgets(lambda w: w.metaObject().className() == "QPushButton"
                                    and (text in w.toolTip() or w.text() == text)
                                    and (w.isVisible() or not visible_only))
    check(len(buttons) == 1, "%d buttons \"%s\" in the Project Settings panel" % (len(buttons), text))
    return buttons[0]


def show_project_page(label):
    """Show a page of the Project Settings panel (S in the Node Graph opens the panel)."""
    NatronGuiTest.sendKey("NodeGraph", "S")
    wait_idle()
    bars = project_panel_widgets(lambda w: w.metaObject().className() == "QTabBar" and w.isVisible())
    check(len(bars) >= 1, "no pages in the Project Settings panel")
    bar = bars[0]
    labels = [bar.tabText(i) for i in range(bar.count())]
    check(label in labels, "no %s page in the Project Settings panel: %r" % (label, labels))
    center = bar.tabRect(labels.index(label)).center()
    mouse_click(bar, center.x(), center.y())
    wait_idle()


def project_table(param_name):
    """The table (a TableView) of a parameter of the Project Settings panel."""
    tables = [w for w in param_widgets(param_name, "TableView") if in_project_panel(w)]
    check(len(tables) == 1, "%d tables for %s" % (len(tables), param_name))
    return tables[0]


def context_menu(widget, answer):
    """Open the right-click menu of a PySide widget and trigger its item answer (see setDialogAnswers())."""
    QtCore, QtGui, QtWidgets = qt_modules()
    NatronGuiTest.setDialogAnswers([answer])
    pos = QtCore.QPoint(5, 5)
    event = QtGui.QContextMenuEvent(QtGui.QContextMenuEvent.Mouse, pos, widget.mapToGlobal(pos))
    QtWidgets.QApplication.sendEvent(widget, event)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])


def set_field(widget, text):
    """Replace the text of a line edit or spin box of a parameter and press Return, as the user does."""
    widget.selectAll()
    type_text(widget, text)
    press_key(widget, "Return")
    wait_idle()


def settings_panel(node):
    """The settings panel (Natron::NodeSettingsPanel) of node, by its fully qualified name."""
    panels = _settings_panels(node)
    check(len(panels) == 1, "the settings panel of %s: %r" % (node.getScriptName(), [p.objectName() for p in panels]))
    return panels[0]


def roto_shapes_tree(node):
    """The shape list of the open Roto panel of node, named for the NatronGuiTest functions."""
    QtWidgets = qt_modules()[2]
    name = "natronTestShapes_" + node.getScriptName()
    trees = [w for w in settings_panel(node).findChildren(QtWidgets.QTreeWidget)
             if w.isVisible() and w.parentWidget().metaObject().className() == "Natron::RotoPanel"]
    check(len(trees) == 1, "the shape lists of the Roto panel of %s: %r" % (node.getScriptName(), trees))
    trees[0].setObjectName(name)
    return trees[0]


def roto_item_path(item):
    """The path of a Roto item in the shape list of its Roto panel: its layers' labels and its own ("Layer1/L1/C")."""
    names = [item.getLabel()]
    layer = item.getParentLayer()
    while layer is not None:
        names.insert(0, layer.getLabel())
        layer = layer.getParentLayer()
    return "/".join(names)


def roto_items_in(item):
    """item and, for a layer, every item under it."""
    items = [item]
    if hasattr(item, "getChildren"):
        for child in item.getChildren():
            items += roto_items_in(child)
    return items


def select_roto_shapes(node, shapes):
    """Select the shapes, strokes or layers in the shape list of the open Roto panel of node: nothing selected (as a
    click below the items does), then a click on the first one and a Ctrl+click on each of the others. Selecting a
    layer selects it and the items under it."""
    widget = roto_shapes_tree(node)
    widget.clearSelection()
    wait_idle()
    context = node.getRotoContext()
    for i, shape in enumerate(shapes):
        click_tree_item(widget.objectName(), roto_item_path(shape), modifiers="Ctrl" if i else "")
    wait_idle()
    selected = sorted(i.getScriptName() for i in context.getSelectedItems())
    expected = sorted(set(i.getScriptName() for s in shapes for i in roto_items_in(s)))
    check(selected == expected, "the selected items are %r, not %r" % (selected, expected))


def group_graph(path):
    """The node graph of the group whose path is path (Group1.Group2)."""
    graphs = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph"
                          and w.objectName() in (path, path.replace(".", "_")))
    check(len(graphs) == 1, "the node graph of %s: %r" % (path, graphs))
    return graphs[0]


def open_panel_in_group(path, node):
    """Open the panel of node from the graph of the group whose path is path (Return), as the user does; the group's
    panel must be open."""
    app = natron.getGuiInstance(0)
    app.clearSelection()
    app.selectNode(node, True)
    press_key(group_graph(path), "Return")
    wait_idle()


def click_page(node, label):
    """Click the tab of the page label of the settings panel of node."""
    panel = settings_panel(node)
    bars = find_widgets(lambda w: w.metaObject().className() == "QTabBar" and w.isVisible()
                        and _has_ancestor(w, lambda a: a.metaObject().className() == "Natron::NodeSettingsPanel"
                                          and a.objectName() == panel.objectName()))
    check(len(bars) >= 1, "no pages in the panel of %s" % node.getScriptName())
    # the bar of the pages, not the bar of a group shown as tabs
    tab_labels = [[bar.tabText(i) for i in range(bar.count())] for bar in bars]
    found = [i for i in range(len(bars)) if label in tab_labels[i]]
    check(found, "no page %r in the panel of %s: %r" % (label, node.getScriptName(), tab_labels))
    check(len(found) == 1, "%d tab bars have the page %r in the panel of %s: %r"
          % (len(found), label, node.getScriptName(), tab_labels))
    bar = bars[found[0]]
    labels = tab_labels[found[0]]
    center = bar.tabRect(labels.index(label)).center()
    mouse_click(bar, center.x(), center.y())
    wait_idle()
    check(bar.currentIndex() == labels.index(label), "the click did not show the page %r" % label)


def find_action(actions, text):
    """The action named text (without its &) among actions and their menus, or None."""
    for a in actions:
        if a.text().replace("&", "") == text:
            return a
        if a.menu() is not None:
            found = find_action(a.menu().actions(), text)
            if found is not None:
                return found
    return None


def undo_action():
    """The Edit > Undo action (that of the active undo stack): trigger() undoes, with the focus where it is."""
    QtCore, QtGui, QtWidgets = qt_modules()
    undo_keys = QtGui.QKeySequence(QtGui.QKeySequence.Undo)
    windows = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui")
    check(len(windows) == 1, "main windows: %r" % windows)
    actions = list(windows[0].menuBar().actions())
    while actions:
        a = actions.pop(0)
        if a.menu() is not None:
            actions += a.menu().actions()
        elif undo_keys in a.shortcuts() or a.shortcut() == undo_keys:
            return a
    raise AssertionError("no Edit > Undo action")


def undo_action_text():
    """The text of Edit > Undo (the name of the undo step of the active undo stack, e.g. "Undo Move node(s)")."""
    return undo_action().text().replace("&", "")


def find_widget(name):
    """The widget with that objectName, the visible one first (as the targets of NatronGuiTest), e.g. a control of
    the viewer (see "Widget names" in Documentation/source/devel/python-gui.rst)."""
    found = [w for w in all_widgets() if w.objectName() == name]
    check(found, "no widget named %s" % name)
    visible = [w for w in found if w.isVisible()]
    return (visible or found)[0]


def click_widget(name, button="left", modifiers=""):
    """Clicks the centre of the widget named name, as the user does."""
    w = find_widget(name)
    x, y = w.width() / 2.0, w.height() / 2.0
    NatronGuiTest.penEvent(name, "move", x, y, "none", modifiers)
    NatronGuiTest.penEvent(name, "press", x, y, button, modifiers)
    NatronGuiTest.penEvent(name, "release", x, y, button, modifiers)


def choose(name, item):
    """Opens the combo box (a Natron ComboBox) named name with a click, and chooses item in its menu."""
    NatronGuiTest.setDialogAnswers([item])
    click_widget(name)
    wait_idle()


def type_in_field(name, text):
    """Types text in the line edit or spin box named name, replacing its text, then presses Return (type_text() types
    in a PySide widget)."""
    NatronGuiTest.sendKey(name, "Ctrl+A")
    for c in text:
        # "," separates the keys of a key sequence
        NatronGuiTest.sendKey(name, "Comma" if c == "," else c)
    NatronGuiTest.sendKey(name, "Return")
    wait_idle()


def menu_items(name):
    """Opens the menu of the combo box named name with a click, and closes it: {item text: enabled}."""
    QtWidgets = qt_modules()[2]
    items = {}

    def handler(title, text, className):
        del title, text, className  # unused
        menu = QtWidgets.QApplication.activePopupWidget()
        items.update({a.text().replace("&", ""): a.isEnabled() for a in menu.actions() if not a.isSeparator()})
        menu.close()
        return None

    NatronGuiTest.setDialogAnswers([handler])
    click_widget(name)
    wait_idle()
    return items


# ---- animation panels (Curve Editor, Dope Sheet, timeline)


def double_click(target, x, y, modifiers=""):
    """A double click in target at (x, y), as Qt delivers it: a click (move, press, release, then wait), then a
    double click and a release, then wait."""
    click(target, x, y, modifiers=modifiers)
    NatronGuiTest.penEvent(target, "doubleclick", x, y, "left", modifiers)
    NatronGuiTest.penEvent(target, "release", x, y, "left", modifiers)
    wait_idle()


def click_tree_item(tree, path, modifiers=""):
    """Click the item at path ("Generator1/par") of the tree with that object name."""
    x, y = NatronGuiTest.getTreeItemPosition(tree, path)
    click(tree, x, y, modifiers=modifiers)


def show_tab(objectName):
    """Make the tab whose widget has that object name (e.g. "CurveEditor") the current tab of its pane, as a
    click on the tab does."""
    app = natron.getGuiInstance(0)
    for w in pane_widgets():
        pane = app.getTabWidget(w.objectName())
        if pane is None:
            continue
        current = pane.getCurrentIndex()
        for i in range(pane.count()):
            pane.setCurrentIndex(i)
            tab = pane.currentWidget()
            if tab is not None and tab.objectName() == objectName:
                wait_idle()
                return pane
        pane.setCurrentIndex(current)
    raise AssertionError("no tab %s in the panes" % objectName)


def show_tab_labelled(label):
    """Make the tab labelled label (e.g. "Curve Editor") the current tab of its pane, without showing the tabs before
    it (show_tab() shows each tab of the pane in turn until it finds its widget)."""
    QtWidgets = qt_modules()[2]
    app = natron.getGuiInstance(0)
    for w in pane_widgets():
        pane = app.getTabWidget(w.objectName())
        if pane is None:
            continue
        for bar in w.findChildren(QtWidgets.QTabBar):
            for i in range(bar.count()):
                if bar.tabText(i) == label:
                    pane.setCurrentIndex(i)
                    wait_idle()
                    return pane
    raise AssertionError("no tab labelled %s in the panes" % label)


# the tree, the view and the splitter of the editors whose tree widths the sync of the viewer keeps the same
SYNCED_EDITORS = {"Curve Editor": ("CurveEditorTree", "CurveEditorCurves"),
                  "Dope Sheet": ("DopeSheetHierarchy", "DopeSheetView")}


def check_tree_sync_on_first_show(first, second):
    """With the sync button of the viewer on, the editor second (a tab label of SYNCED_EDITORS), shown for the first
    time, gets the tree width given to the tree of first, and its curves or keyframes the rest of its width: a tab
    never shown has no width, and the view of second got none (collapsed, it stayed so)."""
    QtWidgets = qt_modules()[2]
    gen = natron.getGuiInstance(0).createNode(GENERATOR)
    gen.getParam("par").setValueAtTime(1.0, 10)
    open_settings_panel(gen)
    show_tab_labelled(first)
    click("viewerTripleSync", 5, 5)
    check(find_widget("viewerTripleSync").isChecked(), "the click did not check the sync button")
    # a drag of the handle of first's tree, with the sync on
    tree = find_widget(SYNCED_EDITORS[first][0])
    splitter = tree.parentWidget()
    while not isinstance(splitter, QtWidgets.QSplitter):
        splitter = splitter.parentWidget()
    total = sum(splitter.sizes())
    splitter.setSizes([int(0.55 * total), total - int(0.55 * total)])
    wait_idle()
    width = splitter.sizes()[0]
    show_tab_labelled(second)
    tree2, view2 = (find_widget(n) for n in SYNCED_EDITORS[second])
    print("%s %d wide, then %s: its tree %d wide, its view %d" % (first, width, second, tree2.width(), view2.width()))
    check(view2.width() > 50, "%s, shown for the first time with the sync on, is %d pixels wide" % (view2.objectName(),
                                                                                                      view2.width()))
    check(abs(tree2.width() - width) <= 2, "the tree of %s, shown for the first time with the sync on, is %d pixels "
          "wide, not %d as that of %s" % (second, tree2.width(), width, first))
    check(abs(splitter.sizes()[0] - width) <= 2, "the tree of %s went from %d to %d pixels wide when %s was shown"
          % (first, width, splitter.sizes()[0], second))


def is_visible_in(target, x, y):
    """Whether the target coordinates (x, y) (e.g. a keyframe in the Curve Editor) are in the widget."""
    wx, wy, w, h = NatronGuiTest.getWidgetPosition(target, x, y)
    return 0 <= wx < w and 0 <= wy < h


def undo_index(target):
    """The number of commands that can be undone on the undo stack of a panel or of a node's panel."""
    return NatronGuiTest.getUndoStack(target)["index"]


_TARGET_STACK = object()


def check_undo_redo(get, before, after, what, target, stack=_TARGET_STACK, same=None, undo_again=False):
    """The edit what, just made, is one undo step: an undo gives before back, a redo gives after again.

    Args:
      get: returns the state that the edit changed.
      before, after: get() before and after the edit.
      what: the edit, for the messages.
      target: where the undo and redo shortcuts go (undo(), redo()), or a pair of functions (undo, redo).
      stack: the undo stack (see undo_index()) whose index the undo lowers by one, the edit's single command, and
        the redo raises again: by default target; None for a stack that NatronGuiTest can't read.
      same: same(got, expected) compares the states, by default with ==.
      undo_again: undo the edit again at the end, and check before once more.
    """
    do_undo, do_redo = target if isinstance(target, tuple) else (lambda: undo(target), lambda: redo(target))
    stack = target if stack is _TARGET_STACK else stack
    same = same or (lambda got, expected: got == expected)
    index = None if stack is None else undo_index(stack)
    steps = [("undo", do_undo, before, -1), ("redo", do_redo, after, 0)]
    if undo_again:
        steps.append(("second undo", do_undo, before, -1))
    for name, step, expected, offset in steps:
        step()
        got = get()
        check(same(got, expected), "the %s of %s gave %r, not %r" % (name, what, got, expected))
        if index is not None:
            check(undo_index(stack) == index + offset, "the %s of %s: the undo index is %d, not %d (one command)"
                  % (name, what, undo_index(stack), index + offset))


def key_frames(param, dimension=0):
    """The (time, value) of the keyframes of an animated parameter."""
    keys = []
    for i in range(param.getNumKeys(dimension)):
        t = param.getKeyTime(i, dimension)[1]
        keys.append((t, param.getValueAtTime(t, dimension)))
    return keys


def track_state(track):
    """The state of a track of a Tracker: for each parameter and dimension, its keyframes, its value and its expression,
    and the user keyframes."""
    dimensions = {"enabled": 1, "motionModel": 1, "errorValue": 1}
    ret = {"user keyframes": sorted(track.getUserKeyframes())}
    for p in track.getParams():
        name = p.getScriptName()
        for d in range(dimensions.get(name, 2)):
            value = p.getValue() if name in ("enabled", "motionModel") else p.getValue(d)
            ret[name, d] = (key_frames(p, d), value, p.getExpression(d)[0])
    return ret


def pixels_per_unit(target, x, y, axis):
    """The widget pixels per unit of the coordinates of the view target along an axis, near (x, y).

    axis is 0 for x, 1 for y; the result is signed (y is down in the widget). getWidgetPosition() rounds to the pixel,
    so the span grows until it covers at least 1000 pixels, which keeps the rounding error below 0.1 % at any zoom.
    """
    p0 = NatronGuiTest.getWidgetPosition(target, x, y)
    span = 1.0
    for _ in range(16):
        dx, dy = (span, 0.0) if axis == 0 else (0.0, span)
        p1 = NatronGuiTest.getWidgetPosition(target, x + dx, y + dy)
        if abs(p1[axis] - p0[axis]) >= 1000:
            return (p1[axis] - p0[axis]) / span
        span *= 10.0
    raise AssertionError("%s: no zoom along axis %d at (%g, %g): %r over %g units"
                         % (target, axis, x, y, p1, span / 10.0))


def curve_offset(target, t, v, dx, dy):
    """The curve coordinates of the point dx, dy pixels from (t, v) in the Curve Editor's view target (y down, as in
    the widget)."""
    return t + dx / pixels_per_unit(target, t, v, 0), v + dy / pixels_per_unit(target, t, v, 1)


def keyframe_fields_answer(edits, final_key):
    """An answer to the keyframe fields popup of the Curve Editor: for each (index, text), type text in that field
    and press Return there (which closes the popup), or with final_key "Escape", press Up in each field (which changes
    the value at once), then Escape. Returns the answer and the list to which it adds the texts of the fields."""
    QtWidgets = qt_modules()[2]
    shown = []

    def answer(title, text, class_name):
        del title, text  # unused
        popup = QtWidgets.QApplication.activePopupWidget() or QtWidgets.QApplication.activeModalWidget()
        check(popup is not None, "no keyframe fields popup (%s)" % class_name)
        boxes = [w for w in popup.findChildren(QtWidgets.QLineEdit) if w.metaObject().className() == "Natron::SpinBox"]
        _kept_wrappers.append(boxes)  # see find_widgets()
        shown.append([b.text() for b in boxes])
        for i, value in edits:
            if final_key == "Escape":
                press_key(boxes[i], "Up")
            else:
                boxes[i].setText(value)
                press_key(boxes[i], "Return")
        if final_key == "Escape":
            press_key(popup, "Escape")
        wait_idle()
        check(not alive(popup) or not popup.isVisible(), "the keyframe fields are still shown")
        return None
    return answer, shown


def open_keyframe_fields(target, t, v, answer, dx=12, dy=10):
    """A double click on the text drawn under the right of the selected keyframe (or derivative handle) at (t, v) of
    the Curve Editor's view target, dx pixels right of (t, v) and dy pixels under it, which opens its fields, answered
    with answer (keyframe_fields_answer())."""
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([answer])
    x, y = curve_offset(target, t, v, dx, dy)
    double_click(target, x, y)
    wait_idle()
    check([d.get("answer") for d in NatronGuiTest.getDialogLog()] == ["handler"],
          "the double click on the text of the keyframe at %g: %r" % (t, NatronGuiTest.getDialogLog()))


# The sizes, in widget pixels, of the handles that the Dope Sheet draws (Gui/DopeSheetView.cpp): a keyframe is
# KF_PIXMAP_SIZE = 14 wide, so the box of the selected keyframes extends 7 pixels (KF_X_OFFSET) left and right of
# them; the handle of an end of a clip, or of an edge of the box, is DISTANCE_ACCEPTANCE_FROM_READER_EDGE = 14
# pixels wide, outside the end.
DOPE_SHEET_KEYFRAME_HALF_WIDTH = 7
DOPE_SHEET_HANDLE_WIDTH = 14


def frames_per_pixel(target, y=0.0):
    """The frames per widget pixel of a view with a time axis (the Dope Sheet, the timeline, the Curve Editor)."""
    return 1.0 / pixels_per_unit(target, 0.0, y, 0)


def curve_file_dialog_fields(dialog):
    """The fields of the Curve Editor's dialog that imports or exports a curve as an ASCII file, by the text of their
    label (find_widgets() keeps the wrappers: PySide invalidates those of the children of a deleted wrapper)."""
    QtWidgets = qt_modules()[2]
    widgets = find_widgets(lambda w: _has_ancestor(w, lambda a: a is dialog))
    labels = dict((w.parentWidget(), w.text()) for w in reversed(widgets)
                  if isinstance(w, QtWidgets.QLabel) and w.text())
    return dict((labels[w.parentWidget()], w) for w in widgets
                if isinstance(w, QtWidgets.QLineEdit) and w.parentWidget() in labels)


def curve_file_dialog_answer(values, seen):
    """An answer to that dialog: types values ({label: text}) in its fields and presses OK, after adding to seen the
    {label: (text, tooltip)} of its fields."""
    QtWidgets = qt_modules()[2]

    def answer(title, text, class_name):
        del title, text  # unused
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "no import/export dialog (%s)" % class_name)
        fields = curve_file_dialog_fields(dialog)
        seen.append(dict((k, (f.text(), f.toolTip())) for k, f in fields.items()))
        for label, value in values.items():
            check(label in fields, "no field %r in the dialog: %r" % (label, sorted(fields)))
            fields[label].setText(value)
        return "ok"
    return answer


def run_checks(checks):
    """Runs each check (a function; its docstring says what it guards) and fails at the end if one failed, so
    that one run shows every failure. A check calls NatronGuiTest.skip() to skip itself only. The top-level
    nodes that a check leaves behind (it failed or skipped before deleting them) are deleted after it, so that
    they don't make the later checks fail."""
    import traceback
    app = natron.getGuiInstance(0)
    failed = []
    for c in checks:
        before = set(n.getScriptName() for n in app.getChildren())
        try:
            c()
            print("PASS %s" % c.__name__)
        except NatronGuiTest.Skip as e:
            print("SKIP %s: %s" % (c.__name__, e))
        except Exception:
            print("FAIL %s: %s" % (c.__name__, (c.__doc__ or "").strip().splitlines()[0]))
            traceback.print_exc()
            failed.append(c.__name__)
        finally:
            for n in app.getChildren():
                if n.getScriptName() not in before:
                    n.destroy()
            wait_idle()
    check(not failed, "failed: %s" % ", ".join(failed))


def play_and_stop_before_quit(app):
    """Plays a Generator in Viewer1 (L) for a few frames, then stops it (K) and waits until the stop is processed:
    the viewer then arms its 200 ms timer (the player buttons), and the test must end within that time, for the
    exit tests that call NatronGuiTest.holdQuitAfterGuiClosing()."""
    require_plugin(GENERATOR)
    first, last = 1, 10
    app.getProjectParam("frameRange").set(first, last)
    viewer = viewer_node(app)
    v = app.getViewer("Viewer1")
    v.setFrameRange(first, last)
    gen = app.createNode(GENERATOR)
    check(gen is not None, "createNode(%s) failed" % GENERATOR)
    viewer.connectInput(0, gen)
    v.seek(first)
    wait_idle()
    NatronGuiTest.sendKey("Viewer1", "L")
    try:
        played = wait_until(lambda: v.getCurrentFrame() >= first + 3, 20,
                            step=lambda: NatronGuiTest.waitIdle(0.05, 0.0))
    finally:
        NatronGuiTest.sendKey("Viewer1", "K")
    check(played, "the playback did not reach frame %d: at frame %d" % (first + 3, v.getCurrentFrame()))
    # no settle time: the stop is processed (the timer is armed), and the timer has not fired yet
    check(NatronGuiTest.waitIdle(10, 0.0), "the playback did not stop with K")
    print("stopped at frame %d" % v.getCurrentFrame())


def preferences_window():
    """The Preferences window if it is shown, else None."""
    found = find_widgets(lambda w: w.metaObject().className() == "Natron::PreferencesPanel" and w.isVisible())
    return found[0] if found else None


def open_preferences():
    """Open the Preferences window with its shortcut (Edit > Preferences...); return it."""
    QtCore, QtGui, QtWidgets = qt_modules()
    seq = QtGui.QKeySequence(QtGui.QKeySequence.Preferences).toString(QtGui.QKeySequence.PortableText)
    NatronGuiTest.sendKey("NodeGraph", seq or "Shift+S")
    wait_idle()
    window = preferences_window()
    check(window is not None, "%s did not open the Preferences window" % (seq or "Shift+S"))
    return window


def show_preferences_page(label):
    """Click a page (e.g. "Plug-ins") in the list of pages of the Preferences window."""
    QtCore, QtGui, QtWidgets = qt_modules()
    window = preferences_window()
    check(window is not None, "the Preferences window is not shown")
    for tree in window.findChildren(QtWidgets.QTreeWidget):
        rows = [index for text, index in tree_rows(tree) if text == label] if tree.isVisible() else []
        if rows:
            tree.scrollTo(rows[0])
            center = tree.visualRect(rows[0]).center()
            mouse_click(tree.viewport(), center.x(), center.y())
            wait_idle()
            check(tree.currentIndex() == rows[0], "the click did not show the %s page" % label)
            return
    check(False, "no %s page in the Preferences" % label)


def preferences_button(text):
    """The button of the Preferences window with that text (e.g. "Save", "Discard", "Restore Defaults")."""
    QtCore, QtGui, QtWidgets = qt_modules()
    found = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and w.text().replace("&", "") == text
                         and w.isVisible() and w.window().metaObject().className() == "Natron::PreferencesPanel")
    check(len(found) == 1, "the %s button of the Preferences: %d" % (text, len(found)))
    return found[0]


def type_uncommitted_and_quit(text, field="number"):
    """Types text in a field of a Group's parameter without committing it, then quits (natron.quit(0)).

    The exit tests of a typed, uncommitted field call it: quitting closes the project (its parameters are deleted),
    then hides the window, which takes the focus from the field, and the field's focus out commits its text. Only
    the real focus (NATRON_TEST_NO_FOCUS=0, which ctest sets for these interactive tests) gives the field that focus
    out, so the function fails with the synthetic focus, and when the field doesn't have the focus.

    field is the field typed in: "number", the field of a Double parameter; "font size" or "font", the font size
    field or the line edit of the font menu of a rich text String parameter. For "font", text is None: the name of
    another font of the menu is typed.
    """
    import NatronEngine
    check(not synthetic_focus(), "this test needs the real focus (NATRON_TEST_NO_FOCUS=0)")
    QtWidgets = qt_modules()[2]
    node = natron.getGuiInstance(0).createNode("fr.inria.built-in.Group")
    check(node is not None, "createNode(Group) failed")
    if field == "number":
        param = node.createDoubleParam("tQuit", "Quit")
    else:
        param = node.createStringParam("tQuit", "Quit")
        param.setType(NatronEngine.StringParam.TypeEnum.eStringTypeRichTextMultiLine)
    node.refreshUserParamsGUI()
    open_settings_panel(node)
    click_page(node, "User")
    value = param.get()
    w = click_param_field("tQuit", "QLineEdit" if field == "font" else "SpinBox", count=1)
    if field != "number" and not w.hasFocus():
        # the test's click doesn't give the focus to the font fields (on Linux and macOS): SpinBox::focusInEvent()
        # refuses a mouse focus unless QApplication::mouseButtons() has a button pressed (against the wheel), which
        # the synthetic click doesn't set, and the font menu's line edit has the menu as its focus proxy. They get it
        # as with Tab
        w.setFocus(qt_modules()[0].Qt.TabFocusReason)
        wait_idle()
    if field == "font":
        combo = w.parentWidget()
        others = [combo.itemText(i) for i in range(combo.count())
                  if combo.itemText(i) != combo.currentText() and combo.itemText(i).replace(" ", "").isalpha()]
        check(others, "no other font in the font menu: %r" % combo.currentText())
        text = others[-1]
    field_keys(w, "Ctrl+A")
    type_text(w, text)
    wait_idle()
    # hasFocus(): the font menu's line edit has the menu as its focus proxy
    check(w.hasFocus(), "the field doesn't have the focus: %r has it" % QtWidgets.QApplication.focusWidget())
    check(w.text().startswith(text) and param.get() == value,
          "%r typed, not committed: the field shows %r, the value %r (was %r)" % (text, w.text(), param.get(), value))
    natron.quit(0)
    print("natron.quit() returned")


# The report of a project load in the GUI (GuiAppInstance::showPluginVersionsReport(): nodes of an older plug-in
# version, nodes whose OpenColorIO names are not in their configuration), which test mode also writes to the Qt messages
LOAD_REPORT_TITLE = "Plug-in versions and color spaces"


def script_editor_output():
    """The text of the output area of the Script Editor."""
    found = find_widgets(lambda w: w.metaObject().className() == "Natron::OutputScriptTextEdit")
    check(len(found) == 1, "OutputScriptTextEdit widgets: %d" % len(found))
    return found[0].toPlainText()


def load_report_dialog():
    """The visible report dialog and its text area, or None."""
    QtCore, QtGui, QtWidgets = qt_modules()
    found = find_widgets(lambda w: w.objectName() == "loadReport" and w.isVisible())
    check(len(found) <= 1, "report dialogs: %d" % len(found))
    if not found:
        return None
    edits = [w for w in found[0].findChildren(QtWidgets.QPlainTextEdit) if w.objectName() == "loadReportText"]
    check(len(edits) == 1, "the text areas of the report: %d" % len(edits))
    return found[0], edits[0]


def load_reports(current, project, what):
    """Loads a project and collects the reports of the load.

    Args:
      current: the app (natron.App) whose loadProject() loads it.
      project: the path of the project file.
      what: the step, for the failure messages.

    Returns:
      The app of the loaded project, and the texts of the reports that the load printed (without their title).
    """
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.clearMessageLog()
    reloaded = current.loadProject(project)
    wait_idle()
    check(reloaded is not None, "the project was not loaded (%s)" % what)
    log = list(NatronGuiTest.getDialogLog())
    check(not log, "modal dialogs at the load (%s): %r" % (what, log))
    messages = list(NatronGuiTest.getMessageLog())
    return reloaded, [m[len(LOAD_REPORT_TITLE) + 1:] for m in messages if m.startswith(LOAD_REPORT_TITLE + "\n")]


def check_load_report_dialog(report, what):
    """The dialog of the load report shows report, in a read-only text area whose text can be selected and copied."""
    QtCore, QtGui, QtWidgets = qt_modules()
    shown = load_report_dialog()
    check(shown is not None, "no report dialog (%s)" % what)
    dialog, edit = shown
    check(dialog.windowTitle() == LOAD_REPORT_TITLE,
          "the title of the report dialog: %r (%s)" % (dialog.windowTitle(), what))
    check(not dialog.isModal(), "the report dialog is modal (%s)" % what)
    check(edit.toPlainText() == report,
          "the dialog shows %r, not the report %r (%s)" % (edit.toPlainText(), report, what))
    check(edit.isReadOnly(), "the text of the report can be edited (%s)" % what)
    flags = edit.textInteractionFlags()
    check(bool(flags & QtCore.Qt.TextSelectableByMouse) and bool(flags & QtCore.Qt.TextSelectableByKeyboard),
          "the text of the report can't be selected (%s): %r" % (what, flags))
    clipboard = QtWidgets.QApplication.clipboard()
    clipboard.clear()
    edit.selectAll()
    edit.copy()
    check(clipboard.text() == report, "copying the selected report gave %r (%s)" % (clipboard.text(), what))
    clipboard.clear()
    copy = [b for b in dialog.findChildren(QtWidgets.QPushButton) if b.objectName() == "loadReportCopy"]
    check(len(copy) == 1, "the Copy buttons of the report: %d (%s)" % (len(copy), what))
    copy[0].click()
    check(clipboard.text() == report, "Copy gave %r (%s)" % (clipboard.text(), what))


def graph_target(group):
    """A target name for NatronGuiTest events to the node graph of group (None: the project's)."""
    if group is None:
        return "NodeGraph"
    QtCore, QtGui, QtWidgets = qt_modules()
    # the graph of a group of a closed project may wait for its deletion
    QtCore.QCoreApplication.sendPostedEvents(None, QtCore.QEvent.DeferredDelete)
    graphs = [w for w in find_widgets(lambda w: w.objectName() == group.getScriptName()
                                      and w.metaObject().className().endswith("NodeGraph"))
              if w.scene() is not None and w.scene().items()]
    check(len(graphs) == 1, "the node graphs of %s: %r" % (group.getScriptName(), graphs))
    name = group.getScriptName() + "_graph_for_test"
    graphs[0].setObjectName(name)
    return name


def find_in_graph(group, name):
    """The script names of the nodes that Find (Ctrl+F) in the node graph of group (None: the project's) selects
    when name is typed in its field."""
    QtCore, QtGui, QtWidgets = qt_modules()
    found = []

    def answer(title, text, class_name):
        check(class_name == "Natron::FindNodeDialog", "Ctrl+F opened a %s" % class_name)
        dialog = QtWidgets.QApplication.activePopupWidget()
        check(dialog is not None, "no find dialog")
        fields = [w for w in dialog.findChildren(QtWidgets.QLineEdit) if w.isVisible()]
        check(len(fields) == 1, "the field of the find dialog: %d" % len(fields))
        type_text(fields[0], name)
        gui = natron.getGuiInstance(0)
        nodes = gui.getSelectedNodes(group) if group is not None else gui.getSelectedNodes()
        found.append(sorted(n.getScriptName() for n in nodes))
        press_key(fields[0], "Escape")  # closes the dialog
        return None

    gui = natron.getGuiInstance(0)
    if group is not None:
        gui.clearSelection(group)
    else:
        gui.clearSelection()
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([answer])
    NatronGuiTest.sendKey(graph_target(group), "Ctrl+F")
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    check(len(found) == 1, "Find %r in the graph of %s: %r (dialogs %r)" % (
        name, group.getScriptName() if group is not None else "the project", found, NatronGuiTest.getDialogLog()))
    return found[0]


def write_png(path, width=4, height=2):
    """Writes an opaque 8-bit RGB PNG file."""
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress((b"\0" + bytes((200, 128, 64)) * width) * height)))
        f.write(chunk(b"IEND", b""))


def panel_of(node):
    """The settings panel of node (a Natron::NodeSettingsPanel widget), opened if it was not."""
    open_settings_panel(node)
    return settings_panel(node)


def answer_file_dialog(path):
    """The answer to the file dialog: path, as a user who types it and presses Open or Save."""
    QtCore, QtGui, QtWidgets = qt_modules()

    def answer(title, text, class_name):
        dialog = QtWidgets.QApplication.activeModalWidget()
        edit = dialog.focusWidget()  # the file name line edit has the focus when the dialog opens
        check(isinstance(edit, QtWidgets.QLineEdit),
              "%s: the focus widget is %r, not the file name" % (class_name, edit))
        edit.setText(path)
        check(QtCore.QMetaObject.invokeMethod(dialog, "openSelectedFiles"), "openSelectedFiles() failed")
        check(not dialog.isVisible(), "the file dialog did not accept %s" % path)
        return None
    return answer


def run_action(node, slot, answers, wait=True):
    """Runs the action slot of the Settings menu of the panel of node (opened already if not wait), with the dialog
    answers, and returns the dialog log once it has waited (else None: see dialog_log())."""
    panel = panel_of(node) if wait else settings_panel(node)
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(answers)
    check(qt_modules()[0].QMetaObject.invokeMethod(panel, slot), "%s() failed" % slot)
    if wait:
        wait_idle()
    NatronGuiTest.setDialogAnswers([])
    return dialog_log(node, slot) if wait else None


def dialog_log(node, slot):
    """The dialogs shown since run_action(node, slot, ...), printed."""
    log = list(NatronGuiTest.getDialogLog())
    print("%s on %s: dialogs %r" % (slot, node.getScriptName(), log))
    return log


def script_editor_widget(class_name):
    """The widget of the Script Editor of class Natron::class_name (InputScriptTextEdit, OutputScriptTextEdit)."""
    found = find_widgets(lambda w: w.metaObject().className() == "Natron::" + class_name)
    check(len(found) == 1, "%s widgets: %d" % (class_name, len(found)))
    return found[0]


def script_editor_button(tooltip_part):
    """The button of the Script Editor whose tooltip has tooltip_part."""
    QtWidgets = qt_modules()[2]
    found = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and tooltip_part in w.toolTip()
                         and w.parentWidget() is not None and w.parentWidget().parentWidget() is not None
                         and w.parentWidget().parentWidget().metaObject().className() == "Natron::ScriptEditor")
    check(len(found) == 1, "Script Editor buttons with %r in the tooltip: %d" % (tooltip_part, len(found)))
    return found[0]


class ScriptEditorOutput(object):
    """While Natron runs Python (a script of the Script Editor, a callback, a pasted text): the Python output goes to
    the catchers that Natron reads and shows in the Script Editor's output area.

    The test runner sends the output to the terminal (sys.__stdout__), which Natron does not read.
    """

    def __enter__(self):
        import __main__
        self.saved = (sys.stdout, sys.stderr)
        sys.stdout, sys.stderr = __main__.catchOut, __main__.catchErr

    def __exit__(self, *args):
        sys.stdout, sys.stderr = self.saved


class XTest(object):
    """Real key presses, pointer motions and clicks through the X server (XTest, X11 only), on a connection of its
    own (display, with the Xlib functions in x11), as a keyboard and a mouse make them. The pointer is put back where
    it was by close(): the next tests run in the same X server, where a pointer left over Natron's window would send
    them real Enter events."""

    def __init__(self):
        self.x11 = ctypes.cdll.LoadLibrary(ctypes.util.find_library("X11") or "libX11.so.6")
        self.xtst = ctypes.cdll.LoadLibrary(ctypes.util.find_library("Xtst") or "libXtst.so.6")
        x11 = self.x11
        x11.XOpenDisplay.restype = ctypes.c_void_p
        x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
        x11.XDefaultRootWindow.restype = ctypes.c_ulong
        x11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
        x11.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
        x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
        x11.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        x11.XStringToKeysym.restype = ctypes.c_ulong
        x11.XStringToKeysym.argtypes = [ctypes.c_char_p]
        x11.XQueryPointer.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong),
                                      ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int),
                                      ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int),
                                      ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_uint)]
        self.xtst.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
        self.xtst.XTestFakeButtonEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
        self.xtst.XTestFakeMotionEvent.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                                                   ctypes.c_ulong]
        self.display = x11.XOpenDisplay(None)
        check(self.display, "XOpenDisplay failed")
        self.root = x11.XDefaultRootWindow(self.display)
        self.pointer = self.query_pointer()

    def query_pointer(self):
        """The pointer's position on the screen."""
        x, y = ctypes.c_int(0), ctypes.c_int(0)
        w = [ctypes.c_ulong(0), ctypes.c_ulong(0)]
        i = [ctypes.c_int(0), ctypes.c_int(0)]
        mask = ctypes.c_uint(0)
        self.x11.XQueryPointer(self.display, self.root, ctypes.byref(w[0]), ctypes.byref(w[1]), ctypes.byref(x),
                               ctypes.byref(y), ctypes.byref(i[0]), ctypes.byref(i[1]), ctypes.byref(mask))
        return x.value, y.value

    def keycode(self, name):
        """The keycode of a key: an X keysym name ("Return", "Control_L", "plus") or one Latin-1 character ("e" or "E"
        for E, "-"; "+" separates the keys of keys(), "plus" types it)."""
        # (a Latin-1 character's keysym is its code, other characters' aren't; the names are case-sensitive, and the
        # keycode of NoSymbol is an unused key)
        if len(name) == 1:
            check(ord(name) <= 0xff, "%r is not a Latin-1 character: give its X keysym name" % name)
        keysym = ord(name.lower()) if len(name) == 1 else self.x11.XStringToKeysym(name.encode())
        check(keysym, "no keysym for %r" % name)
        code = self.x11.XKeysymToKeycode(self.display, keysym)
        check(code, "no keycode for %r" % name)
        return code

    def keys(self, keys, wait=0.3):
        """Types each key of keys, "Mod+Key" (see keycode()), as a keyboard does: the modifiers are pressed first and
        released last; then processes the events for wait seconds."""
        for k in keys:
            codes = [self.keycode(n) for n in k.split("+")]
            for c in codes:
                self.xtst.XTestFakeKeyEvent(self.display, c, True, 0)
            for c in reversed(codes):
                self.xtst.XTestFakeKeyEvent(self.display, c, False, 0)
        self.x11.XSync(self.display, 0)
        process(wait)

    def move_to(self, x, y):
        """The pointer to (x, y) on the screen."""
        self.xtst.XTestFakeMotionEvent(self.display, -1, x, y, 0)
        self.x11.XSync(self.display, 0)

    def move(self, widget, x, y):
        """The pointer to (x, y) in widget."""
        p = widget.mapToGlobal(qt_modules()[0].QPoint(int(x), int(y)))
        self.move_to(p.x(), p.y())

    def click(self, widget, x, y):
        """A left click at (x, y) in widget: the pointer moved there, then the button pressed and released."""
        self.move(widget, x, y)
        process(0.2)
        self.xtst.XTestFakeButtonEvent(self.display, 1, True, 0)
        self.xtst.XTestFakeButtonEvent(self.display, 1, False, 0)
        self.x11.XSync(self.display, 0)

    def close(self):
        """Puts the pointer back where it was, and closes the connection."""
        self.move_to(*self.pointer)
        self.x11.XCloseDisplay(self.display)
