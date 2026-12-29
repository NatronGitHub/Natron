# Preferences (#3252, https://github.com/NatronGitHub/Natron/issues/3252): the colours of Preferences > Appearance
# apply as soon as they are changed, without restyling the application once per change.
# - The colour selector makes one change per mouse move: the changes made in one pass of the event loop restyle
#   every widget once, at the next pass, with the last colour. Restyling takes seconds with the Preferences
#   window open (thousands of widgets), so restyling for each change made a click take seconds.
# - A restyle restyles each widget a few times, not once more for each widget that contains it (as Qt's own
#   update of a changed application stylesheet does), and the windows look the same after it.
# - Changes that give the same stylesheet (a colour changed and set back) restyle nothing.
# - The colours read when the widgets paint (curve editor, timeline...) and those of the Script Editor change
#   no stylesheet colour: they restyle nothing either, and apply all the same (the timeline paints again, the
#   Script Editor highlights its text and its current line in the new colours).
# - The Expression colour (the background of a parameter driven by an expression) is one of the colours of the
#   application stylesheet: changing it gives the stylesheet its new value, as the other stylesheet colours do.
# - The tab bars keep their scroll arrows through the restyles (https://github.com/NatronGitHub/Natron/pull/3283): the
#   stylesheet gives tabbar-prefer-no-arrows as an integer. Qt reads the style hints of a stylesheet as integers and
#   leaves a word such as "false" undefined, so that a settings panel with more tabs than fit had scroll arrows or not
#   at random, after each restyle (one of the differences of the main window after a colour change and back).
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
qapp = QtWidgets.QApplication.instance()
settings = natron.getSettings()


def rgb(r, g, b):
    """The text of a colour in the application stylesheet (Gui::loadStyleSheet())."""
    return "rgb(%d,%d,%d)" % (r, g, b)


def sunken_shown(r, g, b):
    """Whether the Sunken colour (r, g, b) is the strong background of the application: its palette's Dark role,
    which the stylesheet uses (palette(dark))."""
    return qapp.palette().color(QtGui.QPalette.Dark) == QtGui.QColor(r, g, b)


def set_color(name, r, g, b):
    """Sets the colour preference name to the 8-bit colour (r, g, b)."""
    param = settings.getParam(name)
    check(param is not None, "no %s preference" % name)
    param.set(r / 255., g / 255., b / 255., 1.)


def values(name):
    """The red, green and blue values of the colour preference name."""
    param = settings.getParam(name)
    return [param.getValue(i) for i in range(3)]


def restore(name, rgb_values):
    """Sets the colour preference name back to rgb_values, as values(name) gave them."""
    settings.getParam(name).set(rgb_values[0], rgb_values[1], rgb_values[2], 1.)


class Events(QtCore.QObject):
    """Counts the events of one type that the object it filters gets (every object's, for the application)."""

    def __init__(self, event_type):
        super(Events, self).__init__()
        self.event_type = event_type
        self.count = 0

    def eventFilter(self, obj, event):
        if event.type() == self.event_type:
            self.count += 1
        return False


def only_widget(class_name):
    """The widget of class Natron::class_name, of which there is one."""
    found = find_widgets(lambda w: w.metaObject().className() == "Natron::" + class_name)
    check(len(found) == 1, "%s widgets: %d" % (class_name, len(found)))
    return found[0]


def close_rgb(color, r, g, b):
    """Whether the QColor color is the 8-bit colour (r, g, b), within rounding."""
    return max(abs(color.red() - r), abs(color.green() - g), abs(color.blue() - b)) <= 1


expr = values("exprColor")
set_color("exprColor", 21, 43, 65)
wait_idle()
check(rgb(21, 43, 65) in qapp.styleSheet(), "the stylesheet doesn't have the new Expression colour")
restore("exprColor", expr)
wait_idle()
check(rgb(21, 43, 65) not in qapp.styleSheet(), "the stylesheet still has the changed Expression colour")

open_preferences()
show_preferences_page("Appearance")
window = preferences_window()
changes = Events(QtCore.QEvent.StyleChange)  # the restyles (Qt sends it when the stylesheet changes)
window.installEventFilter(changes)
sunken = values("sunken")


def widget_name(widget):
    """The class of widget and its object name, if it has one."""
    return " ".join(n for n in (widget.metaObject().className(), widget.objectName()) if n)


def check_tab_bar_arrows(when):
    """Every tab bar scrolls its tabs with arrows when they don't fit (none sets usesScrollButtons itself)."""
    for bar in find_widgets(lambda w: isinstance(w, QtWidgets.QTabBar)):
        parent = bar.parentWidget()
        check(bar.usesScrollButtons(), "%s: the tab bar %s (in %s) has no scroll arrows"
              % (when, widget_name(bar), widget_name(parent) if parent else "no parent"))


def window_images():
    """The images of the Preferences window and of the main window."""
    wait_idle()
    mains = [w for w in top_level_widgets() if w.isVisible() and w.metaObject().className() == "Natron::Gui"]
    check(len(mains) == 1, "main windows: %d" % len(mains))
    return [w.grab().toImage() for w in (window, mains[0])]


# a restyle removes the stylesheet and sets the new one: after a change of a colour and back, the Preferences window
# looks as it did when first styled (when it opened), and the main window as it did before (not as at startup:
# its image changes between startup and here with Qt's own restyle too)
first = window_images()
check_tab_bar_arrows("before a colour change")
set_color("sunken", 30, 31, 32)
wait_idle()
check_tab_bar_arrows("after a colour change")
restore("sunken", sunken)
for name, before, after in zip(("Preferences", "main"), first, window_images()):
    check(before.size() == after.size(), "the %s window is %s, was %s" % (name, after.size(), before.size()))
    check(before == after, "the %s window looks different after a colour change and back" % name)
check_tab_bar_arrows("after a colour change and back")

# one change: the window is restyled, and the stylesheet has the colour
changes.count = 0
set_color("sunken", 30, 31, 32)
wait_idle()
once = changes.count
check(once > 0, "a change of the Sunken colour didn't restyle the Preferences window")
check(sunken_shown(30, 31, 32), "the application palette doesn't have the new Sunken colour")

# a restyle restyles each widget a few times, not once more for each widget that contains it: Qt's update of a
# changed application stylesheet did, and the widgets of the Preferences window are nested up to 20 deep, which
# gave about 6 restyles per widget (36000 for 6000 widgets) and seconds per change. Removing the stylesheet and
# setting the new one restyles most widgets twice, and those in a widget with a stylesheet of its own a few times
# more: about 2.5 per widget on average.
all_changes = Events(QtCore.QEvent.StyleChange)
qapp.installEventFilter(all_changes)
start = time.monotonic()
set_color("sunken", 33, 34, 35)
wait_idle()
seconds = time.monotonic() - start
qapp.removeEventFilter(all_changes)
widgets = len(all_widgets())
print("one restyle: %d widgets, %d restyles of a widget, %.2f s" % (widgets, all_changes.count, seconds))
check(all_changes.count <= 3 * widgets, "one restyle restyled %d widgets %d times" % (widgets, all_changes.count))

# 20 changes in one pass of the event loop, as a drag in the colour selector queues them: restyled once, after
changes.count = 0
for i in range(20):
    set_color("sunken", 40 + i, 41, 42)
check(changes.count == 0, "restyled %d times during the changes, before the event loop ran" % changes.count)
wait_idle()
check(changes.count == once, "20 changes restyled the window %d times, one change %d times" % (changes.count, once))
check(sunken_shown(59, 41, 42), "the application palette doesn't have the last Sunken colour")

# changed and set back in one pass: the same stylesheet, nothing restyled
changes.count = 0
set_color("sunken", 1, 2, 3)
set_color("sunken", 59, 41, 42)
wait_idle()
check(changes.count == 0, "the same stylesheet restyled the window %d times" % changes.count)

# the colours read when painting and those of the Script Editor: nothing restyled, the stylesheet is the same
sheet = qapp.styleSheet()
for name in ("curveEditorBG", "timelineBG", "keywordColor"):
    before = values(name)
    changes.count = 0
    set_color(name, 5, 6, 7)
    wait_idle()
    check(changes.count == 0, "a change of %s restyled the window %d times" % (name, changes.count))
    check(qapp.styleSheet() == sheet, "a change of %s changed the stylesheet" % name)
    restore(name, before)
    wait_idle()


# and they apply: the timeline paints again with its new background colour (without the Preferences window, which
# is restyled for a stylesheet colour, nothing else would repaint it)...
timeline = only_widget("TimeLineGui")
paints = Events(QtCore.QEvent.Paint)
timeline.installEventFilter(paints)
wait_idle()
paints.count = 0
wait_idle()
idle = paints.count
before = values("timelineBG")
set_color("timelineBG", 5, 6, 7)
wait_idle()
check(paints.count > idle, "the timeline painted %d times after a change of its colour, %d times idle"
      % (paints.count, idle))
timeline.removeEventFilter(paints)
restore("timelineBG", before)
wait_idle()

# ... and the Script Editor highlights the keywords in their new colour
editor = only_widget("InputScriptTextEdit")
editor.setPlainText("def f():\n    pass\n")


def keyword_color():
    """The colour of the first word of the Script Editor input, a keyword."""
    block = editor.document().firstBlock()
    ranges = block.layout().formats() if hasattr(block.layout(), "formats") else block.layout().additionalFormats()
    found = [f.format.foreground().color() for f in ranges if f.start == 0 and f.length >= 3]
    check(len(found) == 1, "formats of the keyword: %d" % len(found))
    return found[0]


before = values("keywordColor")
set_color("keywordColor", 5, 6, 7)
wait_idle()
color = keyword_color()
check(close_rgb(color, 5, 6, 7), "the keyword is in %s after a change of the keyword colour" % color.name())
restore("keywordColor", before)
wait_idle()
check(not close_rgb(keyword_color(), 5, 6, 7), "the keyword is still in the changed colour")

# the current line of the Script Editor input is in the Current Line Color (it was always grey, rgb(100,100,100))


def current_line_color():
    """The background of the current line of the Script Editor input."""
    selections = editor.extraSelections()
    check(len(selections) == 1, "extra selections of the Script Editor input: %d" % len(selections))
    return selections[0].format.background().color()


before = values("currentLineColor")
set_color("currentLineColor", 5, 6, 7)
wait_idle()
color = current_line_color()
check(close_rgb(color, 5, 6, 7), "the current line is in %s after a change of its colour" % color.name())
restore("currentLineColor", before)
wait_idle()
color = current_line_color()
check(close_rgb(color, *[int(round(v * 255)) for v in before]),
      "the current line is in %s after its colour was set back" % color.name())

window.removeEventFilter(changes)
restore("sunken", sunken)
preferences_button("Discard").click()
wait_idle()
