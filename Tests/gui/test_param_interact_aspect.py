# The size of a parameter interact (ofxParam.h): kOfxParamPropInteractSizeAspect, "If set to anything other than 0.0,
# the custom interface for this parameter will be of a size with this aspect ratio (x size/y size)";
# kOfxParamPropInteractMinimumSize, "Any custom interface will not be less than this size"; and
# kOfxParamPropInteractPreferedSize, "A host should attempt to set a parameter's custom interface on a parameter to be
# this size if possible, otherwise it will be of kOfxParamPropInteractSizeAspect aspect but larger than
# kOfxParamPropInteractMinimumSize". The interact gets its preferred size when the settings panel has room for it;
# otherwise it keeps its aspect ratio (its height follows its width), never below its minimum size. An aspect of 0 keeps
# the minimum and the preferred sizes only. The parameters of net.natron.test.ParamInteractAspect
# (Tests/OfxTestPlugin/NatronTestPluginParamInteractAspect.cpp) have the minimum size 20.5x10.25, and:
# - "fits": aspect 4, preferred 120x30, which fits in the settings panel;
# - "wide": aspect 4, preferred 4000x1000, wider than the settings panel;
# - "square": the default aspect, 1, preferred 4000x1000;
# - "free": aspect 0, preferred 4000x100.
from natrontest import *

ASPECT = "net.natron.test.ParamInteractAspect"
require_plugin(ASPECT)

node = app.createNode(ASPECT)
check(node is not None, "createNode(%s) failed" % ASPECT)
open_settings_panel(node)
wait_idle()


def interact(name):
    widgets = param_widgets(name, "QOpenGLWidget")
    check(len(widgets) == 1, "%d interact widgets for %s" % (len(widgets), name))
    return widgets[0]


QtWidgets = qt_modules()[2]
sizes = {}
for name in ("fits", "wide", "square", "free"):
    w = interact(name)
    sizes[name] = (w.width(), w.height())
    m = w.minimumSizeHint()
    print("%s: %dx%d, minimum %dx%d, preferred %dx%d" % (name, w.width(), w.height(), m.width(), m.height(),
                                                       w.sizeHint().width(), w.sizeHint().height()))
    # 20.5x10.25, rounded up: never less than the minimum size. With an aspect ratio, the minimum height is that of
    # the size hint (a Fixed vertical policy), so that no layout squeezes the interact below its aspect ratio.
    check((m.width(), m.height()) == (21, 11), "%s: minimum size %dx%d, not 21x11" % (name, m.width(), m.height()))
    check(w.minimumWidth() == 21, "%s: minimum width %d, not 21" % (name, w.minimumWidth()))
    check(w.width() >= 21 and w.height() >= 11, "%s: %dx%d, below its minimum size" % ((name,) + sizes[name]))

# the size policy: never wider than the preferred size, and the height of the aspect ratio for the width, unless the
# aspect is 0. That height is the height of the size hint, for the width the widget has: a Qt height for width would
# squeeze the settings panel, whose tab widget ignores its width hint.
for name, aspect, preferred in (("fits", 4.0, (120, 30)), ("wide", 4.0, (4000, 1000)), ("square", 1.0, (4000, 1000))):
    w = interact(name)
    check(not w.hasHeightForWidth(), "%s: a Qt height for width" % name)
    if w.width() < preferred[0]:
        check(w.sizeHint().height() == w.heightForWidth(w.width()),
              "%s: size hint height %d, not the height %d for its width %d" % (name, w.sizeHint().height(), w.heightForWidth(w.width()), w.width()))
    check(w.sizePolicy().horizontalPolicy() == QtWidgets.QSizePolicy.Maximum,
          "%s: horizontal size policy %r, not Maximum" % (name, w.sizePolicy().horizontalPolicy()))
    check(w.heightForWidth(preferred[0]) == preferred[1],
          "%s: height %d for the preferred width %d, not %d" % (name, w.heightForWidth(preferred[0]), preferred[0], preferred[1]))
    check(w.heightForWidth(100) == round(100 / aspect),
          "%s: height %d for the width 100, not %d" % (name, w.heightForWidth(100), round(100 / aspect)))
    check(w.heightForWidth(21) == max(11, round(21 / aspect)),
          "%s: height %d for the minimum width, not %d" % (name, w.heightForWidth(21), max(11, round(21 / aspect))))
free = interact("free")
check(free.heightForWidth(100) == -1, "free: a height for width with an aspect of 0")
check(sizes["free"][1] == 100, "free: %dx%d, not of its preferred height 100" % sizes["free"])


def viewport_width(w):
    """The width of the viewport of the scroll area of the settings panels that w is in: the room it has."""
    p = w.parentWidget()
    while p is not None and not isinstance(p, QtWidgets.QScrollArea):
        p = p.parentWidget()
    check(p is not None, "the interact is in no scroll area")
    return p.viewport().width()


# in the settings panel: the aspect ratio, never wider than the room there is
room = viewport_width(interact("wide"))
for name, aspect in (("wide", 4.0), ("square", 1.0)):
    width, height = sizes[name]
    check(width <= room, "%s: %d wide, wider than the settings panel (%d)" % (name, width, room))
    check(abs(height - width / aspect) <= 1, "%s: %dx%d, not of aspect %g" % (name, width, height, aspect))
# the preferred size if there is room for it: "wide" is as wide as it can be
if sizes["wide"][0] >= 120:
    check(sizes["fits"] == (120, 30), "fits: %dx%d, not its preferred size 120x30" % sizes["fits"])
else:
    width, height = sizes["fits"]
    check(abs(height - max(11, width / 4.0)) <= 1, "fits: %dx%d, not of aspect 4" % sizes["fits"])

# The tab bar and the frame that the tab widget of the settings panel adds to its page: the panel has a fixed height,
# its size hint, so that height must be measured, not guessed.
panel = settings_panel(node)
# (a DockablePanelTabWidget, which has no metaobject of its own: the tab widget nearest to the interacts)
tabs = interact("fits").parentWidget()
while tabs is not None and not isinstance(tabs, QtWidgets.QTabWidget):
    tabs = tabs.parentWidget()
check(tabs is not None and panel.isAncestorOf(tabs), "no tab widget around the interacts in the settings panel")
stack = tabs.findChild(QtWidgets.QStackedWidget)
check(stack is not None, "no stacked widget in the tab widget")
print("tab bar and frame: %d px (%d - %d)" % (tabs.sizeHint().height() - stack.sizeHint().height(),
                                              tabs.sizeHint().height(), stack.sizeHint().height()))

QtCore = qt_modules()[0]


class ResizeCounter(QtCore.QObject):
    """Counts the resize events of the widgets it filters."""

    def __init__(self):
        QtCore.QObject.__init__(self)
        self.count = 0
        self.last = []

    def eventFilter(self, obj, event):
        if event.type() == QtCore.QEvent.Resize:
            self.count += 1
            self.last = (self.last + ["%s %dx%d" % (obj.objectName(), event.size().width(), event.size().height())])[-8:]
        return False


counter = ResizeCounter()
for name in ("fits", "wide", "square"):
    interact(name).installEventFilter(counter)

# In the properties bin, the settings panel has the height of its size hint: the page is not squeezed (shorter
# than its size hint, which cut the last rows when the tab bar height was guessed).
page = stack.currentWidget()
check(page.height() >= page.sizeHint().height(),
      "properties bin: the page is %d tall, less than its size hint %d" % (page.height(), page.sizeHint().height()))

# Floated, in a window narrower and then wider again: the interacts keep their aspect ratio for their new width, and
# the page is never shorter than its minimum size (the window fits the panel to its height).
check(QtCore.QMetaObject.invokeMethod(panel, "floatPanel"), "floatPanel() failed")
wait_idle()
floating = [w for w in top_level_widgets() if w.metaObject().className() == "Natron::FloatingWidget"
            and w.isVisible() and w.isAncestorOf(panel)]
check(len(floating) == 1, "%d floating windows with the settings panel" % len(floating))
window = floating[0]
area = window.findChild(QtWidgets.QScrollArea)
check(area is not None and area.widgetResizable(), "the floating window has no resizable scroll area")
bar = area.verticalScrollBar()
print("vertical scroll bar: %d px wide" % bar.sizeHint().width())


def page_height_ok(what, docked=False):
    """The page of the tab widget is not squeezed: in the properties bin, where a settings panel has the height of
    its size hint, not shorter than its size hint (the rows then lose their height); in a floating window, which
    fits the panel to the window and scrolls only below the panel's minimum size, not below its minimum size."""
    page = stack.currentWidget()
    print("%s: page %d (hint %d, min %d), stack %d (hint %d), tabs %d (hint %d, min %d), panel %d (hint %d, min %d), "
          "square %dx%d" % (what, page.height(), page.sizeHint().height(), page.minimumSizeHint().height(),
                            stack.height(), stack.sizeHint().height(), tabs.height(), tabs.sizeHint().height(),
                            tabs.minimumSizeHint().height(), panel.height(), panel.sizeHint().height(),
                            panel.minimumSizeHint().height(), interact("square").width(), interact("square").height()))
    least = page.sizeHint().height() if docked else page.minimumSizeHint().height()
    check(page.height() >= least, "%s: the page is %d tall, less than its %s %d"
          % (what, page.height(), "size hint" if docked else "minimum size", least))


def aspect_kept(what, slack=0):
    """The interacts have the height of their aspect ratio for their width, within 1 px, or within slack px of width
    (near the height where the scroll bar appears, the interacts keep the height they had with or without it)."""
    for name, aspect, preferred in (("fits", 4.0, (120, 30)), ("wide", 4.0, (4000, 1000)),
                                    ("square", 1.0, (4000, 1000))):
        w = interact(name)
        expected = w.heightForWidth(w.width()) if w.width() < preferred[0] else preferred[1]
        check(abs(w.height() - expected) <= 1 + slack / aspect,
              "%s: %s is %dx%d, not %d tall for its width" % (what, name, w.width(), w.height(), expected))


def settle(what):
    """Wait until the layout is stable: no interact is resized again once the GUI is idle."""
    wait_idle()
    counter.count = 0
    for _ in range(3):
        wait_idle()
    check(counter.count == 0, "%s: the interacts were resized %d more times when idle: the layout loops (%s)"
          % (what, counter.count, ", ".join(counter.last)))


for width in (window.width(), 200, 120, 600, window.width()):
    window.resize(width, window.height())
    what = "floating window %dx%d" % (window.width(), window.height())
    settle(what)
    page_height_ok(what)
    # near the height where the scroll bar appears (where scroll bars take room, as in the Fusion style), the
    # interacts may keep the height they had with or without it, as in the loop below
    near = abs(panel.minimumSizeHint().height() - area.viewport().height()) <= 2 * bar.sizeHint().width()
    aspect_kept(what, slack=bar.sizeHint().width() if near else 0)
    print("%s: square %dx%d, scroll bar %s" % (what, interact("square").width(), interact("square").height(),
                                               "shown" if bar.isVisible() else "hidden"))
if interact("wide").width() >= 120:
    check((interact("fits").width(), interact("fits").height()) == (120, 30),
          "fits: %dx%d after the resizes, not its preferred size 120x30"
          % (interact("fits").width(), interact("fits").height()))

# Near the height where the vertical scroll bar appears: where scroll bars take room, the bar makes the interacts
# narrower, so shorter, which may make the bar unneeded again. The layout must settle, with or without the bar.
window.resize(400, window.height())
settle("floating window 400 wide")
# the bar appears below the panel's minimum height, which follows the interacts' width
full = panel.minimumSizeHint().height() + (window.height() - area.viewport().height())
shown = 0
for height in range(full + 30, full - 31, -2):
    window.resize(400, height)
    what = "floating window %dx%d" % (window.width(), window.height())
    settle(what)
    page_height_ok(what)
    aspect_kept(what, slack=bar.sizeHint().width())
    shown += bar.isVisible()
    print("%s: square %dx%d, viewport %dx%d, scroll bar %s" % (what, interact("square").width(), interact("square").height(),
                                                               area.viewport().width(), area.viewport().height(),
                                                               "shown" if bar.isVisible() else "hidden"))
print("scroll bar shown at %d of the heights from %d down" % (shown, full + 30))
