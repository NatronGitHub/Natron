# Inside Natron the keyboard focus follows the mouse, except while a text field has it. A parameter's field keeps it
# from the click that gives it the focus until its text is committed with Return, and again as soon as text is typed
# there: after Return, the mouse over the viewer gives the viewer the focus, and its OFX interacts get GainFocus, then
# the pen motions (the interact of net.natron.test.OverlayFocus counts them, see test_overlay_focus.py). Checked:
# - a field just clicked, also after its window was deactivated and activated again (with the real focus, by a dialog
#   shown and closed, and by another window activated and closed: #2851) or after its right-click menu was opened and
#   closed, and a field with typed text not committed, keep the focus when the mouse goes over the viewer: no
#   GainFocus, no pen motion; a field that only the mouse gave the focus to doesn't keep it after its right-click menu;
# - while its window is inactive, the wheel over the field clicked before doesn't change its value: the field doesn't
#   have the focus;
# - after Return, the mouse over the viewer gives it the focus: GainFocus, then pen motions, also after the window was
#   deactivated and activated again;
# - Return with the mouse already over the viewer gives the viewer the focus at once: GainFocus, then pen motions;
# - text typed again after a Return keeps the focus in the field;
# - Return in a field of a modal dialog (a file dialog) leaves the focus in the dialog: the main window behind it gets
#   no Enter, so the viewer under the mouse does not take the focus.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

FOCUS = "net.natron.test.OverlayFocus"
require_plugin(GENERATOR)
require_plugin(FOCUS)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
focus = app.createNode(FOCUS)
for i in range(focus.getMaxInputCount()):
    focus.disconnectInput(i)
check(focus.connectInput(0, gen), "could not connect the OverlayFocus node")
viewer.disconnectInput(0)
check(viewer.connectInput(0, focus), "could not connect the viewer")
holder = app.createNode("fr.inria.built-in.Group")
check(holder is not None, "createNode(Group) failed")
value = holder.createDoubleParam("tHold", "Hold")
holder.refreshUserParamsGUI()
open_settings_panel(holder)
click_page(holder, "User")  # the user parameters are on the User page
open_settings_panel(focus)
wait_idle(60.0)
fit_viewer()
cx, cy = rod_center(gen)
fields = param_widgets("tHold", "SpinBox")
check(len(fields) == 1, "the field of tHold: %r" % fields)
field = fields[0]
field.setObjectName("HoverFocusField")
FW, FH = field.width() / 2.0, field.height() / 2.0


def counter(name):
    return test_plugin_counter("OverlayFocus." + name)


def hover_viewer():
    """The mouse from the field to the viewer, as the user moves it."""
    NatronGuiTest.penEvent("HoverFocusField", "move", FW, FH, "none")
    wait_idle()
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy, "none")
    wait_idle()
    NatronGuiTest.penEvent("Viewer1", "move", cx + 10, cy, "none")
    wait_idle()


def close_when_active(title, text, class_name):
    """Closes a dialog once it is the active window (with the real focus, the window system activates it)."""
    dialog = QtWidgets.QApplication.activeModalWidget()
    check(dialog is not None, "no modal dialog (%s)" % class_name)
    check(wait_until(lambda: QtWidgets.QApplication.activeWindow() is dialog, 10.0),
          "the dialog is not the active window: %r is" % QtWidgets.QApplication.activeWindow())
    return "ok"


def window_round_trip(what):
    """The window deactivated and activated again, and the field gets the focus back: Cmd+Tab or Alt+Tab away and
    back with the synthetic focus (setWindowActive()), a dialog shown and closed with the real focus."""
    if synthetic_focus():
        NatronGuiTest.setWindowActive("HoverFocusField", False)
        wait_idle()
        NatronGuiTest.setWindowActive("HoverFocusField", True)
        wait_idle()
    else:
        main = field.window()
        NatronGuiTest.setDialogAnswers([close_when_active])
        natron.informationDialog("Hover focus", "Closed by the test once it is the active window.")
        NatronGuiTest.setDialogAnswers([])
        check(wait_until(lambda: main.isActiveWindow(), 10.0), "%s: the main window was not activated again" % what)
        wait_idle()
    check(NatronGuiTest.hasFocus("HoverFocusField"), "%s: the field did not get the focus back with its window" % what)


other_window = []


def deactivate_window(what):
    """The window deactivated, as by a switch to another application: setWindowActive() with the synthetic focus,
    another window activated with the real focus (the field gets the same focus out, Qt::ActiveWindowFocusReason)."""
    if synthetic_focus():
        NatronGuiTest.setWindowActive("HoverFocusField", False)
    else:
        other = QtWidgets.QWidget()
        other.setWindowTitle("Another window")
        other.resize(200, 100)
        other.show()
        other.raise_()
        other.activateWindow()
        other_window.append(other)
        check(wait_until(lambda: QtWidgets.QApplication.activeWindow() is other, 10.0),
              "%s: the other window is not the active window: %r is" % (what, QtWidgets.QApplication.activeWindow()))
    wait_idle()
    check(not NatronGuiTest.hasFocus("HoverFocusField"), "%s: the field kept the focus in an inactive window" % what)


def activate_window(what):
    """The window activated again after deactivate_window(): the field gets the focus back."""
    if synthetic_focus():
        NatronGuiTest.setWindowActive("HoverFocusField", True)
    else:
        main = field.window()
        other = other_window.pop()
        other.close()
        main.raise_()
        main.activateWindow()
        check(wait_until(lambda: main.isActiveWindow(), 10.0), "%s: the main window was not activated again" % what)
        other.deleteLater()
    wait_idle()
    check(NatronGuiTest.hasFocus("HoverFocusField"), "%s: the field did not get the focus back with its window" % what)


def right_click_menu_round_trip(what):
    """The field's right-click menu opened and closed. With the real focus, Qt sends the field the FocusOut and FocusIn
    of Qt::PopupFocusReason; with the synthetic one, the test sends them, in Qt's order."""
    synthetic = synthetic_focus()

    def send_focus(event_type):
        QtWidgets.QApplication.sendEvent(field, QtGui.QFocusEvent(event_type, QtCore.Qt.PopupFocusReason))

    def close_menu(title, text, class_name):
        popup = QtWidgets.QApplication.activePopupWidget()
        check(popup is not None, "%s: no popup is open" % what)
        if synthetic:
            send_focus(QtCore.QEvent.FocusOut)
        popup.close()
        if synthetic:
            send_focus(QtCore.QEvent.FocusIn)
        return None

    context_menu(field, close_menu)
    wait_idle()
    check(NatronGuiTest.hasFocus("HoverFocusField"), "%s: the field did not get the focus back" % what)


def check_hover(what, viewer_focused):
    gains, motions = counter("gain"), counter("motion")
    hover_viewer()
    gained, moved = counter("gain") - gains, counter("motion") - motions
    in_field = NatronGuiTest.hasFocus("HoverFocusField")
    print("%s, then the mouse over the viewer: %d GainFocus, %d pen motions, the field %s the focus"
          % (what, gained, moved, "has" if in_field else "doesn't have"))
    check(counter("error.actionWithoutFocus") == 0, "%s: pen or key actions without the focus" % what)
    if viewer_focused:
        check(gained == 1 and moved >= 1 and not in_field,
              "%s: the viewer should get the focus from the mouse (GainFocus, then pen motions)" % what)
    else:
        check(gained == 0 and moved == 0 and in_field, "%s: the field should keep the focus" % what)


# start with the focus in the node graph
x, y = node_center(gen)
click("NodeGraph", x - 1000, y - 1000)
for name in ("gain", "lose", "focused", "motion", "error.actionWithoutFocus"):
    set_test_plugin_counter("OverlayFocus." + name, 0)

click("HoverFocusField", FW, FH)
check(NatronGuiTest.hasFocus("HoverFocusField"), "the click did not give the field the focus")
check_hover("a click in the field", False)
# the window's focus out commits nothing (editingFinished() without Return): the field still keeps the focus
window_round_trip("a click in the field")
check_hover("a click in the field, window deactivated and activated again", False)
# the wheel over the field while its window is inactive: the field doesn't have the focus, so the wheel doesn't edit
# its value
click("HoverFocusField", FW, FH)
deactivate_window("a click in the field, another window activated")
NatronGuiTest.wheelEvent("HoverFocusField", FW, FH, 120)
wait_idle()
check(value.get() == 0.0, "the wheel over the field of an inactive window set the value %r" % value.get())
activate_window("a click in the field, another window activated")
check_hover("a click in the field, another window activated and closed", False)
right_click_menu_round_trip("a click in the field, then its right-click menu")
check_hover("a click in the field, then its right-click menu opened and closed", False)
# a field that only the mouse gave the focus to: its right-click (the press, then the menu) doesn't make it keep the
# focus, the viewer takes it when the mouse goes there
press_key(field, "Return")  # no edit; the mouse over the viewer gives it the focus
wait_idle()
hover_viewer()
NatronGuiTest.penEvent("HoverFocusField", "move", FW, FH, "none")
wait_idle()
check(NatronGuiTest.hasFocus("HoverFocusField"), "the mouse over the field did not give it the focus")
NatronGuiTest.penEvent("HoverFocusField", "press", FW, FH, "right")
NatronGuiTest.penEvent("HoverFocusField", "release", FW, FH, "right")
right_click_menu_round_trip("the field given the focus by the mouse, then its right-click menu")
check_hover("the field given the focus by the mouse, then its right-click menu opened and closed", True)
click("HoverFocusField", FW, FH)
field.selectAll()
type_text(field, "3")
check_hover("3 typed in the field, without Return", False)
check(value.get() == 0.0, "the value changed before Return: %r" % value.get())
NatronGuiTest.penEvent("HoverFocusField", "move", FW, FH, "none")  # Return with the mouse over the field
wait_idle()
press_key(field, "Return")
wait_idle()
check(value.get() == 3.0, "Return did not commit 3: %r" % value.get())
# the field gets the focus back with its window, its text still committed
window_round_trip("Return in the field")
check_hover("Return in the field", True)
check(value.get() == 3.0, "the value after the focus went: %r" % value.get())

# Return with the mouse already over the viewer: the viewer takes the focus at once (no Enter comes), GainFocus, then
# the pen motions inside the viewer
click("HoverFocusField", FW, FH)
field.selectAll()
type_text(field, "6")
check_hover("6 typed in the field, the mouse left over the viewer", False)
gains = counter("gain")
press_key(field, "Return")
wait_idle()
check(value.get() == 6.0, "Return did not commit 6: %r" % value.get())
in_field = NatronGuiTest.hasFocus("HoverFocusField")
print("Return with the mouse over the viewer: %d GainFocus, the field %s the focus"
      % (counter("gain") - gains, "has" if in_field else "doesn't have"))
check(counter("gain") == gains + 1 and not in_field,
      "Return with the mouse over the viewer: the viewer should get the focus (GainFocus)")
motions = counter("motion")
NatronGuiTest.penEvent("Viewer1", "move", cx + 20, cy, "none")
wait_idle()
check(counter("motion") > motions, "no pen motion inside the viewer after the GainFocus of Return")
check(counter("error.actionWithoutFocus") == 0, "Return with the mouse over the viewer: actions without the focus")

# typed again after a Return: the field keeps the focus
click("HoverFocusField", FW, FH)
field.selectAll()
type_text(field, "4")
press_key(field, "Return")
wait_idle()
type_text(field, "5")
check_hover("4 and Return, then 5 typed", False)
press_key(field, "Return")  # no edit left for the exit
wait_idle()
check(value.get() == 5.0, "Return did not commit 5: %r" % value.get())


# Return in the file name field of a modal file dialog, with the mouse over the viewer: the dialog keeps the focus
# (the mouse is over the viewer, which took the focus at the last Return)
root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-hover-focus-"))
modal = {}


def return_in_dialog(title, text, class_name):
    """Return in the file name field enters a folder, so the dialog stays open while the field's Return is handled."""
    dialog = QtWidgets.QApplication.activeModalWidget()
    check(dialog is not None, "no modal file dialog (%s)" % class_name)
    check(dialog.parentWidget() is not None, "the file dialog has no parent window")
    main = dialog.parentWidget().window()
    # out of the way of the mouse, which stays over the viewer of the main window
    dialog.move(main.frameGeometry().right() + 50, main.frameGeometry().top())
    line_edit = dialog.findChild(QtWidgets.QLineEdit, "fileNameLineEdit")
    check(line_edit is not None, "no file name field in the %s" % class_name)
    line_edit.setObjectName("HoverFocusDialogField")
    NatronGuiTest.setFocus("HoverFocusDialogField")
    line_edit.setText("sub")
    main_focus = main.focusWidget()
    press = QtGui.QKeyEvent(QtCore.QEvent.KeyPress, QtCore.Qt.Key_Return, QtCore.Qt.NoModifier)
    QtWidgets.QApplication.sendEvent(line_edit, press)
    NatronGuiTest.waitIdle(5.0)
    modal["visible"] = dialog.isVisible()
    modal["field"] = NatronGuiTest.hasFocus("HoverFocusDialogField")
    modal["viewer"] = NatronGuiTest.hasFocus("Viewer1")
    # a setFocus() in the blocked main window moves its focus widget, which takes the focus when the dialog closes
    modal["main"] = main.focusWidget() is main_focus
    line_edit.setObjectName("fileNameLineEdit")
    if dialog.isVisible():
        dialog.reject()
    return None


try:
    os.makedirs(os.path.join(root, "sub"))
    NatronGuiTest.setDialogAnswers([return_in_dialog])
    app.getFilenameDialog(["ntp"], root)  # cancelled by the handler
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
finally:
    shutil.rmtree(root, ignore_errors=True)
print("Return in a modal file dialog: %r" % modal)
check(modal.get("visible"), "the file dialog closed on the Return that enters a folder")
check(modal.get("field") and not modal.get("viewer") and modal.get("main"),
      "Return in a modal dialog: the viewer behind it took the focus from the dialog's field (%r)" % modal)
