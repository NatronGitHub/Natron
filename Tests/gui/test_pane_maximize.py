"""Maximizing and restoring a pane with the Space key (panes and windows of #2316).

Guards "Show Pane Full Screen" (Space in a pane): the pane takes the whole main window (the other docked
panes are hidden; the Properties pane stays when the pane has the Node Graph or the Curve Editor, for
the parameters of the selected nodes), and Space again shows all the panes. A floating pane is not
maximized, and maximizing does not hide it; Space in a floating pane does nothing (up to Natron 2.5, the
second Space in it showed the panes of a maximized pane). A maximized pane that floats or closes shows the
other panes again (up to Natron 2.5, they stayed hidden).
"""
from natronpanes import *

workshop = pane_of(NODE_GRAPH_LABEL)[0]
properties = pane_of(PROPERTIES_LABEL)[0]
others = [n for n in open_pane_names() if n not in (workshop, properties)]
check(others, "the default layout has only the panes %r" % open_pane_names())
third = others[0]  # the viewers' pane


def shown():
    return [n for n in open_pane_names() if pane_widget(n).isVisible()]


def space(name):
    NatronGuiTest.sendKey(name, "Space")
    wait_idle()


everything = open_pane_names()
check(shown() == everything, "hidden panes at the start: %r" % sorted(set(everything) - set(shown())))

# a pane without the Node Graph: alone
space(third)
check(shown() == [third], "after Space in %s, the panes shown are %r" % (third, shown()))
space(third)
check(shown() == everything, "after Space again in %s, the panes shown are %r" % (third, shown()))

# the Node Graph's pane: with the Properties pane
space(workshop)
check(shown() == sorted([workshop, properties]), "after Space in %s, the panes shown are %r" % (workshop, shown()))
space(workshop)
check(shown() == everything, "after Space again in %s, the panes shown are %r" % (workshop, shown()))

# a floating pane is never hidden, and is not maximized
floating = split(third)
app.getTabWidget(floating).floatPane()
wait_idle()
check(class_name(win(pane_widget(floating))) == "Natron::FloatingWidget", "the pane %s did not float" % floating)
everything = open_pane_names()
space(third)
check(shown() == sorted([third, floating]), "after Space in %s, with a floating pane, the panes shown are %r" % (third, shown()))
for i in range(2):  # Space in a floating pane did nothing the first time, then restored the main window's panes
    space(floating)
    check(shown() == sorted([third, floating]), "Space (%d) in the floating pane %s changed the panes shown: %r"
          % (i + 1, floating, shown()))
space(third)
check(shown() == everything, "after Space again in %s, the panes shown are %r" % (third, shown()))

# a maximized pane that floats, or closes, shows the panes that its maximize hid (they stayed hidden)
maximized = split(third)
everything = open_pane_names()
space(maximized)
check(third not in shown() and maximized in shown(), "after Space in %s, the panes shown are %r" % (maximized, shown()))
app.getTabWidget(maximized).floatPane()
wait_idle()
check(class_name(win(pane_widget(maximized))) == "Natron::FloatingWidget", "the pane %s did not float" % maximized)
check(shown() == everything, "after floating the maximized pane %s, the panes shown are %r" % (maximized, shown()))
space(maximized)
check(shown() == everything, "Space in the floated pane %s changed the panes shown: %r" % (maximized, shown()))

closed = split(third)
space(closed)
check(third not in shown() and closed in shown(), "after Space in %s, the panes shown are %r" % (closed, shown()))
click(header_buttons(closed)[2])  # its close button
process_deferred_deletes()
check(app.getTabWidget(closed) is None, "the pane %s is still open after its close button" % closed)
check(shown() == open_pane_names(), "after closing the maximized pane %s, the panes shown are %r, open %r"
      % (closed, shown(), open_pane_names()))
check_layout_consistent("maximizing and restoring panes")
print("Space maximizes a pane and restores the layout")
