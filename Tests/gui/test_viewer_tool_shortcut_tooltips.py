# Viewer interfaces: the tooltips of the tool buttons and of the buttons of a node's viewer interface give their
# keyboard shortcut (#783, https://github.com/NatronGitHub/Natron/issues/783). The Roto and RotoPaint tools showed
# none: their shortcuts (Q, D, V, and RotoPaint's N, C, X, E) are those of their tool buttons, which the tooltips did
# not look up. The Tracker buttons (track backward Z, previous X, next C, forward V) showed none either: the parameter
# tooltips never gave the viewer shortcuts. The tooltips are built with the viewer interface of the node. Every tool
# button is shown, and the current tool's down, in a short viewer, where the toolbar scrolls; and two viewers
# stacked, each with the RotoPaint toolbar, keep the main window within the screen.
# Needs openfx-misc (the Roto and Tracker plug-ins).
import NatronGuiTest
from natrontest import *

for p in ("net.sf.openfx.RotoPlugin", "net.sf.openfx.TransformPlugin", "net.sf.openfx.CornerPinPlugin"):
    require_plugin(p)
require_plugin(GENERATOR)


def shortcut_text(key):
    return "Keyboard shortcut: %s" % key


viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
# a short viewer (a small screen, such as the macOS CI runner's 1024x768, gives its whole pane about 160 pixels): a
# toolbar too short for its buttons hid the last ones behind its extension button, whose menu showed empty rows, so
# that their tools could not be chosen with the mouse, and the button of the current tool was not shown. The pane is
# made as short as it can be with an image area (and a toolbar) still 60 pixels high, much less than the toolbars.
image_area = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerGL")[0]
for i in range(40):
    give_viewer_room(share=0.02 + 0.01 * i)
    if image_area.height() >= 60:
        break
print("the image area of the viewer is %d pixels high" % image_area.height())
ROTO_TOOLS = {"SelectionToolButton": "Q", "EditPointsToolButton": "D", "EditBezierToolButton": "V"}
PAINT_TOOLS = {"PaintBrushToolButton": "N", "CloneToolButton": "C", "EffectToolButton": "X", "MergeToolButton": "E"}
for plugin_id, expected in (("fr.inria.built-in.Roto", ROTO_TOOLS),
                            ("fr.inria.built-in.RotoPaint", dict(ROTO_TOOLS, **PAINT_TOOLS))):
    roto = app.createNode(plugin_id)
    roto.connectInput(0, gen)
    viewer.disconnectInput(0)  # connectInput() does not replace an input; the keys go to the nodes the viewer shows
    check(viewer.connectInput(0, roto), "the viewer cannot show %s" % plugin_id)
    open_settings_panel(roto)
    wait_idle()
    seen = {}
    for w in all_widgets():
        if w.metaObject().className() == "Natron::ViewerToolButton" and w.isVisible():
            for action in w.actions():
                role = action.data()[0]
                seen.setdefault(role, []).append(action.toolTip())
    print("%s: the viewer is %d pixels high" % (plugin_id, find_widget("Viewer1").height()))
    # every tool button is shown, also in the short viewer
    for role, key in expected.items():
        check(role in seen, "%s: no visible tool button %s: %r" % (plugin_id, role, sorted(seen)))
        for tooltip in seen[role]:
            check(shortcut_text(key) in tooltip, "%s: a %s tool tooltip lacks its shortcut %s: %r"
                  % (plugin_id, role, key, tooltip))
    # the toolbar scrolls in the short viewer, so that its last button can be brought into view
    QtCore, QtGui, QtWidgets = qt_modules()
    buttons = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerToolButton" and w.isVisible())
    last = max(buttons, key=lambda b: b.mapToGlobal(QtCore.QPoint(0, 0)).y())
    area = last.parentWidget()
    while area is not None and not isinstance(area, QtWidgets.QScrollArea):
        area = area.parentWidget()
    check(area is not None, "%s: the toolbar is in no scroll area" % plugin_id)
    area.ensureWidgetVisible(last, 0, 0)
    wait_idle()
    check(area.verticalScrollBar().maximum() > 0, "%s: the toolbar does not scroll in a viewer %d pixels high"
          % (plugin_id, image_area.height()))
    shown = QtCore.QRect(last.mapTo(area.viewport(), QtCore.QPoint(0, 0)), last.size())
    view = area.viewport().rect()
    check(view.contains(shown), "%s: the last tool button, at %r, cannot be scrolled into the toolbar's %r"
          % (plugin_id, shown, view))
    # a click on the toolbar outside its buttons leaves the keyboard focus to the viewer, whose Right key still steps
    # a frame (a scroll area that took the focus kept the arrow keys). Qt gives the focus of a click to the first
    # widget, from the one clicked up to its window, that takes the click focus (QApplication, for the mouse events
    # of the window system, which the harness's synthetic ones are not): that one gets the key, or the viewer if none.
    toolbar = last.parentWidget()
    taker = toolbar
    while taker is not None and not (int(taker.focusPolicy()) & int(QtCore.Qt.ClickFocus)):
        taker = None if taker.isWindow() else taker.parentWidget()
    check(not isinstance(taker, QtWidgets.QScrollArea),
          "%s: a click on the toolbar outside its buttons gives the keyboard focus to its scroll area" % plugin_id)
    frame = app.getViewer("Viewer1").getCurrentFrame()
    press_key(taker if taker is not None else image_area, "Right")
    wait_idle()
    check(app.getViewer("Viewer1").getCurrentFrame() == frame + 1,
          "%s: after a click on the toolbar, Right went from frame %d to %d, not to the next one"
          % (plugin_id, frame, app.getViewer("Viewer1").getCurrentFrame()))
    if expected is not ROTO_TOOLS:
        # the shortcuts of the last tools select them, and their buttons show it
        select_roto_tool("C", "Clone Tool")
        select_roto_tool("X", "Smear Tool")
        # a second viewer below the first one gets the RotoPaint toolbar too: the two keep the main window within the
        # screen (the toolbar used to set its full height, 370 pixels, as the minimum height of each viewer)
        window = find_widget("Viewer1").window()
        viewer2 = app.createNode("fr.inria.built-in.Viewer")
        viewer2.connectInput(0, roto)
        wait_idle()
        pane = find_widget("Viewer1")
        while pane.metaObject().className() != "Natron::TabWidget":
            pane = pane.parentWidget()
        below = app.getTabWidget(pane.objectName()).splitVertically()
        check(app.moveTab(viewer2.getScriptName(), below), "moveTab(%s) failed" % viewer2.getScriptName())
        wait_idle()
        available = window.windowHandle().screen().availableGeometry()
        print("two viewers stacked: the main window is %d pixels high (minimum %d), the screen %d"
              % (window.frameGeometry().height(), window.minimumSizeHint().height(), available.height()))
        check(window.minimumSizeHint().height() <= available.height()
              and window.frameGeometry().height() <= available.height(),
              "two viewers stacked with the RotoPaint toolbar: the main window (%d pixels high, minimum %d) leaves "
              "the screen (%d)" % (window.frameGeometry().height(), window.minimumSizeHint().height(),
                                   available.height()))
        viewer2.destroy()
        wait_idle()
    close_settings_panel(roto)

tracker = app.createNode("fr.inria.built-in.Tracker")
tracker.connectInput(0, gen)
viewer.disconnectInput(0)
check(viewer.connectInput(0, tracker), "the viewer cannot show the Tracker")
open_settings_panel(tracker)
wait_idle()
for name, key in (("trackBW", "Z"), ("trackPrevious", "X"), ("trackNext", "C"), ("trackFW", "V")):
    buttons = [w for w in all_widgets() if w.objectName() == name and w.isVisible()]
    check(len(buttons) == 1, "the visible %s buttons: %d" % (name, len(buttons)))
    check(shortcut_text(key) in buttons[0].toolTip(), "the %s tooltip lacks its shortcut %s: %r"
          % (name, key, buttons[0].toolTip()))
