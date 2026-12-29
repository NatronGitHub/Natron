# On a high-DPI screen, the buttons of the settings panels are scaled with the interface (TO_DPIX(), the screen's
# logical DPI over 96, getEdgeStyle()'s dpiScale), like the toolbars. The open-file and reload buttons of the File
# parameters, the open-file button of a Path parameter, the colour swatch of a Color parameter and the icon of its
# colour selector kept their sizes of a 100 % screen, and looked tiny next to the scaled text and fields (#770).
# QT_FONT_DPI=192 gives the screen the logical DPI of a 200 % desktop (Xft.dpi: 192 on Linux), and QT_SCALE_FACTOR=2
# adds Qt's own scaling, as a desktop that sets both does: the sizes below are in Qt's device-independent pixels, which
# Natron's scaling sets, whatever Qt's.
# NatronGuiTest: env QT_FONT_DPI=192
# NatronGuiTest: env QT_SCALE_FACTOR=2
import sys

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

MEDIUM_BUTTON = 22  # NATRON_MEDIUM_BUTTON_SIZE (Gui/GuiDefines.h), on a 100 % screen
MEDIUM_ICON = 18  # NATRON_MEDIUM_BUTTON_ICON_SIZE


def tool_tip_text(w):
    return QtGui.QTextDocumentFragment.fromHtml(w.toolTip()).toPlainText()


def button(param_name, tooltip_word):
    # Natron::Button has no Q_OBJECT: its metaObject() is the one of QPushButton
    buttons = [b for b in param_widgets(param_name, "QPushButton") if tooltip_word in tool_tip_text(b)]
    check(len(buttons) == 1, "%d %r buttons for %s" % (len(buttons), tooltip_word, param_name))
    return buttons[0]


def check_icon_button(b, what, scale):
    # TO_DPIX() of an int truncates
    size = int(MEDIUM_BUTTON * scale)
    icon = int(MEDIUM_ICON * scale)
    check(b.width() == size and b.height() == size,
          "%s: %dx%d, not %dx%d (%d at 100 %%, scale %g)" % (what, b.width(), b.height(), size, size, MEDIUM_BUTTON, scale))
    check(b.iconSize() == QtCore.QSize(icon, icon),
          "%s: icon size %dx%d, not %dx%d" % (what, b.iconSize().width(), b.iconSize().height(), icon, icon))
    # QIcon never enlarges its pixmaps: a pixmap made at the size of a 100 % screen stays small in a large button
    actual = b.icon().actualSize(b.iconSize())
    check(actual == b.iconSize(), "%s: the icon is %dx%d in an icon size of %dx%d"
          % (what, actual.width(), actual.height(), icon, icon))


g = app.createNode("fr.inria.built-in.Group")
check(g is not None, "createNode(Group) failed")
g.createFileParam("hidpiInputFile", "Input file")
g.createOutputFileParam("hidpiOutputFile", "Output file")
g.createPathParam("hidpiPath", "Path")
g.createColorParam("hidpiColor", "Color", False)
g.refreshUserParamsGUI()
open_settings_panel(g)
click_page(g, "User")
wait_idle()

scale = NatronGuiTest.getEdgeStyle(g.getScriptName(), -1)["dpiScale"]
qt5 = QtCore.qVersion().startswith("5.")
if qt5 and sys.platform.startswith("linux"):
    # Qt 5 on X11 (xcb) gives the logical DPI of QT_FONT_DPI, whatever QT_SCALE_FACTOR
    check(scale == 2, "QT_FONT_DPI=192 gave a scale of %g, not 2" % scale)
# elsewhere QT_FONT_DPI may be ignored, and Qt 6 turns a high logical DPI into its own scaling (scale 1): the sizes
# are then those of a 100 % screen, which Qt scales

check_icon_button(button("hidpiInputFile", "Reload"), "File parameter, Reload", scale)
open_buttons = [b for b in param_widgets("hidpiInputFile", "QPushButton") if "Reload" not in tool_tip_text(b)]
check(len(open_buttons) == 1, "%d open-file buttons for the File parameter" % len(open_buttons))
check_icon_button(open_buttons[0], "File parameter, open file", scale)
check_icon_button(button("hidpiOutputFile", "Rewrite"), "Output File parameter, Rewrite", scale)
open_buttons = [b for b in param_widgets("hidpiOutputFile", "QPushButton") if "Rewrite" not in tool_tip_text(b)]
check(len(open_buttons) == 1, "%d open-file buttons for the Output File parameter" % len(open_buttons))
check_icon_button(open_buttons[0], "Output File parameter, open file", scale)
check_icon_button(button("hidpiPath", "select a path"), "Path parameter, open file", scale)

selectors = [b for b in param_widgets("hidpiColor", "QToolButton") if b.objectName() == "ColorSelectorButton"]
check(len(selectors) == 1, "%d colour selector buttons" % len(selectors))
check_icon_button(selectors[0], "Color parameter, colour selector", scale)
swatches = param_widgets("hidpiColor", "ColorPickerLabel")
check(len(swatches) == 1, "%d colour swatches" % len(swatches))
swatch = swatches[0]
pix = swatch.pixmap()
check(pix is not None and not pix.isNull(), "the colour swatch has no pixmap")
check(pix.size() == swatch.size(), "Color parameter: a swatch of %dx%d in a label of %dx%d"
      % (pix.width(), pix.height(), swatch.width(), swatch.height()))
