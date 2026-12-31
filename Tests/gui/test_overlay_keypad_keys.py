# The keypad keys reach the interacts with the keypad key symbols: kOfxPropKeySym "represents a raw key press, it does
# not represent the 'character value' of the key" (ofxKeySyms.h). Qt reports keypad 4 as Qt::Key_4 with
# Qt::KeypadModifier, and Natron sent it as kOfxKey_4, the key of the digit row, so that an overlay could not tell them
# apart. The overlay and the parameter interact of net.natron.test.OverlayInput
# (Tests/OfxTestPlugin/NatronTestPluginOverlayInput.cpp) count the key symbols of their key down, repeat and up
# actions. Checked, in the viewer and in the settings panel:
# - the keypad digits, operators, Enter and Space are kOfxKey_KP_*, in the three actions; the digit row, Return, the
#   space bar and the arrows keep their symbols (keypad Tab, kOfxKey_KP_Tab, isn't checked: QWidget::event() gives a
#   Tab press to the focus chain, not to the widget);
# - the keypad's navigation keys (keypad 4 with Num Lock off, or with Shift on Windows and X11, which Qt reports as
#   Qt::Key_Left with Qt::KeypadModifier) are kOfxKey_KP_Left etc., except on macOS, where Qt sets
#   Qt::KeypadModifier on the arrow keys too: they stay kOfxKey_Left there.
# The keys are sent as Qt key events (QApplication.sendEvent(), without the shortcuts), as the window system gives them
# to Qt, with an auto-repeat: the auto-repeat release gives no key up action, in the viewer and in the parameter
# interact, which sent one.
import sys

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

INPUT = "net.natron.test.OverlayInput"
require_plugin(GENERATOR)
require_plugin(INPUT)

MACOS = sys.platform == "darwin"
# ofxKeySyms.h
SYM = {"4": 0x034, "KP_4": 0xFFB4, "KP_0": 0xFFB0, "KP_9": 0xFFB9, "KP_Add": 0xFFAB, "KP_Subtract": 0xFFAD,
       "KP_Multiply": 0xFFAA, "KP_Divide": 0xFFAF, "KP_Decimal": 0xFFAE, "KP_Enter": 0xFF8D, "Return": 0xFF0D,
       "Left": 0xFF51, "KP_Left": 0xFF96, "Home": 0xFF50, "KP_Home": 0xFF95, "space": 0x020, "KP_Space": 0xFF80}

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
node = app.createNode(INPUT)
check(node is not None, "createNode(%s) failed" % INPUT)
node.connectInput(0, gen)
viewer.connectInput(0, node)
open_settings_panel(node)
fit_viewer()
# the mouse over the viewer gives the overlay its GainFocus, before which it gets no key action
cx, cy = rod_center(gen)
NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
wait_idle()


def count(prefix, action, sym):
    """The number of key actions with that key symbol, whatever the modifiers."""
    return sum(test_plugin_counter("OverlayInput.%s%s.sym.%d.modifiers.%d" % (prefix, action, sym, m))
               for m in range(-1, 16))


def counts(prefix, sym):
    return tuple(count(prefix, a, sym) for a in ("keyDown", "keyRepeat", "keyUp"))


def send(widget, key, mods, text):
    """A key press, held (one repeat), then released, as Qt key events: X11 and Wayland send the repeat as an
    auto-repeat release and press pair, which gives no key up action."""
    for event_type, repeat in ((QtCore.QEvent.KeyPress, False), (QtCore.QEvent.KeyRelease, True),
                               (QtCore.QEvent.KeyPress, True), (QtCore.QEvent.KeyRelease, False)):
        QtWidgets.QApplication.sendEvent(widget, QtGui.QKeyEvent(event_type, key, mods, text, repeat))
    wait_idle()


K = QtCore.Qt
KP = K.KeypadModifier
CASES = [
    # (Qt key, modifiers, text, expected symbol)
    (K.Key_4, K.NoModifier, "4", "4"),
    (K.Key_4, KP, "4", "KP_4"),
    (K.Key_0, KP, "0", "KP_0"),
    (K.Key_9, KP, "9", "KP_9"),
    (K.Key_Plus, KP, "+", "KP_Add"),
    (K.Key_Minus, KP, "-", "KP_Subtract"),
    (K.Key_Asterisk, KP, "*", "KP_Multiply"),
    (K.Key_Slash, KP, "/", "KP_Divide"),
    (K.Key_Period, KP, ".", "KP_Decimal"),
    (K.Key_Enter, KP, "\r", "KP_Enter"),
    (K.Key_Return, K.NoModifier, "\r", "Return"),
    (K.Key_Space, K.NoModifier, " ", "space"),
    (K.Key_Space, KP, " ", "KP_Space"),
    (K.Key_Left, K.NoModifier, "", "Left"),
    (K.Key_Left, KP, "", "Left" if MACOS else "KP_Left"),
    (K.Key_Left, KP | K.ShiftModifier, "", "Left" if MACOS else "KP_Left"),
    (K.Key_Home, KP, "", "Home" if MACOS else "KP_Home"),
]


def viewer_gl():
    gls = find_widgets(lambda w: w.metaObject().className().split("::")[-1] == "ViewerGL" and w.isVisible())
    check(len(gls) == 1, "the viewer's OpenGL widget: %d" % len(gls))
    return gls[0]


# the parameter interact of "interact" (a CustomParamInteract, which has no meta-object of its own), named after its
# parameter (KnobGui::nameParamWidgets())
interacts = find_widgets(lambda w: w.objectName() == "interact" and isinstance(w, QtWidgets.QOpenGLWidget) and w.isVisible())
check(len(interacts) == 1, "the interact of the parameter interact: %d" % len(interacts))
# (name, counter prefix, widget, key downs per press): a key repeat that no viewer overlay catches is also sent to them
# as a key down (ViewerTab::keyPressEvent(), #1595)
targets = (("viewer overlay", "", viewer_gl(), 2), ("parameter interact", "param.", interacts[0], 1))

for where, prefix, widget, downs in targets:
    for key, mods, text, name in CASES:
        before = counts(prefix, SYM[name])
        send(widget, key, mods, text)
        after = counts(prefix, SYM[name])
        expected = (before[0] + downs, before[1] + 1, before[2] + 1)
        print("%s, key %#x modifiers %#x: %s down, repeat, up %r -> %r" % (where, int(key), int(mods), name, before, after))
        check(after == expected,
              "%s, Qt key %#x with modifiers %#x: kOfxKey_%s (down, repeat, up) went from %r to %r, expected %r"
              % (where, int(key), int(mods), name, before, after, expected))
