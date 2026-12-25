# A page that is made secret (a plug-in's kOfxParamPropSecret, Python's PageParam.setVisible(False)) has no tab in the
# settings panel, and gets it back when it is visible again; a secret page that was the current one leaves the first
# tab current; a page that is already secret when the panel is built gets no tab either. The tab used to stay: only
# the page's contents were hidden, and a rebuild of the tabs, or the first build of the panel, added it back.
# net.natron.test.PageSecret (Tests/OfxTestPlugin/NatronTestPluginPageSecret.cpp) makes its "extraPage" secret while
# its "hideExtra" checkbox is checked. In a PyPlug that was not edited, whose panels are read-only, a page that was
# secret when the panel was built, and so had no tab, is read-only too once it is visible
# (Tests/data/pyplugs/NatronTestPageSecret.py); the pages stay read-only when they are rebuilt, and become editable
# when the PyPlug is unlocked.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

PAGE_SECRET = "net.natron.test.PageSecret"
require_plugin(PAGE_SECRET)


def tabs(effect):
    """The labels of the visible tabs of the panel of effect, and the label of its current tab."""
    controls = effect.getParam("controlsPage").getLabel()
    widgets = [w for w in settings_panel(effect).findChildren(QtWidgets.QTabWidget)
               if controls in [w.tabText(i) for i in range(w.count())]]
    check(len(widgets) == 1, "%d tab widgets with the tab %r" % (len(widgets), controls))
    w = widgets[0]
    visible = [w.tabText(i) for i in range(w.count()) if w.isTabVisible(i)]
    return visible, w.tabText(w.currentIndex())


def page_enabled(effect, label):
    """Whether the page of the panel of effect whose tab is named label is enabled."""
    widgets = [w for w in settings_panel(effect).findChildren(QtWidgets.QTabWidget)
               if label in [w.tabText(i) for i in range(w.count())]]
    check(len(widgets) == 1, "%d tab widgets with the tab %r" % (len(widgets), label))
    labels = [widgets[0].tabText(i) for i in range(widgets[0].count())]
    return widgets[0].widget(labels.index(label)).isEnabled()


def expect(effect, label, shown, state):
    """Checks that the panel of effect shows the tab named label (shown) or not, and that its current tab is visible.

    Returns:
        The label of the current tab.
    """
    wait_idle()
    visible, current = tabs(effect)
    check((label in visible) == shown,
          "%s: the tab %r is %s (%r)" % (state, label, "shown" if label in visible else "hidden", visible))
    check(current in visible, "%s: the current tab %r is not visible (%r)" % (state, current, visible))
    return current


node = app.createNode(PAGE_SECRET)
check(node is not None, "createNode(%s) failed" % PAGE_SECRET)
hide = node.getParam("hideExtra")
extra = node.getParam("extraPage").getLabel()
controls = node.getParam("controlsPage").getLabel()

open_settings_panel(node)
expect(node, extra, True, "the page is visible")
hide.setValue(True)
expect(node, extra, False, "the plug-in made the page secret")
hide.setValue(False)
expect(node, extra, True, "the plug-in made the page visible again")

# the current page made secret: the first tab becomes the current one
click_page(node, extra)
hide.setValue(True)
current = expect(node, extra, False, "the plug-in made the current page secret")
check(current == controls, "the current tab is %r, not %r" % (current, controls))

# the tabs rebuilt (as after a change of the user parameters) while the page is secret
node.refreshUserParamsGUI()
expect(node, extra, False, "the page is secret, the tabs rebuilt")
hide.setValue(False)
expect(node, extra, True, "the page is visible, the tabs rebuilt")

# a page that is already secret when the panel is first built (the panel of a node is built when it is first shown)
other = app.createNode(PAGE_SECRET)
check(other is not None, "createNode(%s) failed" % PAGE_SECRET)
other.getParam("hideExtra").setValue(True)
open_settings_panel(other)
expect(other, extra, False, "the page was secret when the panel was built")
other.getParam("hideExtra").setValue(False)
expect(other, extra, True, "the page made visible after the panel was built")

# a user page, made secret from Python
page = node.createPageParam("userPage", "User page")
param = node.createDoubleParam("userAmount", "User amount")
page.addParam(param)
node.refreshUserParamsGUI()
user = page.getLabel()
open_settings_panel(node)
expect(node, user, True, "the user page is visible")
page.setVisible(False)
expect(node, user, False, "Python made the user page secret")
page.setVisible(True)
expect(node, user, True, "Python made the user page visible again")

# a node inside a PyPlug that was not edited: its pages are read-only, the one that had no tab when the panel was
# built included
PYPLUG = "fr.natron.test.PageSecret"
check(PYPLUG in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG)
gui = natron.getGuiInstance(0)


def open_inner(hidden, name="Inner"):
    """Creates the PyPlug and opens the panel of its node Inner, renamed name, with extraPage secret (hidden) or not.

    Returns:
        The PyPlug, Inner, and the node graph of the PyPlug.
    """
    group = app.createNode(PYPLUG)
    check(group is not None, "createNode(%s) failed" % PYPLUG)
    wait_idle()
    inner = app.getNode(group.getScriptName() + ".Inner")
    check(inner is not None, "no Inner node in %s" % group.getScriptName())
    if name != "Inner":
        check(inner.setScriptName(name), "cannot rename Inner to %s" % name)
    inner.getParam("hideExtra").setValue(hidden)
    wait_idle()
    # open the panel of Inner as the graph of the PyPlug does for its selected node (its "Open Node Panel" action)
    graphs = [w for w in all_widgets() if w.objectName() == group.getScriptName()
              and w.metaObject().className() == "Natron::NodeGraph"]
    check(len(graphs) == 1, "%d graphs of %s" % (len(graphs), group.getScriptName()))
    gui.clearSelection(group)
    gui.selectNode(inner, True)
    check(QtCore.QMetaObject.invokeMethod(graphs[0], "showSelectedNodeSettingsPanel"),
          "showSelectedNodeSettingsPanel() failed")
    wait_idle()
    for label in (controls, extra):
        if label != extra or not hidden:
            check(not page_enabled(inner, label),
                  "the page %r of a node in a PyPlug that was not edited can be edited" % label)
    return group, inner, graphs[0]


group, inner, graph = open_inner(True)
expect(inner, extra, False, "the page of the node in the PyPlug is secret")
inner.getParam("hideExtra").setValue(False)
expect(inner, extra, True, "the page of the node in the PyPlug made visible")
check(not page_enabled(inner, extra), "the page %r of a node in a PyPlug that was not edited can be edited" % extra)
# a rebuild of the pages (a user param added from Python) keeps them read-only, the new user page included
inner.createBooleanParam("lockedUser", "Locked User")
inner.refreshUserParamsGUI()
wait_idle()
user_page = inner.getParam("userNatron").getLabel()
for label in (controls, extra, user_page):
    check(not page_enabled(inner, label),
          "after a rebuild, the page %r of a node in a PyPlug that was not edited can be edited" % label)
# the unlock icon of the PyPlug's graph (at the top right of its viewport) makes the pages editable
viewport = graph.viewport()
for kind in (QtCore.QEvent.MouseButtonPress, QtCore.QEvent.MouseButtonRelease):
    pos = QtCore.QPointF(viewport.width() - 15, 15)
    event = QtGui.QMouseEvent(kind, pos, QtCore.QPointF(viewport.mapToGlobal(pos.toPoint())), QtCore.Qt.LeftButton,
                              QtCore.Qt.LeftButton if kind == QtCore.QEvent.MouseButtonPress else QtCore.Qt.NoButton,
                              QtCore.Qt.NoModifier)
    QtWidgets.QApplication.sendEvent(viewport, event)
wait_idle()
for label in (controls, extra, user_page):
    check(page_enabled(inner, label), "after the PyPlug was unlocked, the page %r cannot be edited" % label)

# the PyPlug's Convert to Group button makes the pages editable too (in a second PyPlug, whose Inner is renamed:
# settings_panel() finds a panel by the node's script name)
group, inner, graph = open_inner(False, "Inner2")
group.getParam("convertToGroup").trigger()
wait_idle()
for label in (controls, extra):
    check(page_enabled(inner, label), "after the PyPlug was converted to a group, the page %r cannot be edited" % label)
