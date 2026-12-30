# Showing a group showed what it should keep hidden, and a closed group never showed its tabs:
# - an open group inside a closed group showed its secret parameters when the outer group opened: opening a group
#   shows its children that are not secret (KnobGuiGroup::setCheckedInternal()), but an open group that is shown
#   showed all its children (KnobGuiGroup::_show()), the secret ones too;
# - a closed group that holds tabs showed them when the panel opened, and when its own group opened;
# - a tab was not a child of its group's GUI, so opening the group never showed the parameters of the tab, which
#   were hidden while the group was closed;
# - a group opened by a script while it was hidden (in a closed group) showed its children and its tabs;
# - a user parameter after a tab in a group crashed Natron, one after a group was put on the row of that group's first
#   child, and one after a second tab on the row of the parameter that followed the first tab;
# - the second tab of a group moved the tab bar of the group below the parameters after its first tab;
# - adding a tab to a group of an open panel failed an assertion when the panel was refreshed, and Effect.removeParam()
#   on a tab of a group failed one too, or left an empty tab; hiding a tab hid another one when an earlier tab was
#   hidden, and showing it again put it in the wrong place;
# - a tab with no parameters, in a group or in a page, made the next parameter of the page overlap a row above it.
# The test makes, in user parameters (on the User page), a closed group "outer" holding an open group "inner", which
# holds a visible "shown" and a secret "hidden", and a closed group "holder", which holds a tab "tab" with a visible
# "inUserTab", a visible "afterTab", a tab "tabThree" and a visible "afterTabThree"; then it opens outer, opens and
# closes holder, and opens holder and inner while outer is closed, as a script can.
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
tab_three = node.createGroupParam("tabThree", "Tab Three")
tab_three.setAsTab()
in_tab_three = node.createDoubleParam("inTabThree", "In Tab Three")
after_tab_three = node.createDoubleParam("afterTabThree", "After Tab Three")
holder.addParam(tab)
holder.addParam(after_tab)
holder.addParam(tab_three)
holder.addParam(after_tab_three)
tab_three.addParam(in_tab_three)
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
# after a second tab, which is in the same tab group as the first: below afterTab, not on its row
check(height(param_widgets("afterTab")[0]) < height(param_widgets("afterTabThree")[0]),
      "afterTabThree, after the tab tabThree, is not below afterTab: heights %d and %d"
      % (height(param_widgets("afterTabThree")[0]), height(param_widgets("afterTab")[0])))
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

# a tab added to a group of the open panel (the panel is refreshed, as the Manage User Parameters dialog does), then
# tabs hidden and shown again, and Effect.removeParam() on a tab, while an earlier tab is hidden
tab_two = node.createGroupParam("tabTwo", "Tab Two")
tab_two.setAsTab()
in_tab_two = node.createDoubleParam("inTabTwo", "In Tab Two")
holder.addParam(tab_two)
tab_two.addParam(in_tab_two)
node.refreshUserParamsGUI()
wait_idle()
click_page(node, "User")
TAB_LABELS = ("Tab", "Tab Three", "Tab Two")


def holder_tabs():
    """The labels of the shown tab bar of holder, and its tab widget."""
    bars = [w for w in find_widgets(lambda w: w.metaObject().className() == "QTabBar") if w.isVisible()
            and w.count() > 0 and all(w.tabText(i) in TAB_LABELS for i in range(w.count()))]
    check(len(bars) == 1, "%d shown tab bars of holder" % len(bars))
    return [bars[0].tabText(i) for i in range(bars[0].count())], bars[0].parentWidget()


def check_tabs(expected, params, what):
    """The tab bar of holder has the tabs expected, and the tab at each place holds the param of params there."""
    labels, tab_widget = holder_tabs()
    check(labels == expected, "%s: the tabs of holder are %r, expected %r" % (what, labels, expected))
    for i, name in enumerate(params):
        page = tab_widget.widget(i)
        widgets = [w for w in find_widgets(lambda w: w.property("paramName") == name)]
        inside = []
        for w in widgets:
            a = w
            while a is not None and a is not page:
                a = a.parentWidget()
            inside.append(a is page)
        check(widgets and all(inside), "%s: the tab %r does not hold %s" % (what, labels[i], name))


check_tabs(["Tab", "Tab Three", "Tab Two"], ["inUserTab", "inTabThree", "inTabTwo"], "a tab added")
tab.setVisible(False)
tab_three.setVisible(False)
wait_idle()
check_tabs(["Tab Two"], ["inTabTwo"], "tab then tabThree hidden")
tab_three.setVisible(True)
wait_idle()
check_tabs(["Tab Three", "Tab Two"], ["inTabThree", "inTabTwo"], "tabThree shown again")
# the middle tab: its index in the tab bar is not its index in the group
check(node.removeParam(tab_three), "removeParam(tabThree) failed")
wait_idle()
check_tabs(["Tab Two"], ["inTabTwo"], "tabThree removed, tab hidden")
tab.setVisible(True)
wait_idle()
check_tabs(["Tab", "Tab Two"], ["inUserTab", "inTabTwo"], "tab shown again")
check_no_traceback("adding, hiding and removing tabs")

# a tab bar took the current row of the page without moving it, so when the tabs had no params, the next param of
# the page was put on the row of the tab bar, or on the row of the param after the tab bar in its group
empty_holder = node.createGroupParam("emptyHolder", "Empty Holder")
empty_tab = node.createGroupParam("emptyTab", "Empty Tab")
empty_tab.setAsTab()
after_empty_tab = node.createDoubleParam("afterEmptyTab", "After Empty Tab")
after_empty_holder = node.createDoubleParam("afterEmptyHolder", "After Empty Holder")
empty_page_tab = node.createGroupParam("emptyPageTab", "Empty Page Tab")
empty_page_tab.setAsTab()
after_empty_page_tab = node.createDoubleParam("afterEmptyPageTab", "After Empty Page Tab")
empty_holder.addParam(empty_tab)
empty_holder.addParam(after_empty_tab)
empty_holder.setOpened(True)
node.refreshUserParamsGUI()
wait_idle()
click_page(node, "User")


def shown_bar(label):
    """The shown tab bar that has the tab label."""
    bars = [w for w in find_widgets(lambda w: w.metaObject().className() == "QTabBar") if w.isVisible()
            and label in [w.tabText(i) for i in range(w.count())]]
    check(len(bars) == 1, "%d shown tab bars have the tab %r" % (len(bars), label))
    return bars[0]


for name in ("afterEmptyTab", "afterEmptyHolder", "afterEmptyPageTab"):
    check(param_widgets(name) != [], "%s is not shown" % name)
check(height(shown_bar("Empty Tab")) < height(param_widgets("afterEmptyTab")[0]),
      "afterEmptyTab, after an empty tab, is not below its tab bar")
check(height(param_widgets("afterEmptyTab")[0]) < height(param_widgets("afterEmptyHolder")[0]),
      "afterEmptyHolder, after a group with an empty tab, is not below afterEmptyTab: heights %d and %d"
      % (height(param_widgets("afterEmptyHolder")[0]), height(param_widgets("afterEmptyTab")[0])))
check(height(shown_bar("Empty Page Tab")) < height(param_widgets("afterEmptyPageTab")[0]),
      "afterEmptyPageTab, after an empty tab of the page, is not below its tab bar: heights %d and %d"
      % (height(param_widgets("afterEmptyPageTab")[0]), height(shown_bar("Empty Page Tab"))))
check_no_traceback("empty tabs")
print("a group shown when its group opens keeps its secret parameters, or its tabs if it is closed, hidden")
