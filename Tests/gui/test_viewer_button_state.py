# The state of the viewer buttons: P (pause), Shift+C (clip to format), Shift+W (region of interest), L and J (playback)
# turn off at the first press what is on, also after a press on the button that was released outside it: Qt then resets
# QAbstractButton::isDown(), while the button is still checked and looks on. And a click on the clip to format and full
# frame buttons changes back what a script changed.
import NatronGuiTest
from natrontest import *

CONSTANT = "net.sf.openfx.ConstantPlugin"
require_plugin(CONSTANT)

app.getProjectParam("frameRange").set(1, 100)
viewer = viewer_node(app)
v = app.getViewer("Viewer1")
v.setFrameRange(1, 100)
const = app.createNode(CONSTANT)
for frame in (1, 100):
    const.getParam("color").setValueAtTime(frame / 100.0, frame, 0)
viewer.connectInput(0, const)
wait_idle()


def cancel_click(button):
    """Press the button, which is on, and release it outside, as the user does to cancel a click: it is still on."""
    w = find_widget(button)
    x, y = w.width() / 2.0, w.height() / 2.0
    NatronGuiTest.penEvent(button, "move", x, y, "none")
    NatronGuiTest.penEvent(button, "press", x, y, "left")
    NatronGuiTest.penEvent(button, "move", x, y + 200, "left")
    NatronGuiTest.penEvent(button, "release", x, y + 200, "left")
    print("%s, released outside: down %r, checked %r" % (button, w.isDown(), w.isChecked()))
    check(w.isChecked(), "%s is off after a press released outside it" % button)


# the keys that toggle a state
for button, key, is_on in (("viewerPause", "P", v.isPaused), ("viewerRoI", "Shift+W", v.isUserRoIEnabled),
                           ("viewerClipToFormat", "Shift+C", v.isClipToProjectEnabled)):
    if not is_on():
        NatronGuiTest.sendKey("Viewer1", key)
        wait_idle()
    check(is_on(), "%s did not turn %s on" % (key, button))
    cancel_click(button)
    wait_idle()
    for expected in (False, True, False):
        NatronGuiTest.sendKey("Viewer1", key)
        wait_idle()
        checked = find_widget(button).isChecked()
        check(is_on() == expected and checked == expected, "%s: the state of %s is %r, its button %r, expected %r"
              % (key, button, is_on(), checked, expected))

# the playback keys: a second press stops the playback
for button, key in (("viewerPlayForward", "L"), ("viewerPlayBackward", "J")):
    NatronGuiTest.sendKey("Viewer1", key)
    check_playback_runs(app, key)
    cancel_click(button)
    check_playback_runs(app, "%s, then a press on its button released outside it" % key)
    NatronGuiTest.sendKey("Viewer1", key)
    try:
        check_playback_stopped(app, "%s pressed again" % key)
    finally:
        NatronGuiTest.sendKey("Viewer1", "K")
        wait_idle()

# a script changes the state, then a click changes it back
for button, is_on, set_on in (("viewerClipToFormat", v.isClipToProjectEnabled, v.setClipToProjectEnabled),
                              ("viewerFullFrame", v.isFullFrameProcessingEnabled, v.setFullFrameProcessingEnabled)):
    for state in (True, False):
        set_on(state)
        wait_idle()
        click_widget(button)
        wait_idle()
        check(is_on() == (not state), "a click on %s, set to %r by a script, left it" % (button, state))
