# The two text areas of the Script Editor have the font of the preferences "Script Editor > Font" and
# "Font Size": the application stylesheet used to give them the font of the interface, whatever these said.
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

# as Natron starts: the size of the preferences, not the one of the interface
size = size_param.get()
if size != interface_size:
    check_font(size, family, "at start-up")

# the preference is followed when it changes
for size in (interface_size + 6, interface_size + 2, interface_size + 9):
    size_param.set(size)
    wait_idle()
    check_font(size, family, "after setting the font size to %d" % size)

# and so is the family
others = [f for f in family_param.getOptions() if f != family and available(f)]
if others:
    other = others[0]
    family_param.set(family_param.getOptions().index(other))
    wait_idle()
    check_font(size, other, "after choosing the font %r" % other)

# the rest of the interface keeps its font, down to the scroll bars and the menus of the two text areas
check(QtGui.QFontInfo(QtWidgets.QApplication.font()).pointSize() == interface_size, "the font of the application changed")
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
