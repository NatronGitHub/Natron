# Viewer overlays of the selected nodes (#2316, #1921): the viewer draws the overlay of a node while its settings
# panel is open, and NatronGuiTest.getOverlayInfo() lists what it drew at its last redraw: one "ofx" entry for the
# interact of an OpenFX plug-in, one "host" entry for each handle that Natron draws for a parameter
# (kOfxParamPropUseHostOverlayHandle), none for a hidden parameter, none once the panel is closed, and none while the
# overlays are hidden (the O key).
# net.natron.test.OverlayV1V2 (Tests/OfxTestPlugin/NatronTestPluginOverlay.cpp) has an overlay interact;
# net.natron.test.HostOverlayHandle (NatronTestPluginHostOverlayHandle.cpp) asks for the host's handle on its
# parameters xyAbsolute and normalisedXYAbsolute.
import NatronGuiTest
from natrontest import *

OVERLAY = "net.natron.test.OverlayV1V2"
HANDLE = "net.natron.test.HostOverlayHandle"
require_plugin(GENERATOR)
require_plugin(OVERLAY)
require_plugin(HANDLE)

QtCore = qt_modules()[0]

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
ofx = app.createNode(OVERLAY)
ofx.connectInput(0, gen)
handle = app.createNode(HANDLE)
handle.connectInput(0, ofx)
viewer.connectInput(0, handle)
fit_viewer()


def overlays():
    """The overlays drawn at the last redraw, after a redraw of the viewer."""
    app.getViewer("Viewer1").redraw()
    wait_idle()
    return [(o["node"], o["kind"], o["param"]) for o in NatronGuiTest.getOverlayInfo("Viewer1")]


def close_settings_panel(node):
    """Closes the settings panel of node, as its close button does."""
    QtWidgets = qt_modules()[2]
    panels = [w for w in QtWidgets.QApplication.allWidgets() if w.objectName() == node.getScriptName()
              and w.metaObject().className().endswith("NodeSettingsPanel")]
    check(len(panels) == 1, "%d settings panels named %s" % (len(panels), node.getScriptName()))
    check(QtCore.QMetaObject.invokeMethod(panels[0], "closePanel"), "closePanel() failed")
    wait_idle()


# app.createNode() opens no settings panel: no overlay
check(overlays() == [], "overlays drawn without an open settings panel: %r" % overlays())

open_settings_panel(ofx)
got = overlays()
print("OverlayV1V2 panel open: %r" % got)
check(got == [(ofx.getScriptName(), "ofx", None)], "with the OverlayV1V2 panel open: %r" % got)

open_settings_panel(handle)
got = overlays()
print("both panels open: %r" % got)
handle_entries = [o for o in got if o[0] == handle.getScriptName()]
check(sorted(o[2] for o in handle_entries if o[1] == "host") == ["normalisedXYAbsolute", "xyAbsolute"],
      "the host handles of HostOverlayHandle: %r" % handle_entries)
check((ofx.getScriptName(), "ofx", None) in got, "the OverlayV1V2 overlay is not drawn any more: %r" % got)
# the panel opened last is on top of the properties bin, and its overlay is drawn last (on top)
check(got[-1][0] == handle.getScriptName(), "the overlay of the last opened panel is not drawn last: %r" % got)

# a hidden parameter has no handle
handle.getParam("xyAbsolute").setVisible(False)
got = overlays()
check([o[2] for o in got if o[1] == "host"] == ["normalisedXYAbsolute"],
      "host handles with xyAbsolute hidden: %r" % got)
handle.getParam("xyAbsolute").setVisible(True)
check(len([o for o in overlays() if o[1] == "host"]) == 2, "xyAbsolute shown again has no handle")

# the O key hides all the overlays, and shows them again
NatronGuiTest.sendKey("Viewer1", "O")
got = overlays()
check(got == [], "overlays drawn while they are hidden (O): %r" % got)
NatronGuiTest.sendKey("Viewer1", "O")
check(len(overlays()) == 4, "the overlays are not shown again by O: %r" % overlays())

# a closed panel's node draws nothing
close_settings_panel(handle)
got = overlays()
check(got == [(ofx.getScriptName(), "ofx", None)], "after closing the HostOverlayHandle panel: %r" % got)
close_settings_panel(ofx)
check(overlays() == [], "overlays drawn after closing both panels: %r" % overlays())
