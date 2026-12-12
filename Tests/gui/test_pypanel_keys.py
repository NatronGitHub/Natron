# Python panels: a key that a Python panel's parameters don't take (Right, the next frame) reaches the main window, from
# a docked panel and from a floating one, as from the other panels, and so does the release of a modifier; Escape in a
# Python panel's parameter doesn't hide the panel's parameters (it closes a node's settings panel, not a Python panel).
import NatronGui
import NatronGuiTest
from natrontest import *
from natronpanes import split  # not *: its click(w) would hide natrontest's click()

QtCore, QtGui, QtWidgets = qt_modules()
require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
viewer = viewer_node(app)
viewer.connectInput(0, gen)
app.getProjectParam("frameRange").set(1, 50)
app.getProjectParam("lockRange").set(True)
wait_idle(60.0)
app.timelineSetTime(10)
wait_idle()

panel = NatronGui.PyPanel("fr.natron.test.keysPanel", "Keys panel", True, app)
param = panel.createDoubleParam("keysValue", "Value")
panel.refreshUserParamsGUI()
home = split([w.objectName() for w in pane_widgets()][0])  # a pane of its own, floated alone below
check(app.getTabWidget(home).appendTab(panel), "appendTab failed")
wait_idle()
pw = panel  # the PyPanel is its widget
pw.setObjectName("keysPyPanel")
app.getTabWidget(home).setCurrentIndex(app.getTabWidget(home).count() - 1)
wait_idle()


def right_in_panel(where):
    t0 = app.timelineGetTime()
    NatronGuiTest.sendKey("keysPyPanel", "Right")
    wait_idle()
    t1 = app.timelineGetTime()
    check(t1 == t0 + 1, "Right in the %s Python panel: the frame went from %r to %r" % (where, t0, t1))


right_in_panel("docked")
panes = [w.objectName() for w in pane_widgets() if w.isAncestorOf(pw)]
check(len(panes) == 1, "the panes that hold the Python panel: %r" % panes)
app.getTabWidget(panes[0]).floatPane()
wait_idle()
check(pw.window().metaObject().className() == "Natron::FloatingWidget",
      "the Python panel's window: %s" % pw.window().metaObject().className())
right_in_panel("floating")


class KeyReleases(QtCore.QObject):
    """An event filter that records the keys of the key releases that reach the object it filters."""

    def __init__(self):
        QtCore.QObject.__init__(self)
        self.keys = []

    def eventFilter(self, obj, event):
        if event.type() == QtCore.QEvent.KeyRelease:
            self.keys.append(event.key())
        return False


# the release of a modifier in the floating panel reaches the main window too, which passes it to the viewers' overlays
# (from a docked panel it goes up through the parent widgets; a floating window stops there)
main_windows = [w for w in all_widgets() if w.metaObject().className() == "Natron::Gui"]
check(len(main_windows) == 1, "main windows: %r" % main_windows)
releases = KeyReleases()
main_windows[0].installEventFilter(releases)
NatronGuiTest.keyEvent("keysPyPanel", "press", "Shift")
NatronGuiTest.keyEvent("keysPyPanel", "release", "Shift")
wait_idle()
main_windows[0].removeEventFilter(releases)
check(QtCore.Qt.Key_Shift in releases.keys,
      "the release of Shift in the floating Python panel did not reach the main window: %r" % releases.keys)

# Escape in the panel's parameter: the parameters stay shown (it closes a node's settings panel, not a Python panel)
fields = [w for w in all_widgets() if w.inherits("Natron::SpinBox") and w.isVisible() and pw.isAncestorOf(w)]
check(len(fields) == 1, "the fields of the Python panel: %r" % fields)
fields[0].setObjectName("keysPyField")
click("keysPyField", fields[0].width() / 2.0, fields[0].height() / 2.0)
NatronGuiTest.sendKey("keysPyField", "Escape")
wait_idle()
check(alive(fields[0]) and fields[0].isVisible(), "Escape in the Python panel's parameter hid its parameters")
click("keysPyField", fields[0].width() / 2.0, fields[0].height() / 2.0)
NatronGuiTest.sendKey("keysPyField", "Ctrl+A,4,Return")
wait_idle()
check_close(param.get(), 4.0, 1e-9, "the Python panel's parameter after Escape")
# Escape in a parameter of a node's settings panel still closes that panel
group = app.createNode("fr.inria.built-in.Group")
group.createDoubleParam("keysNodeValue", "Value")
group.refreshUserParamsGUI()
open_settings_panel(group)
click_page(group, "User")
node_fields = param_widgets("keysNodeValue", "SpinBox")
check(len(node_fields) == 1, "the field of the node's parameter: %r" % node_fields)
node_fields[0].setObjectName("keysNodeField")
click("keysNodeField", node_fields[0].width() / 2.0, node_fields[0].height() / 2.0)
NatronGuiTest.sendKey("keysNodeField", "Escape")
wait_idle()
check(not (alive(node_fields[0]) and node_fields[0].isVisible()), "Escape in a node's settings panel left it open")
