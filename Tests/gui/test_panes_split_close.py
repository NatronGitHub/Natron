"""Splitting and closing panes from their menu and buttons (panes and windows of #2316).

Guards the pane menu and header buttons, as the user uses them: "Split vertical" and "Split horizontal"
add a pane next to the pane, side by side or one above the other, in a splitter; "<tab> here" moves a
tab into the pane; the close button and "Close pane" close it, its tabs go to the anchor pane, and the
closed pane is deleted. The last pane of the main window can't be closed: its close button and its
"Close pane" item are disabled.
"""
from natronpanes import *

main = main_window()
home = pane_of(NODE_GRAPH_LABEL)[0]
n_start = len(pane_widgets())


def check_split(name, new, orientation, what):
    """The panes name and new share a new splitter of that orientation, new after name."""
    a, b = pane_widget(name), pane_widget(new)
    splitter = parent(a)
    check(splitter is not None and splitter.inherits("QSplitter") and parent(b) is splitter,
          "after %s, the panes %s and %s are not in the same splitter" % (what, name, new))
    check(splitter.orientation() == orientation, "after %s, the splitter is %r, not %r" % (what, splitter.orientation(), orientation))
    check(splitter.indexOf(a) == 0 and splitter.indexOf(b) == 1, "after %s, the new pane %s is not after %s" % (what, new, name))
    check(b.isVisible() and b.width() > 0 and b.height() > 0, "after %s, the new pane %s is not shown" % (what, new))
    if orientation == QtCore.Qt.Horizontal:
        check(b.x() > a.x(), "after %s, the new pane %s is not right of %s" % (what, new, name))
    else:
        check(b.y() > a.y(), "after %s, the new pane %s is not below %s" % (what, new, name))


# "Split horizontal": side by side (a horizontal splitter); the Curve Editor goes into the new pane
right = split(home, vertical=False)
check_split(home, right, QtCore.Qt.Horizontal, "Split horizontal")
pane_menu(right, "Curve Editor here")
check(pane_of(CURVE_EDITOR_LABEL)[0] == right, "Curve Editor here did not move the %s into %s" % (CURVE_EDITOR_LABEL, right))
check(tab_labels(right) == [CURVE_EDITOR_LABEL], "the pane %s has the tabs %r" % (right, tab_labels(right)))


class ResizeRecorder(QtCore.QObject):
    """Records the sizes given to the widgets it filters (their resize events)."""

    def __init__(self):
        QtCore.QObject.__init__(self)
        self.sizes = []

    def eventFilter(self, obj, event):
        if event.type() == QtCore.QEvent.Resize:
            self.sizes.append((event.size().width(), event.size().height()))
        return False


# "Split vertical": one above the other (a vertical splitter). The two panes share the size of the split pane: its
# OpenGL view (the Curve Editor's) is never larger than the window, even while the new splitter is laid out. It got
# the size hint of the Curve Editor, 10000x10000, and on a Retina display a framebuffer larger than OpenGL allows:
# its drawing printed OpenGL errors (#2591).
curve_views = [w for w in all_widgets()
               if class_name(w) == "Natron::CurveWidget" and pane_widget(right).isAncestorOf(w)]
check(len(curve_views) == 1, "found %d Curve Editor views in the pane %s" % (len(curve_views), right))
resizes = keep(ResizeRecorder())
curve_views[0].installEventFilter(resizes)
below = split(right, vertical=True)
curve_views[0].removeEventFilter(resizes)
too_large = [s for s in resizes.sizes if s[0] > main.width() or s[1] > main.height()]
check(not too_large, "after Split vertical, the Curve Editor view got the sizes %r, larger than the %dx%d window"
      % (too_large, main.width(), main.height()))
check_split(right, below, QtCore.Qt.Vertical, "Split vertical")
pane_menu(below, "Dope Sheet Editor here")
check(pane_of(DOPE_SHEET_LABEL)[0] == below, "the %s is not in %s" % (DOPE_SHEET_LABEL, below))
check_layout_consistent("splitting twice")

# the close button: the pane is closed and deleted, its tab goes to the anchor pane, its sibling takes its place
anchor = [n for n in open_pane_names() if n not in (right, below)]
click(header_buttons(below)[2])
process_deferred_deletes()
check(app.getTabWidget(below) is None, "the pane %s is still open after its close button" % below)
check(pane_of(DOPE_SHEET_LABEL)[0] in anchor, "the %s did not go back to another pane" % DOPE_SHEET_LABEL)
check(pane_widget(right).isVisible(), "the pane %s is hidden after its neighbour was closed" % right)
check_layout_consistent("closing a pane with its close button")

# "Close pane" in the menu
pane_menu(right, "Close pane")
process_deferred_deletes()
check(app.getTabWidget(right) is None, "the pane %s is still open after Close pane" % right)
check(pane_of(CURVE_EDITOR_LABEL)[0] in anchor, "the %s did not go back to another pane" % CURVE_EDITOR_LABEL)
check(len(pane_widgets()) == n_start, "%d panes alive after closing the two new ones, %d at the start"
      % (len(pane_widgets()), n_start))
check_layout_consistent("closing a pane with its menu")

# close every pane but one: all the tabs end up in it, and it can't be closed
labels = sorted(l for n in open_pane_names() for l in tab_labels(n))
while len(open_pane_names()) > 1:
    name = [n for n in open_pane_names() if n != home][0]
    click(header_buttons(name)[2])
    process_deferred_deletes()
    check(app.getTabWidget(name) is None, "the pane %s is still open after its close button" % name)
last = open_pane_names()
check(last == [home], "the panes %r are left, not %s" % (last, home))
check(sorted(tab_labels(home)) == labels, "the last pane has the tabs %r, not %r" % (sorted(tab_labels(home)), labels))
close_button = header_buttons(home)[2]
check(not close_button.isEnabled(), "the close button of the last pane is enabled")
click(close_button)
check(open_pane_names() == [home], "clicking the disabled close button closed the last pane")


# its menu: "Close pane" is disabled (checked by a handler, which closes the menu)
close_items = []


def close_item_state(title, text, cls):
    menus = [w for w in top_level_widgets() if w.inherits("QMenu") and w.isVisible()]
    for menu in menus:
        close_items.extend(a.isEnabled() for a in menu.actions() if a.text() == "Close pane")
        menu.close()
    return None


NatronGuiTest.setDialogAnswers([close_item_state])
click(header_buttons(home)[0])
check(close_items == [False], "the Close pane item of the last pane: %r (enabled: True)" % close_items)
check(open_pane_names() == [home], "the menu of the last pane closed it")
check_layout_consistent("closing all panes but one")
print("split and closed panes, with the menu and the buttons")
