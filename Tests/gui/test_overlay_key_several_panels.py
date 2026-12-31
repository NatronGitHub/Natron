# Test of the set-up of #2458: with the settings panels of Transform, CornerPin and net.natron.test.OverlayDrag open, so
# that the viewer draws the three overlays, E reaches the overlay of OverlayDrag, which adds 1 to its parameter x
# (Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp), outside a playback and during one, just after a parameter
# change, and K still stops the playback. It did not, in 5 runs out of 5 on 2026-12-05 (during the review of #2451,
# whose runs were on macOS), with the panels opened in the order Transform, CornerPin, OverlayDrag, while it did with
# OverlayDrag's panel alone (Tests/gui/test_overlay_key_undo.py). On Linux, this test passes at the merge of #2451
# (3af7c8842) too.
# The viewer asks the overlays for a key from the last panel opened to the first one (Gui::addVisibleDockablePanel(),
# Gui::getNodesEntitledForOverlays()), and the first overlay that traps it stops the walk, as OpenFX requires: both
# orders are checked, so that OverlayDrag is asked first, then last. The overlays of Transform and CornerPin don't trap
# E (openfx-misc's TransformInteractHelper::keyDown() takes only the modifier keys, and
# CornerPinTransformInteract::keyDown() only Escape).
import NatronGuiTest
from natrontest import *

DRAG = "net.natron.test.OverlayDrag"
TRANSFORM = "net.sf.openfx.TransformPlugin"
CORNER_PIN = "net.sf.openfx.CornerPinPlugin"
for plugin in (GENERATOR, DRAG, TRANSFORM, CORNER_PIN):
    require_plugin(plugin)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
transform = app.createNode(TRANSFORM)
corner_pin = app.createNode(CORNER_PIN)
node = app.createNode(DRAG)
for n, plugin in ((gen, GENERATOR), (transform, TRANSFORM), (corner_pin, CORNER_PIN), (node, DRAG)):
    check(n is not None, "createNode(%s) failed" % plugin)
check(transform.connectInput(0, gen) and corner_pin.connectInput(0, transform) and node.connectInput(0, corner_pin)
      and viewer.connectInput(0, node), "could not connect Generator, Transform, CornerPin, OverlayDrag, viewer")
x = node.getParam("x")
y = node.getParam("y")
app.getProjectParam("frameRange").set(1, 1000)
v = app.getViewer("Viewer1")
v.setFrameRange(1, 1000)

for order in ((transform, corner_pin, node), (node, corner_pin, transform)):
    names = " then ".join(n.getScriptName() for n in order)
    for n in order:
        open_settings_panel(n)
    fit_viewer()
    v.redraw()
    wait_idle()
    drawn = [o["node"].split(".")[-1] for o in NatronGuiTest.getOverlayInfo("Viewer1")]
    print("panels opened: %s; overlays drawn: %r" % (names, drawn))
    for n in order:
        check(n.getScriptName() in drawn,
              "panels %s: the overlay of %s is not drawn: %r" % (names, n.getScriptName(), drawn))

    # the mouse over the viewer gives it the keyboard focus, and the overlays their GainFocus, before which an OpenFX
    # interact gets no key action
    cx, cy = rod_center(gen)
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
    wait_idle()
    v.seek(1)
    wait_idle()
    x0 = x.getValue()
    NatronGuiTest.sendKey("Viewer1", "E")
    wait_idle()
    print("panels %s, E: x %r -> %r" % (names, x0, x.getValue()))
    check(x.getValue() == x0 + 1.0, "panels %s, E: x is %r instead of %r" % (names, x.getValue(), x0 + 1.0))

    # during a playback, just after a parameter change (as in test_overlay_key_undo.py)
    x0 = x.getValue()
    NatronGuiTest.sendKey("Viewer1", "L")
    try:
        check_playback_runs(app, "panels %s, L" % names)
        y.setValue(y.getValue() + 1.0)
        NatronGuiTest.waitIdle(0.25, 0.0)
        NatronGuiTest.sendKey("Viewer1", "E")
        NatronGuiTest.waitIdle(0.1, 0.0)
        check_playback_runs(app, "panels %s, E during a playback" % names)
    finally:
        NatronGuiTest.sendKey("Viewer1", "K")
    check_playback_stopped(app, "panels %s, a parameter change during a playback, then K" % names)
    print("panels %s, E during a playback, after a parameter change: x %r -> %r" % (names, x0, x.getValue()))
    check(x.getValue() == x0 + 1.0,
          "panels %s, E during a playback: x is %r instead of %r" % (names, x.getValue(), x0 + 1.0))

    for n in order:
        close_settings_panel(n)
