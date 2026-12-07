# Regression test for https://github.com/NatronGitHub/Natron/pull/2214: the two text areas of the Script Editor
# have the font of the preferences "Script Editor > Font" and "Font Size" (the application stylesheet used to
# give them the font of the interface, whatever these said), with the tab width and the line-number gutter of
# that font, and the default font is a fixed-pitch one.
import os

from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

settings = natron.getSettings()
size_param = settings.getParam("scriptEditorFontSize")
check(size_param is not None, "no scriptEditorFontSize setting")
family_param = settings.getParam("scriptEditorFont")
check(family_param is not None, "no scriptEditorFont setting")
wait_idle()


def text_areas():
    """The input and the output text areas of the Script Editor."""
    found = {}
    for w in QtWidgets.QApplication.allWidgets():
        name = w.metaObject().className()
        if name in ("Natron::InputScriptTextEdit", "Natron::OutputScriptTextEdit"):
            check(name not in found, "two %s widgets" % name)
            found[name] = w
    check(len(found) == 2, "the text areas of the Script Editor were not found: %r" % sorted(found))
    return found


def check_font(size, family, what):
    """Checks the font of both text areas, their tab width and the width of the line-number gutter.

    Args:
      size: the expected size of the font, in points.
      family: the expected family, or None to check only the size.
      what: what was done before, for the messages.
    """
    # Family names are compared exactly, while ScriptEditor::reloadFont() ignores the case: both names come from
    # QFontDatabase here (the options of the preference and QFontInfo), so they agree in case.
    for name, w in text_areas().items():
        w.ensurePolished()
        info = QtGui.QFontInfo(w.font())
        check(info.pointSize() == size, "%s: %s has a %d pt font, not %d" % (what, name, info.pointSize(), size))
        if family is not None:
            check(info.family() == family, "%s: the font of %s is %r, not %r" % (what, name, info.family(), family))
        # a tab is 4 spaces of the font of the text, not of the interface
        check_close(w.tabStopDistance(), 4 * QtGui.QFontMetricsF(w.font()).horizontalAdvance(" "), 0.01,
                    "%s: the tab width of %s" % (what, name))
        if name == "Natron::InputScriptTextEdit":
            # the line-number gutter is as wide as the numbers in the font of the text (InputScriptTextEdit::getLineNumberAreaWidth())
            gutters = [c for c in w.children() if c.objectName() == "LineNumberWidget"]
            check(len(gutters) == 1, "%s: %d line-number gutters" % (what, len(gutters)))
            digits = len(str(max(1, w.blockCount())))
            expected = 3 + QtGui.QFontMetrics(w.font()).horizontalAdvance("9") * digits
            check(gutters[0].width() == expected,
                  "%s: the line-number gutter is %d pixels wide, not %d" % (what, gutters[0].width(), expected))


def available(family):
    """Whether the font family is installed (QFontInfo gives the family that a QFont resolves to)."""
    return QtGui.QFontInfo(QtGui.QFont(family, 12)).family() == family


# the default family: Courier New, else the fixed-pitch family of the system, not the first family of the list
# (on Linux, the family of systemFont(FixedFont) is often the alias "Monospace": QFontInfo resolves it)
options = family_param.getOptions()
if "Courier New" in options:
    expected_default = "Courier New"
else:
    expected_default = QtGui.QFontInfo(QtGui.QFontDatabase.systemFont(QtGui.QFontDatabase.FixedFont)).family()
if expected_default in options:
    default_family = family_param.getOption(family_param.getDefaultValue())
    check(default_family == expected_default,
          "the default Script Editor font is %r, not %r" % (default_family, expected_default))

# the interface font must not be the one the test asks for, or the test proves nothing
interface_size = QtGui.QFontInfo(QtWidgets.QApplication.font()).pointSize()
family = family_param.getOption(family_param.get())
if not available(family):
    family = None  # the family of the preference is not on this system: only the size is applied

# as Natron starts: the font of the preferences, not the one of the interface (under --test, which implies
# --no-settings, both sizes are the default one: the family is the part that fails without the fix)
size = size_param.get()
check_font(size, family, "at start-up")

# the preference is followed when it changes
for size in (interface_size + 6, interface_size + 2, interface_size + 9):
    size_param.set(size)
    wait_idle()
    check_font(size, family, "after setting the font size to %d" % size)

try:
    font_db = QtGui.QFontDatabase()
except TypeError:
    font_db = QtGui.QFontDatabase  # Qt 6: only static functions

# the Script Editor font choice has no private family of the system (on macOS ".AppleSystemUIFont" and the
# like), while the interface font choice keeps them (on macOS ".AppleSystemUIFont" is the system font)
private = [f for f in family_param.getOptions() if font_db.isPrivateFamily(f)]
check(not private, "private font families are offered for the Script Editor: %r" % private[:5])
system_param = settings.getParam("systemFont")
check(system_param is not None, "no systemFont setting")
# the lists are made at start-up, and macOS adds private families (fallbacks) to QFontDatabase later on: compare
# the two lists, not the list of the database
system_options = system_param.getOptions()
expected = [f for f in system_options if not font_db.isPrivateFamily(f)]
check(family_param.getOptions() == expected,
      "the Script Editor font choice is not the interface font choice without its private families")
if ".AppleSystemUIFont" in font_db.families(QtGui.QFontDatabase.Latin):
    check(".AppleSystemUIFont" in system_options, "the interface font choice lost the system font .AppleSystemUIFont")

# the family preference is followed too: the first other family that is installed, smoothly scalable (the size of the
# preference is applied) and not private (".AppleSystemUIFont" on macOS may resolve to another font),
# or the family named by NATRON_TEST_SCRIPT_EDITOR_FONT (to check one by hand)
forced = os.environ.get("NATRON_TEST_SCRIPT_EDITOR_FONT")
if forced:
    check(forced in family_param.getOptions(), "NATRON_TEST_SCRIPT_EDITOR_FONT=%r is not a choice" % forced)
    others = [forced]
else:
    others = [f for f in family_param.getOptions()
              if f != family and available(f) and font_db.isSmoothlyScalable(f) and not font_db.isPrivateFamily(f)]
if others:
    other = others[0]
    family_param.set(family_param.getOptions().index(other))
    wait_idle()
    check_font(size, other, "after choosing the font %r" % other)

# the rest of the interface keeps its font, down to the scroll bars and the context menus of the two text areas
check(QtGui.QFontInfo(QtWidgets.QApplication.font()).pointSize() == interface_size, "the font of the application changed")
# a context menu exists only while it is open: create the standard one of each text area (its parent is the text area)
menus = [w.createStandardContextMenu() for w in text_areas().values()]
checked = {"QScrollBar": 0, "QMenu": 0}
for w in QtWidgets.QApplication.allWidgets():
    parent = w.parentWidget()
    in_editor = False
    while parent is not None:
        if parent.metaObject().className() in ("Natron::InputScriptTextEdit", "Natron::OutputScriptTextEdit"):
            in_editor = True
            break
        parent = parent.parentWidget()
    if in_editor and isinstance(w, (QtWidgets.QScrollBar, QtWidgets.QMenu)):
        w.ensurePolished()
        got = QtGui.QFontInfo(w.font()).pointSize()
        check(got == interface_size, "a %s of the editor has a %d pt font, not %d" % (w.metaObject().className(), got, interface_size))
        checked["QMenu" if isinstance(w, QtWidgets.QMenu) else "QScrollBar"] += 1
check(checked["QScrollBar"] > 0 and checked["QMenu"] == len(menus),
      "the scroll bars and the context menus of the editor were not all found: %r" % checked)
# the wrappers own the menus (createStandardContextMenu() gives them to the caller): dropping them deletes the menus
del menus
wait_idle()
