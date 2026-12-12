# Keypad shortcuts (#195, https://github.com/NatronGitHub/Natron/issues/195): the Roto nudges are on the keypad (4, 6,
# 2 and 8), so that the number keys above the letters still choose the viewer input. A keypad shortcut matched no
# key: the keypad modifier of the key event was discarded. It now matches the keypad key only, and the number key
# leaves the shape alone. The shortcut editor of the Preferences recorded a keypad key as the number key, so that no
# keypad shortcut could be set: it records "Num+4", and Validate binds it (Qt doesn't parse the native text of a
# keypad key, "Num4" on macOS, so Validate bound nothing). An alternative shortcut with the same
# modifiers as the first one never matched, and Validate kept the old keys, which went on matching. The shortcuts are
# not saved in the test mode, which uses the default ones (Documentation/source/devel/guitesting.rst): saving and
# loading (GuiApplicationManager::saveShortcuts(), loadShortcuts()) store the modifiers as a number, the keypad
# modifier included, which this test doesn't check.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

ROTO = "fr.inria.built-in.Roto"
require_plugin(GENERATOR)
require_plugin("net.sf.openfx.RotoPlugin")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTO)
roto.connectInput(0, gen)
viewer.connectInput(0, roto)
open_settings_panel(roto)
fit_viewer()
context = roto.getRotoContext()
cx, cy = rod_center(gen)


def click_at(px, py):
    NatronGuiTest.penEvent("Viewer1", "move", px, py, "none")
    NatronGuiTest.penEvent("Viewer1", "press", px, py, "left")
    NatronGuiTest.penEvent("Viewer1", "release", px, py, "left")
    wait_idle()


def points(curve):
    return [tuple(curve.getControlPointPosition(i, 1)[:2]) for i in range(curve.getNumControlPoints())]


# a closed square with the Bezier tool, then Ctrl+A selects it
SQUARE = [(cx - 100, cy - 100), (cx + 100, cy - 100), (cx + 100, cy + 100), (cx - 100, cy + 100)]
for p in SQUARE + SQUARE[:1]:
    click_at(*p)
check(len(roto_items(context)) == 1, "the clicks made %d items" % len(roto_items(context)))
curve = roto_items(context)[0]
check(curve.isCurveFinished(), "the shape is not closed")
NatronGuiTest.sendKey("Viewer1", "Ctrl+A")
wait_idle()
before = points(curve)

# the number key 4 does not nudge
NatronGuiTest.sendKey("Viewer1", "4")
wait_idle()
check(points(curve) == before, "the number key 4 moved the shape: %r -> %r" % (before, points(curve)))
# Keypad 4 nudges left, keypad 8 up
NatronGuiTest.sendKey("Viewer1", "Num+4")
wait_idle()
left = points(curve)
check(all(a[0] < b[0] and a[1] == b[1] for a, b in zip(left, before)),
      "Keypad 4 did not nudge left: %r -> %r" % (before, left))
NatronGuiTest.sendKey("Viewer1", "Num+8")
wait_idle()
up = points(curve)
check(all(a[1] > b[1] and a[0] == b[0] for a, b in zip(up, left)), "Keypad 8 did not nudge up: %r -> %r" % (left, up))

# The Preferences: the shortcut editor records a keypad key as such, and Validate binds it (the recorded text goes
# through keySequenceFromNativeText() and extractKeySequence(), which keep the keypad modifier). The test moves
# Nudge Left of Roto to Num+1, with the alternative shortcut Num+7: both have the same modifiers, and matchesKeybind()
# tried only the first shortcut whose modifiers matched.
seq = QtGui.QKeySequence(QtGui.QKeySequence.Preferences).toString(QtGui.QKeySequence.PortableText)
NatronGuiTest.sendKey("NodeGraph", seq or "Shift+S")  # Edit > Preferences...
wait_idle()


def line_edit(placeholder):
    """The shortcut editors (KeybindRecorder, which has no meta-object of its own), by their placeholder."""
    edits = find_widgets(lambda w: isinstance(w, QtWidgets.QLineEdit) and w.placeholderText() == placeholder)
    check(len(edits) == 1, "the shortcut editor %r: %d" % (placeholder, len(edits)))
    return edits[0]


def type_key(widget, key, mods):
    widget.clear()
    for event_type in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
        QtWidgets.QApplication.sendEvent(widget, QtGui.QKeyEvent(event_type, key, mods, chr(key)))
    wait_idle()


def native(portable):
    # the editors show the native text of a sequence ("Num4" on macOS)
    return QtGui.QKeySequence(portable, QtGui.QKeySequence.PortableText).toString(QtGui.QKeySequence.NativeText)


recorder = line_edit("Type to set shortcut")
alternative = line_edit("Type to set an alternative shortcut")
window = recorder.window()
trees = [t for t in window.findChildren(QtWidgets.QTreeWidget)
         if t.findItems("Nudge Left", QtCore.Qt.MatchExactly | QtCore.Qt.MatchRecursive, 0)]
check(len(trees) == 1, "the shortcuts tree of the Preferences: %d" % len(trees))
tree = trees[0]


def find_child(item, text):
    """The descendant of item with this text in column 0, or None (walking down, by index)."""
    for i in range(item.childCount()):
        child = item.child(i)
        found = child if child.text(0) == text else find_child(child, text)
        if found is not None:
            return found
    return None


groups = [tree.topLevelItem(i) for i in range(tree.topLevelItemCount())]
roto_groups = [g for g in groups if g.text(0) == "Roto Viewer Interface"]
check(len(roto_groups) == 1, "the Roto group of the shortcuts: %r" % [g.text(0) for g in groups])
nudges = [n for n in [find_child(roto_groups[0], "Nudge Left")] if n is not None]
check(len(nudges) == 1, "Nudge Left in the Roto Viewer Interface group of the shortcuts")
tree.setCurrentItem(nudges[0])
wait_idle()
check(recorder.text() == native("Num+4"), "Nudge Left shows %r, expected %r" % (recorder.text(), native("Num+4")))

# the number key is recorded as the number key, the keypad key as the keypad key
type_key(recorder, QtCore.Qt.Key_4, QtCore.Qt.NoModifier)
check(recorder.text() == native("4"),
      "the shortcut editor recorded %r, expected %r (4)" % (recorder.text(), native("4")))
type_key(recorder, QtCore.Qt.Key_1, QtCore.Qt.KeypadModifier)
check(recorder.text() == native("Num+1"),
      "the shortcut editor recorded %r, expected %r (Num+1)" % (recorder.text(), native("Num+1")))
type_key(alternative, QtCore.Qt.Key_7, QtCore.Qt.KeypadModifier)
check(alternative.text() == native("Num+7"),
      "the alternative editor recorded %r, expected %r (Num+7)" % (alternative.text(), native("Num+7")))
validate = [w for w in window.findChildren(QtWidgets.QAbstractButton) if w.text().replace("&", "") == "Validate"]
check(len(validate) == 1, "the Validate button of the Preferences: %d" % len(validate))
validate[0].click()
wait_idle()

# Num+1 and Num+7 nudge left now, and Num+4 no longer does
for key, moves in (("Num+1", True), ("Num+7", True), ("Num+4", False)):
    start = points(curve)
    NatronGuiTest.sendKey("Viewer1", key)
    wait_idle()
    end = points(curve)
    if moves:
        check(all(a[0] < b[0] and a[1] == b[1] for a, b in zip(end, start)),
              "%s did not nudge left: %r -> %r" % (key, start, end))
    else:
        check(end == start, "%s still nudges: %r -> %r" % (key, start, end))

# the defaults again, then the Preferences close without saving (the test mode saves no shortcut)
reset = [w for w in window.findChildren(QtWidgets.QAbstractButton)
         if w.text().replace("&", "") == "Reset" and w.parent() == validate[0].parent()]
check(len(reset) == 1, "the Reset button of the shortcuts: %d" % len(reset))
reset[0].click()
wait_idle()
discard = [w for w in window.findChildren(QtWidgets.QAbstractButton) if w.text().replace("&", "") == "Discard"]
check(len(discard) == 1, "the Discard button of the Preferences: %d" % len(discard))
discard[0].click()
wait_idle()
