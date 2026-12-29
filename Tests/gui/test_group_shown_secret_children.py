# Showing a group showed what it should keep hidden, and a closed group never showed its tabs:
# - an open group inside a closed group showed its secret parameters when the outer group opened: opening a group
#   shows its children that are not secret (KnobGuiGroup::setCheckedInternal()), but an open group that is shown
#   showed all its children (KnobGuiGroup::_show()), the secret ones too;
# - a closed group that holds tabs showed them when the panel opened, and when its own group opened;
# - a tab was not a child of its group's GUI, so opening the group never showed the parameters of the tab, which
#   were hidden while the group was closed.
# The test makes, in user parameters (on the User page), a closed group "outer" holding an open group "inner", which
# holds a visible "shown" and a secret "hidden", and a closed group "holder", which holds a tab "tab" with a visible
# "inUserTab"; then it opens outer, and opens and closes holder.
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
outer.addParam(holder)
holder.addParam(tab)
tab.addParam(in_tab)
outer.setOpened(False)
inner.setOpened(True)
holder.setOpened(False)
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")


def tab_shown():
    """The tab "Tab" is shown in the settings panel."""
    return any(w.metaObject().className() == "QTabBar" and w.isVisible()
               and "Tab" in [w.tabText(i) for i in range(w.count())] for w in find_widgets(lambda w: True))


check(not tab_shown(), "the tab of the closed group holder is shown when the panel opens")
check(param_widgets("outer") != [], "the group outer is not shown")
check(param_widgets("shown") == [] and param_widgets("inner") == [] and param_widgets("inUserTab") == [],
      "the closed group outer shows its children")
outer.setOpened(True)
wait_idle()
check(param_widgets("shown") != [], "opening outer does not show shown, in the open group inner")
check(param_widgets("hidden") == [], "opening outer shows the secret hidden, in the open group inner")
check(param_widgets("holder") != [], "opening outer does not show the group holder")
check(param_widgets("inUserTab") == [] and not tab_shown(), "opening outer shows the tabs of the closed group holder")
holder.setOpened(True)
wait_idle()
check(param_widgets("inUserTab") != [] and tab_shown(), "opening holder does not show inUserTab, in its tab")
holder.setOpened(False)
wait_idle()
check(param_widgets("inUserTab") == [] and not tab_shown(), "closing holder leaves its tab shown")
outer.setOpened(False)
wait_idle()
inner.setVisible(False)
inner.setVisible(True)
outer.setOpened(True)
wait_idle()
check(param_widgets("hidden") == [], "opening outer again shows the secret hidden")
check(param_widgets("inUserTab") == [], "opening outer again shows the tabs of the closed group holder")
print("a group shown when its group opens keeps its secret parameters, or its tabs if it is closed, hidden")
