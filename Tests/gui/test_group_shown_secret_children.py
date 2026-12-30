# Showing a group showed what it should keep hidden, and a closed group never showed its tabs:
# - an open group inside a closed group showed its secret parameters when the outer group opened: opening a group
#   shows its children that are not secret (KnobGuiGroup::setCheckedInternal()), but an open group that is shown
#   showed all its children (KnobGuiGroup::_show()), the secret ones too;
# - a closed group that holds tabs showed them when the panel opened, and when its own group opened;
# - a tab was not a child of its group's GUI, so opening the group never showed the parameters of the tab, which
#   were hidden while the group was closed;
# - a group opened by a script while it was hidden (in a closed group) showed its children and its tabs;
# - a user parameter after a tab in a group crashed Natron, and one after a group was put on the row of that group's
#   first child;
# - Effect.removeParam() on a tab of a group failed an assertion, or left an empty tab.
# The test makes, in user parameters (on the User page), a closed group "outer" holding an open group "inner", which
# holds a visible "shown" and a secret "hidden", and a closed group "holder", which holds a tab "tab" with a visible
# "inUserTab", and then a visible "afterTab"; then it opens outer, opens and closes holder, and opens holder and inner
# while outer is closed, as a script can.
import NatronGuiTest
from natrontest import *

PLUGIN = "net.natron.test.ManyParams1000"
require_plugin(PLUGIN)

node = app.createNode(PLUGIN)
check(node is not None, "createNode(%s) failed" % PLUGIN)
outer = node.createGroupParam("outer", "Outer")
inner = node.createGroupParam("inner", "Inner")
outer.addParam(inner)
shown = node.createDoubleParam("shown", "Shown")
hidden = node.createDoubleParam("hidden", "Hidden")
inner.addParam(shown)
inner.addParam(hidden)
hidden.setVisible(False)
holder = node.createGroupParam("holder", "Holder")
tab = node.createGroupParam("tab", "Tab")
tab.setAsTab()
in_tab = node.createDoubleParam("inUserTab", "In User Tab")
after_tab = node.createDoubleParam("afterTab", "After Tab")
outer.addParam(holder)
holder.addParam(tab)
holder.addParam(after_tab)
tab.addParam(in_tab)
outer.setOpened(False)
inner.setOpened(True)
holder.setOpened(False)
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")


def tab_bars():
    """The shown bars of the tab "Tab" in the settings panel."""
    return [w for w in find_widgets(lambda w: w.metaObject().className() == "QTabBar") if w.isVisible()
            and "Tab" in [w.tabText(i) for i in range(w.count())]]


def tab_shown():
    """The tab "Tab" is shown in the settings panel."""
    return tab_bars() != []


def height(widget):
    """The height of widget in its window."""
    return widget.mapTo(widget.window(), qt_modules()[0].QPoint(0, 0)).y()


check(not tab_shown(), "the tab of the closed group holder is shown when the panel opens")
check(param_widgets("outer") != [], "the group outer is not shown")
check(param_widgets("shown") == [] and param_widgets("inner") == [] and param_widgets("inUserTab") == []
      and param_widgets("afterTab") == [], "the closed group outer shows its children")
outer.setOpened(True)
wait_idle()
check(param_widgets("shown") != [], "opening outer does not show shown, in the open group inner")
# a param after a group is put after the rows of that group, not on the row of its first child
check(height(param_widgets("shown")[0]) < height(param_widgets("holder")[0]),
      "holder, after the group inner, is not below shown, in inner: heights %d and %d"
      % (height(param_widgets("holder")[0]), height(param_widgets("shown")[0])))
check(param_widgets("hidden") == [], "opening outer shows the secret hidden, in the open group inner")
check(param_widgets("holder") != [], "opening outer does not show the group holder")
check(param_widgets("inUserTab") == [] and not tab_shown(), "opening outer shows the tabs of the closed group holder")
check(param_widgets("afterTab") == [], "opening outer shows afterTab, in the closed group holder")
holder.setOpened(True)
wait_idle()
check(param_widgets("inUserTab") != [] and tab_shown(), "opening holder does not show inUserTab, in its tab")
# a param after a tab in a group: its row is below the tab group
check(param_widgets("afterTab") != [], "opening holder does not show afterTab")
check(height(tab_bars()[0]) < height(param_widgets("afterTab")[0]), "afterTab is above the tab of holder")
holder.setOpened(False)
wait_idle()
check(param_widgets("inUserTab") == [] and not tab_shown() and param_widgets("afterTab") == [],
      "closing holder leaves its tab or afterTab shown")
outer.setOpened(False)
wait_idle()
inner.setVisible(False)
inner.setVisible(True)
outer.setOpened(True)
wait_idle()
check(param_widgets("hidden") == [], "opening outer again shows the secret hidden")
check(param_widgets("inUserTab") == [], "opening outer again shows the tabs of the closed group holder")

# a script opens groups inside the closed outer: their params and tabs stay hidden until outer opens
outer.setOpened(False)
wait_idle()
holder.setOpened(True)
inner.setOpened(False)
inner.setOpened(True)
wait_idle()
check(param_widgets("inUserTab") == [] and not tab_shown() and param_widgets("afterTab") == [],
      "opening holder inside the closed outer shows its tab or afterTab")
check(param_widgets("shown") == [], "opening inner inside the closed outer shows shown")
outer.setOpened(True)
wait_idle()
check(param_widgets("inUserTab") != [] and tab_shown() and param_widgets("afterTab") != [],
      "opening outer does not show the tab and afterTab of the open group holder")
check(param_widgets("shown") != [] and param_widgets("hidden") == [], "opening outer: shown %r, hidden %r"
      % (param_widgets("shown") != [], param_widgets("hidden") != []))

# Effect.removeParam() on a tab of a group removes it from the tab group of the group, and the panel goes on (the
# Engine resets the parent of the tab before it deletes its GUI: a failed assertion, or an empty tab left)
tab_two = node.createGroupParam("tabTwo", "Tab Two")
tab_two.setAsTab()
in_tab_two = node.createDoubleParam("inTabTwo", "In Tab Two")
holder.addParam(tab_two)
tab_two.addParam(in_tab_two)
node.refreshUserParamsGUI()
wait_idle()
click_page(node, "User")
check([b for b in tab_bars() if "Tab Two" in [b.tabText(i) for i in range(b.count())]] != [],
      "the tab tabTwo of holder is not shown")
check(node.removeParam(tab_two), "removeParam(tabTwo) failed")
wait_idle()
labels = [[b.tabText(i) for i in range(b.count())] for b in tab_bars()]
check(labels == [["Tab"]], "after removeParam(tabTwo), the tab bars of holder are %r" % labels)
check(param_widgets("inUserTab") != [], "after removeParam(tabTwo), inUserTab is not shown")
check_no_traceback("removing a tab")
print("a group shown when its group opens keeps its secret parameters, or its tabs if it is closed, hidden")
