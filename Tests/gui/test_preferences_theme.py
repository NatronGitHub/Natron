# Preferences > Appearance > Theme (#3270, https://github.com/NatronGitHub/Natron/issues/3270): Dark (the default),
# Light, System (the operating system's mode) and Custom (the colours of the Appearance pages).
# - A colour set from Python while the theme is Dark selects Custom. With Dark (or Light) chosen again, the colours of
#   the Appearance pages keep their values, disabled and unused, and Custom uses them again.
# - Choosing Light changes all the colours at once: the application is restyled once, as for the change of one colour,
#   not once per colour.
# - In the Light theme, the colours that the preferences don't give follow it: the tooltips and the fields of a
#   multiple selection get a white background (black in the Dark theme), which shows their dark text.
# - The icons of the toolbar on the left, drawn in light greys for the dark backgrounds, are dark greys in the Light
#   theme.
# - The labels of the links (the input names), made in the Dark theme, are dark in the Light theme.
# - Choosing Dark again gives exactly the stylesheet and the look of the Dark theme back.
# - Discard in the Preferences window gives back the theme and the colours of when it opened.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
qapp = QtWidgets.QApplication.instance()
settings = natron.getSettings()
DARK, LIGHT, CUSTOM = 0, 1, 3


class Events(QtCore.QObject):
    """Counts the events of one type that the object it filters gets."""

    def __init__(self, event_type):
        super(Events, self).__init__()
        self.event_type = event_type
        self.count = 0

    def eventFilter(self, obj, event):
        if event.type() == self.event_type:
            self.count += 1
        return False


def main_window():
    mains = [w for w in top_level_widgets() if w.isVisible() and w.metaObject().className() == "Natron::Gui"]
    check(len(mains) == 1, "main windows: %d" % len(mains))
    return mains[0]


def toolbar_image():
    """The icons of the buttons of the toolbar of the plug-ins (on the left of the main window), side by side."""
    bars = sorted(main.findChildren(QtWidgets.QToolBar), key=lambda b: len(b.findChildren(QtWidgets.QToolButton)))
    check(bars, "no toolbar in the main window")
    wait_idle()
    icons = [b.icon().pixmap(32, 32).toImage() for b in bars[-1].findChildren(QtWidgets.QToolButton)
             if not b.icon().isNull()]
    check(len(icons) > 5, "%d icons in the toolbar of the plug-ins" % len(icons))
    image = QtGui.QImage(32 * len(icons), 32, QtGui.QImage.Format_ARGB32)
    image.fill(0)
    painter = QtGui.QPainter(image)
    for i, icon in enumerate(icons):
        painter.drawImage(32 * i, 0, icon)
    painter.end()
    return image


def input_label_colors(text):
    """The colours of the labels of the links of the node graph that show text (the input names)."""
    graphs = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph"]
    check(graphs, "no node graph")
    return [QtGui.QColor(item.brush().color()) for item in graphs[0].scene().items()
            if isinstance(item, QtWidgets.QGraphicsSimpleTextItem) and item.text() == text]


def rule(selector):
    """The text of the first rule of the application stylesheet for selector."""
    sheet = qapp.styleSheet()
    start = sheet.find("\n" + selector + " {")
    check(start >= 0, "no %s rule in the stylesheet" % selector)
    return sheet[start:sheet.find("}", start)]


theme = settings.getParam("appearanceTheme")
check(theme is not None, "no appearanceTheme preference")
check(theme.getValue() == DARK, "the theme is %d, not Dark, with the default settings" % theme.getValue())
main = main_window()
# a link with a label (the name of its input, in the text colour): the labels of the links made before a theme change
# follow it
merge = None
if "net.sf.openfx.MergePlugin" in natron.getPluginIDs() and "net.sf.openfx.CheckerBoardPlugin" in natron.getPluginIDs():
    checker = app.createNode("net.sf.openfx.CheckerBoardPlugin")
    merge = app.createNode("net.sf.openfx.MergePlugin")
    merge.connectInput(0, checker)
else:
    print("the link label checks need openfx-misc (Merge, CheckerBoard)")
wait_idle()
dark_sheet = qapp.styleSheet()
check("background-color: black" in rule("QToolTip"), "the tooltips are not black in the Dark theme")
changes = Events(QtCore.QEvent.StyleChange)  # the restyles (Qt sends it when the stylesheet changes)
main.installEventFilter(changes)

# one colour changed and set back: the restyles of one change
sunken = settings.getParam("sunken")
saved = [sunken.getValue(i) for i in range(3)]
sunken.set(0.3, 0.31, 0.32, 1.)
wait_idle()
once = changes.count
check(once > 0, "a change of the Sunken colour didn't restyle the main window")
check(theme.getValue() == CUSTOM, "a colour set from Python: the theme is %d, not Custom" % theme.getValue())
check(sunken.getIsEnabled(0), "the Sunken colour is disabled with the Custom theme")
custom_sheet = qapp.styleSheet()
check(custom_sheet != dark_sheet, "the Sunken colour changed: still the stylesheet of the Dark theme")
# Dark: its own colours, the Sunken colour kept, disabled and unused
theme.setValue(DARK)
wait_idle()
check(qapp.styleSheet() == dark_sheet, "Dark chosen again: not the stylesheet of the Dark theme")
check(abs(sunken.getValue(0) - 0.3) < 1e-6, "choosing Dark changed the stored Sunken colour to %g" % sunken.getValue(0))
check(not sunken.getIsEnabled(0), "the Sunken colour is enabled with the Dark theme")
# Custom: the stored colours again
theme.setValue(CUSTOM)
wait_idle()
check(qapp.styleSheet() == custom_sheet, "Custom chosen again: not the stylesheet of the stored colours")
sunken.set(saved[0], saved[1], saved[2], 1.)
theme.setValue(DARK)
wait_idle()
check(qapp.styleSheet() == dark_sheet, "Dark chosen again: not the stylesheet of the Dark theme")
# the look of the Dark theme after a restyle (at startup, the main window looks different before Qt's own restyle)
dark_image = main.grab().toImage()
dark_toolbar = toolbar_image()

# Light: all the colours, restyled once
changes.count = 0
theme.setValue(LIGHT)
check(changes.count == 0, "restyled %d times before the event loop ran" % changes.count)
wait_idle()
check(changes.count == once, "choosing Light restyled the main window %d times, one colour %d times"
      % (changes.count, once))
check(theme.getValue() == LIGHT, "the theme is %d after choosing Light" % theme.getValue())
light_sheet = qapp.styleSheet()
check(light_sheet != dark_sheet, "the Light theme has the stylesheet of the Dark theme")
check("background-color: white" in rule("QToolTip"), "the tooltips are not white in the Light theme")
check("@" not in light_sheet.replace("@media", ""), "a placeholder is left in the stylesheet")
check(toolbar_image() != dark_toolbar, "the icons of the toolbar are those of the Dark theme in the Light theme")
text = QtGui.QColor(qapp.palette().color(QtGui.QPalette.WindowText))
window = QtGui.QColor(qapp.palette().color(QtGui.QPalette.Base))
check(text.lightness() < window.lightness(), "the Light theme's text (%s) is not darker than its background (%s)"
      % (text.name(), window.name()))
if merge is not None:
    labels = input_label_colors(merge.getInputLabel(0))
    check(labels, "no label on the link of %s" % merge.getInputLabel(0))
    check(all(c.lightness() < window.lightness() for c in labels),
          "a link label made in the Dark theme is %s in the Light theme, on %s"
          % ([c.name() for c in labels], window.name()))

# Dark again: restyled once, the same stylesheet and look as before
changes.count = 0
theme.setValue(DARK)
wait_idle()
check(changes.count == once, "choosing Dark restyled the main window %d times, one colour %d times"
      % (changes.count, once))
check(qapp.styleSheet() == dark_sheet, "choosing Dark again doesn't give the stylesheet of the Dark theme")
wait_idle()
check(toolbar_image() == dark_toolbar, "the toolbar looks different after choosing Light and Dark again")
image = main.grab().toImage()
check(image.size() == dark_image.size() and image == dark_image,
      "the main window looks different after choosing Light and Dark again")
main.removeEventFilter(changes)

# Discard in the Preferences window: Custom chosen and a colour changed while it is open give back the Dark theme and
# the colour (the theme is set back last: a colour set back while the theme is Dark would select Custom again)
open_preferences()
theme.setValue(CUSTOM)
sunken.set(0.2, 0.21, 0.22, 1.)
wait_idle()
check(theme.getValue() == CUSTOM, "the theme is %d, not Custom, in the open Preferences" % theme.getValue())
preferences_button("Discard").click()
wait_idle()
check(preferences_window() is None, "Discard did not close the Preferences window")
check(theme.getValue() == DARK, "Discard gave the theme %d, not Dark" % theme.getValue())
check(all(abs(sunken.getValue(i) - saved[i]) < 1e-6 for i in range(3)),
      "Discard gave the Sunken colour %r, not %r" % ([sunken.getValue(i) for i in range(3)], saved))
check(not sunken.getIsEnabled(0), "the Sunken colour is enabled with the Dark theme after Discard")
check(qapp.styleSheet() == dark_sheet, "Discard didn't give the stylesheet of the Dark theme back")
