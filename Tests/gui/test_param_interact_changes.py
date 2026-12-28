# A plug-in may set parameters in the actions of a parameter interact ("Setting Parameters", ofxParameter.rst), as in
# those of its overlay interact (Tests/OfxInstanceChangedLock_Test.cpp, OverlayActions). What it sets there is
# evaluated once the action has returned: the clip preferences are not refreshed inside the action, where a plug-in
# that sets a clip preferences parameter under a lock that its clip preferences action takes would deadlock (#2479).
# The parameter interact of "trigger" of net.natron.test.InstanceChangedLock
# (Tests/OfxTestPlugin/NatronTestPluginInstanceChangedLock.cpp) sets "layer", a clip preferences parameter, under its
# "lock" in pen down, motion and up, key down, repeat and up, and focus gained and lost, and counts the clip preferences
# actions run while it holds it.
from natrontest import *

LOCK = "net.natron.test.InstanceChangedLock"
require_plugin(LOCK)

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode(LOCK)
check(node is not None, "createNode(%s) failed" % LOCK)
open_settings_panel(node)
wait_idle()

widgets = param_widgets("trigger", "QOpenGLWidget")
check(len(widgets) == 1, "%d interact widgets for trigger, not 1" % len(widgets))
interact = widgets[0]
pos = QtCore.QPointF(5, 5)
left = QtCore.Qt.LeftButton
none = QtCore.Qt.NoModifier
events = (
    ("pen down", QtGui.QMouseEvent(QtCore.QEvent.MouseButtonPress, pos, left, left, none)),
    ("pen motion", QtGui.QMouseEvent(QtCore.QEvent.MouseMove, pos, QtCore.Qt.NoButton, left, none)),
    ("pen up", QtGui.QMouseEvent(QtCore.QEvent.MouseButtonRelease, pos, left, QtCore.Qt.NoButton, none)),
    ("key down", QtGui.QKeyEvent(QtCore.QEvent.KeyPress, QtCore.Qt.Key_A, none, "a")),
    ("key repeat", QtGui.QKeyEvent(QtCore.QEvent.KeyPress, QtCore.Qt.Key_A, none, "a", True)),
    ("key up", QtGui.QKeyEvent(QtCore.QEvent.KeyRelease, QtCore.Qt.Key_A, none, "a")),
    ("focus gained", QtGui.QFocusEvent(QtCore.QEvent.FocusIn, QtCore.Qt.OtherFocusReason)),
    ("focus lost", QtGui.QFocusEvent(QtCore.QEvent.FocusOut, QtCore.Qt.OtherFocusReason)),
)
layer = node.getParam("layer")
failures = []
for what, event in events:
    set_test_plugin_counter("InstanceChangedLock.interactActions", 0)
    set_test_plugin_counter("InstanceChangedLock.clipPreferences", 0)
    set_test_plugin_counter("InstanceChangedLock.clipPreferencesUnderLock", 0)
    before = layer.getValue()
    QtWidgets.QApplication.sendEvent(interact, event)
    wait_idle()
    check(test_plugin_counter("InstanceChangedLock.interactActions") == 1,
          "%s: the interact action was not called" % what)
    check(layer.getValue() == before + 1, "%s: layer is %d, not %d" % (what, layer.getValue(), before + 1))
    check(test_plugin_counter("InstanceChangedLock.clipPreferences") > 0,
          "%s: the clip preferences were not refreshed after layer changed" % what)
    under_lock = test_plugin_counter("InstanceChangedLock.clipPreferencesUnderLock")
    if under_lock != 0:
        failures.append("%s (%d)" % (what, under_lock))
check(not failures, "the clip preferences were refreshed inside the interact action, under the plug-in's lock: %s"
      % ", ".join(failures))
