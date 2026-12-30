"""On a high-DPI screen, the small buttons and icons are scaled with the interface (#770).

Natron scales its widgets by the screen's logical DPI over 96 (TO_DPIX() and TO_DPIY(); getEdgeStyle()'s dpiScale),
as the toolbars do. The open-file and reload buttons of the File parameters, the open-file button of a Path parameter,
the colour swatch of a Color parameter (plain and in picking mode) and the icon of its colour selector, the buttons
of a rich-text String parameter, the fold box of a Group parameter, the node colour button of the panel header and the
Script Editor buttons kept their sizes of a 100 % screen, and looked tiny next to the scaled text and fields; some
icons were made at their 100 % size, which QIcon never enlarges.

QT_FONT_DPI=192 gives the screen the logical DPI of a 200 % Linux desktop (Xft.dpi: 192), the reporter's setup. On Qt 5
on X11 the scale is then 2. Elsewhere QT_FONT_DPI may be ignored, and Qt 6 turns a high logical DPI into its own
scaling (scale 1): the sizes checked are then those of a 100 % screen, which Qt scales.
"""
# NatronGuiTest: env QT_FONT_DPI=192
import sys

import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

# Gui/GuiDefines.h, on a 100 % screen
MEDIUM_BUTTON = 22  # NATRON_MEDIUM_BUTTON_SIZE
MEDIUM_ICON = 18  # NATRON_MEDIUM_BUTTON_ICON_SIZE
SMALL_ICON = 11  # NATRON_SMALL_BUTTON_ICON_SIZE
RICH_TEXT_BUTTON = 18  # the maximum size of the rich-text buttons (Gui/KnobGuiString.cpp)


def tool_tip_text(w):
    return QtGui.QTextDocumentFragment.fromHtml(w.toolTip()).toPlainText()


def button(param_name, tooltip_word):
    # Natron::Button has no Q_OBJECT: its metaObject() is the one of QPushButton
    buttons = [b for b in param_widgets(param_name, "QPushButton") if tooltip_word in tool_tip_text(b)]
    check(len(buttons) == 1, "%d %r buttons for %s" % (len(buttons), tooltip_word, param_name))
    return buttons[0]


def scaled(n):
    """TO_DPIX(n), TO_DPIY(n) of an int: truncated."""
    return QtCore.QSize(int(n * scale_x), int(n * scale_y))


def check_icon(b, what, icon):
    """The icon size of b is icon, and its icon fills it."""
    check(b.iconSize() == icon, "%s: icon size %s, not %s" % (what, b.iconSize(), icon))
    # QIcon never enlarges its pixmaps: a pixmap made at the size of a 100 % screen stays small in a large icon size
    actual = b.icon().actualSize(b.iconSize())
    check(actual == b.iconSize(), "%s: the icon is %s in an icon size of %s" % (what, actual, b.iconSize()))


def check_icon_button(b, what, size=MEDIUM_BUTTON, icon=MEDIUM_ICON):
    check(b.size() == scaled(size),
          "%s: %s, not %s (%d at 100 %%, scale %g)" % (what, b.size(), scaled(size), size, scale_x))
    check_icon(b, what, scaled(icon))


def check_swatch(swatch, what):
    pix = swatch.pixmap()
    check(pix is not None and not pix.isNull(), "%s: no pixmap" % what)
    check(pix.size() == swatch.size(), "%s: a pixmap of %s in a label of %s" % (what, pix.size(), swatch.size()))


def press(widget):
    """A click on widget (its mousePressEvent() toggles the picking mode of a colour swatch)."""
    pos = QtCore.QPointF(widget.width() / 2., widget.height() / 2.)
    for kind in (QtCore.QEvent.MouseButtonPress, QtCore.QEvent.MouseButtonRelease):
        event = QtGui.QMouseEvent(kind, pos, QtCore.Qt.LeftButton, QtCore.Qt.LeftButton, QtCore.Qt.NoModifier)
        QtWidgets.QApplication.sendEvent(widget, event)
    wait_idle()


g = app.createNode("fr.inria.built-in.Group")
check(g is not None, "createNode(Group) failed")
g.createFileParam("hidpiInputFile", "Input file")
g.createOutputFileParam("hidpiOutputFile", "Output file")
g.createPathParam("hidpiPath", "Path")
g.createColorParam("hidpiColor", "Color", False)
rich = g.createStringParam("hidpiRichText", "Rich text")
rich.setType(NatronEngine.StringParam.TypeEnum.eStringTypeRichTextMultiLine)
g.createGroupParam("hidpiGroup", "Group")
g.refreshUserParamsGUI()
open_settings_panel(g)
click_page(g, "User")
wait_idle()

scale_x = NatronGuiTest.getEdgeStyle(g.getScriptName(), -1)["dpiScale"]
# Natron's Y ratio: the rounded logical DPI over 96 (72 on macOS), as the X one
screen = QtGui.QGuiApplication.primaryScreen()
scale_y = int(screen.logicalDotsPerInchY() + 0.5) / (72. if sys.platform == "darwin" else 96.)
if QtCore.qVersion().startswith("5.") and sys.platform.startswith("linux"):
    check(scale_x == 2 and scale_y == 2, "QT_FONT_DPI=192 gave a scale of %g x %g, not 2" % (scale_x, scale_y))

check_icon_button(button("hidpiInputFile", "Reload"), "File parameter, Reload")
open_buttons = [b for b in param_widgets("hidpiInputFile", "QPushButton") if "Reload" not in tool_tip_text(b)]
check(len(open_buttons) == 1, "%d open-file buttons for the File parameter" % len(open_buttons))
check_icon_button(open_buttons[0], "File parameter, open file")
check_icon_button(button("hidpiOutputFile", "Rewrite"), "Output File parameter, Rewrite")
open_buttons = [b for b in param_widgets("hidpiOutputFile", "QPushButton") if "Rewrite" not in tool_tip_text(b)]
check(len(open_buttons) == 1, "%d open-file buttons for the Output File parameter" % len(open_buttons))
check_icon_button(open_buttons[0], "Output File parameter, open file")
check_icon_button(button("hidpiPath", "select a path"), "Path parameter, open file")

selectors = [b for b in param_widgets("hidpiColor", "QToolButton") if b.objectName() == "ColorSelectorButton"]
check(len(selectors) == 1, "%d colour selector buttons" % len(selectors))
check_icon_button(selectors[0], "Color parameter, colour selector")
swatches = param_widgets("hidpiColor", "ColorPickerLabel")
check(len(swatches) == 1, "%d colour swatches" % len(swatches))
check_swatch(swatches[0], "Color parameter, swatch")
press(swatches[0])
check_swatch(swatches[0], "Color parameter, swatch in picking mode")
press(swatches[0])

for word in ("Bold.", "Italic.", "Font color."):
    b = button("hidpiRichText", word)
    what = "rich-text String parameter, %s" % word
    check(b.maximumSize() == scaled(RICH_TEXT_BUTTON),
          "%s: maximum size %s, not %s" % (what, b.maximumSize(), scaled(RICH_TEXT_BUTTON)))
    check_icon(b, what, scaled(MEDIUM_ICON))

folds = param_widgets("hidpiGroup", "GroupBoxLabel")
check(len(folds) == 1, "%d fold boxes for the Group parameter" % len(folds))
check(folds[0].size() == scaled(MEDIUM_BUTTON),
      "Group parameter, fold box: %s, not %s" % (folds[0].size(), scaled(MEDIUM_BUTTON)))
fold_pix = folds[0].pixmap()
check(max(fold_pix.width(), fold_pix.height()) == int(SMALL_ICON * scale_x),
      "Group parameter, fold arrow: %dx%d, not %d" % (fold_pix.width(), fold_pix.height(), int(SMALL_ICON * scale_x)))

colours = find_widgets(lambda w: isinstance(w, QtWidgets.QPushButton)
                       and tool_tip_text(w).startswith("Node color in the nodegraph"))
check(len(colours) >= 1, "no node colour button in the panel headers")
for b in colours:
    check_icon_button(b, "panel header, node colour")

editors = find_widgets(lambda w: w.metaObject().className() == "Natron::ScriptEditor")
check(len(editors) == 1, "%d Script Editors" % len(editors))
script_buttons = [b for b in editors[0].findChildren(QtWidgets.QPushButton)
                  if tool_tip_text(b).startswith("Execute the current script")]
check(len(script_buttons) == 1, "%d Execute buttons in the Script Editor" % len(script_buttons))
check_icon_button(script_buttons[0], "Script Editor, Execute")
