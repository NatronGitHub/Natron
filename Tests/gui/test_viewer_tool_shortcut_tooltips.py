# Viewer interfaces: the tooltips of the tool buttons and of the buttons of a node's viewer interface give their
# keyboard shortcut (#783, https://github.com/NatronGitHub/Natron/issues/783). The Roto and RotoPaint tools showed
# none: their shortcuts (Q, D, V, and RotoPaint's N, C, X, E) are those of their tool buttons, which the tooltips did
# not look up. The Tracker buttons (track backward Z, previous X, next C, forward V) showed none either: the parameter
# tooltips never gave the viewer shortcuts. The tooltips are built with the viewer interface of the node.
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
ROTO_TOOLS = {"SelectionToolButton": "Q", "EditPointsToolButton": "D", "EditBezierToolButton": "V"}
PAINT_TOOLS = {"PaintBrushToolButton": "N", "CloneToolButton": "C", "EffectToolButton": "X", "MergeToolButton": "E"}
for plugin_id, expected in (("fr.inria.built-in.Roto", ROTO_TOOLS),
                            ("fr.inria.built-in.RotoPaint", dict(ROTO_TOOLS, **PAINT_TOOLS))):
    roto = app.createNode(plugin_id)
    roto.connectInput(0, gen)
    viewer.connectInput(0, roto)
    open_settings_panel(roto)
    wait_idle()
    seen = {}
    for w in all_widgets():
        if w.metaObject().className() == "Natron::ViewerToolButton" and w.isVisible():
            for action in w.actions():
                role = action.data()[0]
                seen.setdefault(role, []).append(action.toolTip())
    for role, key in expected.items():
        check(role in seen, "%s: no visible tool button %s: %r" % (plugin_id, role, sorted(seen)))
        for tooltip in seen[role]:
            check(shortcut_text(key) in tooltip, "%s: a %s tool tooltip lacks its shortcut %s: %r"
                  % (plugin_id, role, key, tooltip))
    close_settings_panel(roto)

tracker = app.createNode("fr.inria.built-in.Tracker")
tracker.connectInput(0, gen)
viewer.connectInput(0, tracker)
open_settings_panel(tracker)
wait_idle()
for name, key in (("trackBW", "Z"), ("trackPrevious", "X"), ("trackNext", "C"), ("trackFW", "V")):
    buttons = [w for w in all_widgets() if w.objectName() == name and w.isVisible()]
    check(len(buttons) == 1, "the visible %s buttons: %d" % (name, len(buttons)))
    check(shortcut_text(key) in buttons[0].toolTip(), "the %s tooltip lacks its shortcut %s: %r"
          % (name, key, buttons[0].toolTip()))
