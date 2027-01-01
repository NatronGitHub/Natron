# NatronGuiTest: interactive
# NatronGuiTest: timeout 420 (two modes of delivery, twenty-four cases each, under a window manager)
# With the real keyboard focus, after a modal dialog closes, the field that had the focus before it opened gets it
# back, and the keys typed then go to that field, where its cursor was (#2852). Before each dialog, 15 is typed in a
# parameter field of the main window and the cursor moved back between the digits (the dialog's focus out commits the
# value), after it 2 and Return: the value is 125 (152 with the cursor moved to the end, 215 to the start).
# test_hover_focus_committed_field.py checks the focus after a message dialog, with nothing typed; here, after
# - a message dialog (natron.informationDialog());
# - the file dialog of a File parameter (Natron's SequenceFileDialog), opened by its button, which takes no focus and
#   leaves it in the field, and the directory dialog of a Path parameter, opened by its button in the same way, each
#   cancelled and accepted (each dialog is closed once it is the active window, as a user can: see wait_active());
# - the same two dialogs and that of a path table's Add... button answered at once, accepted and cancelled, as a user
#   who presses Return or Escape as soon as the dialog shows: on macOS, Qt was then left with no active window, which
#   neither activateWindow() nor a click on the main window gave back; and the File and Path dialogs cancelled at once
#   after a value, Return and more typing in the field: with the pointer still over the open button when the dialog
#   closes (XTest), the panel under it took the focus that the main window gives back to the field;
# - a Python modal dialog: one of NatronGui (app.createModalDialog()), and a PySide QDialog without a parent, as
#   scripts make them; the NatronGui one and the About window (Help > About) also answered at once;
# - a dialog over a dialog: a message dialog, and the file dialog of a File parameter of the Python modal dialog,
#   answered after keys and at once, over that dialog: the field of the Python dialog gets the focus back when the
#   dialog over it closes, then the field of the main window when the Python dialog closes.
# In each dialog, the keys typed go to its own field, not to the main window behind it. A selection made before the
# dialog is kept too (15, the 5 selected, then 2 gives 12).
# The other buttons of a panel that take no focus give it to the panel, as a click on the panel does, which commits the
# typed value first: 15 typed, then the panel's Undo, undoes the 15 (the value is 7 again, the one committed before);
# 0.5 typed, then the colour selector button, shows 0.5 in the selector.
# A path typed in the own field of a File, an output File and a Path parameter, then its open button: the open button
# leaves the focus there, and the path is committed before the dialog opens (a File parameter's dialog starts from
# it). A Path parameter's value that ends with "/" stays as it is after its cancelled dialog, with nothing typed, and
# "/" or "C:/" typed in its field keeps its "/" (a root), as does "/" chosen in the directory dialog of a path table.
# The keys come from the window system (NatronGuiTest.windowSystemKey(), QTest's way: to the window that has the
# keyboard focus, after Qt's shortcuts) and, on X11, also from XTest, with the clicks, through the X server and its
# window manager, which activates the windows.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

NatronGuiTest.requireInteractive("the real keyboard focus, window activations and real key presses")
# ctest gives the interactive tests the real focus (NATRON_TEST_NO_FOCUS=0, Tests/CMakeLists.txt)
check(not synthetic_focus(), "the synthetic focus (NATRON_TEST_NO_FOCUS): this test needs the real one")

holder = app.createNode("fr.inria.built-in.Group")
check(holder is not None, "createNode(Group) failed")
value = holder.createDoubleParam("tFocusValue", "Value")
file_param = holder.createFileParam("tFocusFile", "File")
out_file_param = holder.createOutputFileParam("tFocusOutFile", "Output file")
color = holder.createColorParam("tFocusColor", "Color", False)
path_param = holder.createPathParam("tFocusPath", "Path")
paths_param = holder.createPathParam("tFocusPaths", "Paths")
paths_param.setAsMultiPathTable()
holder.refreshUserParamsGUI()
open_settings_panel(holder)
click_page(holder, "User")  # the user parameters are on the User page
wait_idle()

main = [w for w in top_level_widgets() if w.metaObject().className() == "Natron::Gui"][0]
main.raise_()
main.activateWindow()
check(wait_until(lambda: QtWidgets.QApplication.activeWindow() is main, 10, step=lambda: process(0.1)),
      "Natron's window could not be activated: %r" % QtWidgets.QApplication.activeWindow())

park_pointer()  # (where it gives no widget the focus)
xtest = XTest() if QtGui.QGuiApplication.platformName() == "xcb" else None
modes = ["window system"] + (["XTest"] if xtest else [])
print("platform %s; key deliveries: %s" % (QtGui.QGuiApplication.platformName(), ", ".join(modes)))
# the file and the folder chosen in the accepted dialogs
scratch = os.path.realpath(tempfile.mkdtemp(prefix="natron-focus-modal-"))
open(os.path.join(scratch, "chosen.png"), "wb").close()
field_names = []  # the unique names given to the widgets clicked through the harness
errors = []  # the failed checks of the dialog handlers (an exception there only rejects the dialog)


def describe(w):
    if w is None:
        return "None"
    path, p = [], w.parentWidget()
    while p is not None and not p.isWindow():  # (which panel or pane it is in)
        if p.objectName():
            path.append(p.objectName())
        p = p.parentWidget()
    param = w.property("paramName")
    return "%s %r%s in %s (%s)" % (w.metaObject().className(), w.objectName(),
                                   " of %s" % param if param else "", w.window().metaObject().className(),
                                   " < ".join(path[:6]))


def open_button(param_name, window):
    """The button that opens the file dialog of a File, output File or Path parameter in window (not the Reload or
    Rewrite button)."""
    buttons = [w for w in param_widgets(param_name, "QPushButton")
               if w.window() is window and "Reload" not in w.toolTip() and "Rewrite" not in w.toolTip()]
    check(len(buttons) == 1, "%s: %d open buttons" % (param_name, len(buttons)))
    return buttons[0]


def type_keys(mode, keys):
    for k in keys:
        if mode == "XTest":
            xtest.keys([k], wait=0.1)
        else:
            NatronGuiTest.windowSystemKey(k)
    process(0.2)


def has_focus(widget):
    return QtWidgets.QApplication.focusWidget() is widget and widget.window().isActiveWindow()


def check_focus(widget, what, timeout=10.0):
    check(wait_until(lambda: has_focus(widget), timeout, step=lambda: process(0.1)),
          "%s: %s does not have the focus back: the focus widget is %s, the active window %s; "
          "the pointer at %s, over %s"
          % (what, describe(widget), describe(QtWidgets.QApplication.focusWidget()),
             describe(QtWidgets.QApplication.activeWindow()), QtGui.QCursor.pos(),
             describe(QtWidgets.QApplication.widgetAt(QtGui.QCursor.pos()))))


def harness_click(widget, x, y, window_system):
    """A click at (x, y) in widget through the harness, which finds its target by name: under a unique name for the
    click (the parameter widgets have names such as "dim-0", that those of the other panels have too)."""
    name = widget.objectName()
    field_names.append("FocusModalWidget%d" % len(field_names))
    widget.setObjectName(field_names[-1])
    try:
        NatronGuiTest.penEvent(field_names[-1], "move", x, y, button="none", windowSystem=window_system)
        NatronGuiTest.penEvent(field_names[-1], "press", x, y, button="left", windowSystem=window_system)
        NatronGuiTest.penEvent(field_names[-1], "release", x, y, button="left", windowSystem=window_system)
    finally:
        widget.setObjectName(name)


def scroll_to(widget, what):
    """Scrolls the panel page that holds widget so that widget is shown (at 1024x768, the last parameters of the page
    are below the panel's bottom): the clicks go to the widget under the pointer."""
    area = widget.parentWidget()
    while area is not None and not isinstance(area, QtWidgets.QScrollArea):
        area = area.parentWidget()
    if area is not None:
        area.ensureWidgetVisible(widget)
        process(0.1)
    check(widget.visibleRegion().boundingRect().size() == widget.size(),
          "%s: %s is not all shown: %r" % (what, describe(widget), widget.visibleRegion().boundingRect()))


def click_field(mode, field, what):
    """A click in field, as the user gives it the focus."""
    scroll_to(field, what)
    fx, fy = field.width() // 2, field.height() // 2
    if mode == "XTest":
        xtest.click(field, fx, fy)
        process(0.3)
    else:
        harness_click(field, fx, fy, False)
        process(0.2)
        if not field.hasFocus():
            # (SpinBox::focusInEvent() takes a mouse focus only while QApplication::mouseButtons() has a button
            # pressed, which the harness's click doesn't set; a real click, from XTest, does)
            field.setFocus(QtCore.Qt.MouseFocusReason)
    check_focus(field, what + ", a click in the field")


def click_button(mode, button, what):
    """A click on a button that takes no focus, as the window system delivers it: Qt gives the focus of a press to the
    nearest ancestor that takes it, unless the press leaves it where it is. A modal dialog that the button opens runs
    inside this call (the processing of the release)."""
    scroll_to(button, what)
    bx, by = button.width() // 2, button.height() // 2
    if mode == "XTest":
        xtest.click(button, bx, by)
        process(0.5)
    else:
        harness_click(button, bx, by, True)
        process(0.2)


def wait_active(window, what, which="the dialog"):
    """Waits, at most 10 s, until window is the active window. A dialog is closed only once it is: closed within
    milliseconds of being shown, before the window manager has activated it, it can leave no window active (measured
    under openbox and metacity), which no user can do."""
    check(wait_until(lambda: QtWidgets.QApplication.activeWindow() is window, 10.0, step=lambda: process(0.1)),
          "%s: %s is not the active window after 10 s: %s is" % (what, which,
                                                                  describe(QtWidgets.QApplication.activeWindow())))


def check_dialog_keys(mode, dialog, field, keys, what):
    """In a dialog shown by the window system: it is the active window, a click gives its field the focus, and keys
    typed go there."""
    wait_active(dialog, what)
    click_field(mode, field, what)
    before = field.text()
    at = field.cursorPosition()  # where the click put it, inside a text longer than half the field
    type_keys(mode, keys)
    check(field.text() == before[:at] + keys + before[at:],
          "%s: the dialog's field has %r after %r was typed in it (it had %r)" % (what, field.text(), keys, before))


def handler(body):
    """A dialog answer that runs body(dialog), then closes the dialog if body left it open; a failed check is kept
    in errors (the harness would only reject the dialog)."""
    def answer(title, text, class_name):
        dialog = QtWidgets.QApplication.activeModalWidget()
        try:
            check(dialog is not None, "no modal dialog (%s)" % class_name)
            body(dialog)
        except Exception as e:  # noqa: BLE001 (reported after the dialog closed)
            errors.append("%s: %s" % (class_name, e))
        if dialog is not None and dialog.isVisible():
            dialog.reject()
        return None
    return answer


def check_no_errors(what):
    check(not errors, "%s: %s" % (what, "; ".join(errors)))


def start_in_main_field(mode, what, select=False, after_return=False):
    """A click in the field of the main window, with 15 typed and not committed yet, the cursor between the digits,
    or with select, the 5 selected. With after_return, 7 and Return are typed first, in the same focus of the field."""
    field = param_field("tFocusValue", count=1)
    check(field.window() is main, "the field of tFocusValue is not in the main window")
    click_field(mode, field, what)
    if after_return:
        field.selectAll()
        type_keys(mode, "7")
        type_keys(mode, ["Return"])
        wait_idle()
        check(value.getValue() == 7.0, "%s: after 7 and Return, the value is %r" % (what, value.getValue()))
        check_focus(field, what + ", after 7 and Return")
    field.selectAll()
    type_keys(mode, "15")
    if select:
        type_keys(mode, ["Shift_L+Left" if mode == "XTest" else "Shift+Left"])
        check(field.text() == "15" and field.selectedText() == "5",
              "%s: the field has %r, %r selected, after 15 and Shift+Left were typed in it"
              % (what, field.text(), field.selectedText()))
    else:
        type_keys(mode, ["Left"])
        check(field.text() == "15" and field.cursorPosition() == 1,
              "%s: the field has %r, its cursor at %d, after 15 and Left were typed in it"
              % (what, field.text(), field.cursorPosition()))
    return field


def check_back_in_main_field(mode, field, what, expected=125.0):
    """After the dialog: the field of the main window has the focus back, and the keys typed go there."""
    check_no_errors(what)
    check_focus(field, what + ", the dialog closed")
    type_keys(mode, "2")
    type_keys(mode, ["Return"])
    wait_idle()
    print("%s: the main window's field got the focus back, value %r" % (what, value.getValue()))
    check(value.getValue() == expected,
          "%s: the keys typed after the dialog did not go to the field where its cursor was: value %r, not %r"
          % (what, value.getValue(), expected))
    value.setValue(0.0)
    wait_idle()


def file_dialog_body(mode, what):
    def body(dialog):
        check(dialog.metaObject().className() == "Natron::SequenceFileDialog",
              "%s: a %s, not a file dialog" % (what, dialog.metaObject().className()))
        line_edit = dialog.findChild(QtWidgets.QLineEdit, "fileNameLineEdit")
        check(line_edit is not None, "%s: no file name field" % what)
        check_dialog_keys(mode, dialog, line_edit, "zqx", what)  # (no file name: no completer popup)
    return body


def make_python_dialog():
    dialog = app.createModalDialog()
    check(dialog is not None, "createModalDialog() failed")
    dialog.setWindowTitle("Focus test")
    dialog.createStringParam("tDialogText", "Text")
    dialog.createFileParam("tDialogFile", "File")
    dialog.refreshUserParamsGUI()
    return dialog


def dialog_text_field(dialog):
    fields = [w for w in param_widgets("tDialogText", "LineEdit") if w.window() is dialog]
    check(len(fields) == 1, "%d fields of tDialogText in the dialog" % len(fields))
    return fields[0]


def case_message_dialog(mode, select=False):
    what = "%s, a message dialog%s" % (mode, ", a digit selected" if select else "")

    def close_message(title, text, class_name):
        message = QtWidgets.QApplication.activeModalWidget()
        if not wait_until(lambda: QtWidgets.QApplication.activeWindow() is message, 10.0, step=lambda: process(0.1)):
            errors.append("%s: the message dialog is not the active window: %s is"
                          % (what, describe(QtWidgets.QApplication.activeWindow())))
        return "ok"
    field = start_in_main_field(mode, what, select)
    NatronGuiTest.setDialogAnswers([close_message])
    natron.informationDialog("Focus test", "Closed by the test once it is the active window.")
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    check_back_in_main_field(mode, field, what, 12.0 if select else 125.0)


def accepting_body(mode, what, chosen, seen):
    """file_dialog_body(), then chosen set in the dialog's field and its Open button clicked."""
    def body(dialog):
        file_dialog_body(mode, what)(dialog)
        line_edit = dialog.findChild(QtWidgets.QLineEdit, "fileNameLineEdit")
        buttons = [b for b in dialog.findChildren(QtWidgets.QPushButton) if b.text() == "Open"]
        check(len(buttons) == 1, "%s: %d Open buttons" % (what, len(buttons)))
        line_edit.setText(chosen)
        buttons[0].click()
        seen.append(dialog.isVisible())
    return body


def case_file_dialog(mode, accept=False):
    what = "%s, the file dialog of a File parameter, %s" % (mode, "accepted" if accept else "cancelled")
    field = start_in_main_field(mode, what)
    seen = []
    chosen = os.path.join(scratch, "chosen.png")
    body = accepting_body(mode, what, chosen, seen) if accept else file_dialog_body(mode, what)
    NatronGuiTest.setDialogAnswers([handler(body)])
    click_button(mode, open_button("tFocusFile", main), what)
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    if accept:
        check_no_errors(what)
        check(seen == [False], "%s: the dialog was not accepted (%r)" % (what, seen))
        check(file_param.getValue() == chosen, "%s: the value is %r, not %r" % (what, file_param.getValue(), chosen))
    else:
        check(file_param.getValue() == "", "%s: the cancelled dialog set %r" % (what, file_param.getValue()))
    check_back_in_main_field(mode, field, what)
    file_param.setValue("")
    wait_idle()


def case_typed_path(mode, kind, param):
    """A path typed in the field of a File, output File or Path parameter, not committed, then its open button: the
    path is committed before the dialog opens (a File parameter's dialog then starts from it), and the field has the
    focus back after the dialog."""
    what = "%s, a path typed, then the %s parameter's open button" % (mode, kind)
    name = param.getScriptName()
    fields = [w for w in param_widgets(name, "LineEdit") if w.window() is main]
    check(len(fields) == 1, "%s: %d fields of %s" % (what, len(fields), name))
    field = fields[0]
    click_field(mode, field, what)
    field.selectAll()
    type_keys(mode, "/tmp")
    check(field.text() == "/tmp", "%s: the field has %r after /tmp was typed in it" % (what, field.text()))
    seen = []

    def body(dialog):
        seen.append(param.getValue())
        file_dialog_body(mode, what)(dialog)
    NatronGuiTest.setDialogAnswers([handler(body)])
    click_button(mode, open_button(name, main), what)
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    check_no_errors(what)
    check(seen == ["/tmp"], "%s: the value was %r when the dialog opened, not '/tmp'" % (what, seen))
    check_focus(field, what + ", the dialog closed")
    check(param.getValue() == "/tmp", "%s: the value is %r after the dialog" % (what, param.getValue()))
    print("%s: the path was committed before the dialog opened" % what)
    # (cleared as the user does: a value set from Python leaves the typed text in the field, which then keeps the
    # focus that the mouse would give to the next field)
    field.selectAll()
    type_keys(mode, ["BackSpace" if mode == "XTest" else "Backspace", "Return"])
    wait_idle()
    check(param.getValue() == "", "%s: the value is %r after the field was cleared" % (what, param.getValue()))


# each of the three open buttons commits the typed path through its own handler
TYPED_PATH_CASES = [("File", file_param), ("output File", out_file_param), ("Path", path_param)]


def case_path_dialog(mode, accept=False):
    """The directory dialog of a Path parameter. Cancelled: the value, which ends with "/", is unchanged (the open
    button commits the field first, where nothing was typed). Accepted: the value is the chosen folder."""
    what = "%s, the directory dialog of a Path parameter, %s" % (mode, "accepted" if accept else "cancelled")
    path_param.setValue("/tmp/")
    wait_idle()
    field = start_in_main_field(mode, what)
    seen = []
    body = accepting_body(mode, what, scratch, seen) if accept else file_dialog_body(mode, what)
    NatronGuiTest.setDialogAnswers([handler(body)])
    click_button(mode, open_button("tFocusPath", main), what)
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    if accept:
        check_no_errors(what)
        check(seen == [False], "%s: the dialog was not accepted (%r)" % (what, seen))
        check(path_param.getValue().rstrip("/") == scratch,
              "%s: the value is %r, not %r" % (what, path_param.getValue(), scratch))
    else:
        check(path_param.getValue() == "/tmp/", "%s: the value is %r, not '/tmp/'" % (what, path_param.getValue()))
    check_back_in_main_field(mode, field, what)
    path_param.setValue("")
    wait_idle()


def quick_answer(what, chosen, seen):
    """A dialog answer given at once, as soon as the dialog is the active window: chosen (a path) set in the file
    dialog's field and its Open button clicked, or with chosen None, the dialog cancelled. The dialog closes a few
    milliseconds after it showed."""
    def body(dialog):
        wait_active(dialog, what)
        if chosen is None:
            dialog.reject()
        else:
            line_edit = dialog.findChild(QtWidgets.QLineEdit, "fileNameLineEdit")
            check(line_edit is not None, "%s: no file name field" % what)
            buttons = [b for b in dialog.findChildren(QtWidgets.QPushButton) if b.text() == "Open"]
            check(len(buttons) == 1, "%s: %d Open buttons" % (what, len(buttons)))
            line_edit.setText(chosen)
            buttons[0].click()
        seen.append(dialog.isVisible())
    return handler(body)


def case_quick_dialog(mode, kind, accept):
    """The file dialog of a File parameter, or the directory dialog of a Path parameter, answered at once (see
    quick_answer()), from the active main window: the main window is active again after it, and its field has the
    focus back."""
    what = "%s, the dialog of a %s parameter answered at once, %s" % (mode, kind, "accepted" if accept else "cancelled")
    if kind == "File":
        param, chosen = file_param, os.path.join(scratch, "chosen.png")
    else:
        param, chosen = path_param, scratch
    wait_active(main, what + ", before the dialog", "the main window")
    # cancelled: after a Return in the field and more typing, the condition in which the panel under the pointer took
    # the field's focus (LineEdit::focusOutEvent())
    field = start_in_main_field(mode, what, after_return=not accept)
    seen = []
    NatronGuiTest.setDialogAnswers([quick_answer(what, chosen if accept else None, seen)])
    click_button(mode, open_button(param.getScriptName(), main), what)
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    check_no_errors(what)
    check(seen == [False], "%s: the dialog did not close (%r)" % (what, seen))
    expected = chosen if accept else ""
    check(param.getValue().rstrip("/") == expected,
          "%s: the value is %r, not %r" % (what, param.getValue(), expected))
    wait_active(main, what + ", the dialog closed", "the main window")
    check_back_in_main_field(mode, field, what)
    param.setValue("")
    wait_idle()


def case_path_table_root(mode):
    """"/" chosen at once (see quick_answer()) in the directory dialog of a path table's Add and Edit buttons: the row
    is "/", not "". The Add button's dialog cancelled at once adds no row. The main window is active again after each."""
    view = [w for w in param_widgets("tFocusPaths", "TableView") if w.window() is main]
    check(len(view) == 1, "%d tables of tFocusPaths" % len(view))
    container = view[0].parentWidget()  # the table and its Add, Remove and Edit buttons

    def table_button(text):
        buttons = [b for b in container.findChildren(QtWidgets.QPushButton) if b.text() == text]
        check(len(buttons) == 1, "%d %s buttons of tFocusPaths" % (len(buttons), text))
        return buttons[0]
    for action, start, chosen in [("Add...", "", "/"), ("Edit...", "<Name>A</Name><Value>/tmp</Value>", "/"),
                                  ("Add...", "", None)]:
        if chosen is None:
            what = "%s, the dialog of a path table's %s button cancelled at once" % (mode, action)
        else:
            what = "%s, \"/\" chosen in the dialog of a path table's %s button" % (mode, action)
        paths_param.setValue(start)
        wait_idle()
        wait_active(main, what + ", before the dialog", "the main window")
        if start:
            view[0].selectionModel().select(view[0].model().index(0, 0), QtCore.QItemSelectionModel.ClearAndSelect |
                                            QtCore.QItemSelectionModel.Rows)
            wait_idle()
        seen = []
        NatronGuiTest.setDialogAnswers([quick_answer(what, chosen, seen)])
        click_button(mode, table_button(action), what)
        NatronGuiTest.setDialogAnswers([])
        wait_idle()
        check_no_errors(what)
        check(seen == [False], "%s: the dialog did not close (%r)" % (what, seen))
        value = paths_param.getValue()
        if chosen is None:
            check(value == "", "%s: the table is %r, not empty" % (what, value))
        else:
            check("<Value>/</Value>" in value, "%s: the table is %r, without the row /" % (what, value))
        print("%s: the table is %r" % (what, value))
        wait_active(main, what + ", the dialog closed", "the main window")
    paths_param.setValue("")
    wait_idle()


def case_typed_root(mode):
    """A root typed in a Path parameter's field, then Return: the value keeps its "/", without which it would be no
    path ("/") or another one ("C:" is the current folder of drive C on Windows)."""
    fields = [w for w in param_widgets("tFocusPath", "LineEdit") if w.window() is main]
    check(len(fields) == 1, "%d fields of tFocusPath" % len(fields))
    field = fields[0]
    for root in ["/", "C:/"]:
        what = "%s, %s typed in a Path parameter's field" % (mode, root)
        click_field(mode, field, what)
        field.selectAll()
        if root == "/":
            type_keys(mode, "/")
        else:
            field.insert(root)  # (the X keysyms of "C" and ":" need Shift, which type_keys() doesn't give)
        type_keys(mode, ["Return"])
        wait_idle()
        check(path_param.getValue() == root, "%s: the value is %r, not %r" % (what, path_param.getValue(), root))
        print("%s: the value is %r" % (what, root))
    field.selectAll()
    type_keys(mode, ["BackSpace" if mode == "XTest" else "Backspace", "Return"])
    wait_idle()
    check(path_param.getValue() == "",
          "%s: the value is %r after the field was cleared" % (what, path_param.getValue()))


def case_python_dialog(mode):
    what = "%s, a NatronGui modal dialog" % mode
    field = start_in_main_field(mode, what)
    dialog = make_python_dialog()

    def body(d):
        check(d is dialog, "%s: the modal dialog is %s" % (what, describe(d)))
        check_dialog_keys(mode, d, dialog_text_field(d), "abc", what)
        d.accept()
    NatronGuiTest.setDialogAnswers([handler(body)])
    dialog.exec_()
    NatronGuiTest.setDialogAnswers([])
    dialog.deleteLater()
    wait_idle()
    check_back_in_main_field(mode, field, what)


def case_quick_window(mode, kind):
    """A NatronGui modal dialog (PyModalDialog::exec()), or the About window (Gui::showAbout()), closed at once (see
    quick_answer()), from the active main window: the main window is active again after it, and its field has the
    focus back."""
    what = "%s, %s closed at once" % (mode, "a NatronGui modal dialog" if kind == "python" else "the About window")
    wait_active(main, what + ", before the dialog", "the main window")
    field = start_in_main_field(mode, what)
    seen = []
    NatronGuiTest.setDialogAnswers([quick_answer(what, None, seen)])
    if kind == "python":
        dialog = make_python_dialog()
        dialog.exec_()
        dialog.deleteLater()
    else:
        check(QtCore.QMetaObject.invokeMethod(main, "showAbout"), "%s: showAbout() failed" % what)
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    check_no_errors(what)
    check(seen == [False], "%s: the dialog did not close (%r)" % (what, seen))
    wait_active(main, what + ", the dialog closed", "the main window")
    check_back_in_main_field(mode, field, what)


def case_pyside_dialog(mode):
    what = "%s, a PySide QDialog without a parent" % mode
    field = start_in_main_field(mode, what)
    dialog = QtWidgets.QDialog()
    dialog.setWindowTitle("PySide focus test")
    line_edit = QtWidgets.QLineEdit(dialog)
    line_edit.setObjectName("PySideDialogField")
    layout = QtWidgets.QVBoxLayout(dialog)
    layout.addWidget(line_edit)

    def body(d):
        check(d is dialog, "%s: the modal dialog is %s" % (what, describe(d)))
        check_dialog_keys(mode, d, line_edit, "abc", what)
        d.accept()
    NatronGuiTest.setDialogAnswers([handler(body)])
    dialog.exec_()
    NatronGuiTest.setDialogAnswers([])
    dialog.deleteLater()
    wait_idle()
    check_back_in_main_field(mode, field, what)


def case_dialog_over_dialog(mode, over):
    what = "%s, a %s over a NatronGui modal dialog" % (mode, over)
    field = start_in_main_field(mode, what)
    dialog = make_python_dialog()
    seen = []

    def close_message(title, text, class_name):
        message = QtWidgets.QApplication.activeModalWidget()
        try:
            check(wait_until(lambda: QtWidgets.QApplication.activeWindow() is message, 10.0,
                             step=lambda: process(0.1)),
                  "%s: the message dialog is not the active window: %s is"
                  % (what, describe(QtWidgets.QApplication.activeWindow())))
        except Exception as e:  # noqa: BLE001
            errors.append("%s: %s" % (class_name, e))
        return "ok"

    def body(d):
        text_field = dialog_text_field(d)
        check_dialog_keys(mode, d, text_field, "ab", what + ", before")
        inner = what + ", the dialog over it closed"
        if over == "message dialog":
            NatronGuiTest.setDialogAnswers([close_message])
            natron.warningDialog("Focus test", "Closed by the test once it is the active window.")
        else:
            if over == "file dialog":
                body = handler(file_dialog_body(mode, what + ", the file dialog"))
            else:  # cancelled at once
                body = quick_answer(what + ", the file dialog", None, seen)
            NatronGuiTest.setDialogAnswers([body])
            click_button(mode, open_button("tDialogFile", d), what)
        NatronGuiTest.setDialogAnswers([])
        process(0.2)
        if over == "file dialog cancelled at once":
            check(seen == [False], "%s: the file dialog did not close (%r)" % (inner, seen))
        check(QtWidgets.QApplication.activeModalWidget() is d, "%s: the modal dialog is %s"
              % (inner, describe(QtWidgets.QApplication.activeModalWidget())))
        wait_active(d, inner, "the NatronGui modal dialog")
        check_focus(text_field, inner)
        type_keys(mode, "c")
        check(text_field.text() == "abc", "%s: the keys typed went elsewhere: the dialog's field has %r, not 'abc'"
              % (inner, text_field.text()))
        print("%s: the dialog's field got the focus back" % inner)
        d.accept()
    NatronGuiTest.setDialogAnswers([handler(body)])
    dialog.exec_()
    NatronGuiTest.setDialogAnswers([])
    dialog.deleteLater()
    wait_idle()
    check_back_in_main_field(mode, field, what)


def panel_button(field, tool_tip):
    """The button of the settings panel of field that has tool_tip."""
    panel = field.parentWidget()
    while panel is not None and not panel.inherits("Natron::DockablePanel"):
        panel = panel.parentWidget()
    check(panel is not None, "%s is in no settings panel" % describe(field))
    buttons = [w for w in panel.findChildren(QtWidgets.QAbstractButton) if w.isVisible() and tool_tip in w.toolTip()]
    check(len(buttons) == 1, "%d buttons %r in the panel" % (len(buttons), tool_tip))
    return buttons[0]


def case_undo_button(mode):
    what = "%s, the panel's Undo" % mode
    field = param_field("tFocusValue", count=1)
    click_field(mode, field, what)
    field.selectAll()
    type_keys(mode, "7")
    type_keys(mode, ["Return"])
    wait_idle()
    check(value.getValue() == 7.0, "%s: value %r after 7 and Return" % (what, value.getValue()))
    undo = panel_button(field, "Undo the last change")
    check(wait_until(lambda: undo.isEnabled(), 5.0, step=lambda: process(0.1)), "%s: Undo is disabled" % what)
    check_focus(field, what + ", after Return")
    field.selectAll()
    type_keys(mode, "15")  # (not committed)
    click_button(mode, undo, what)
    wait_idle()
    print("%s: value %r" % (what, value.getValue()))
    check(value.getValue() == 7.0,
          "%s: Undo with 15 typed gave the value %r, not 7 (15 committed, then undone)" % (what, value.getValue()))
    value.setValue(0.0)
    wait_idle()


def case_color_selector(mode):
    what = "%s, the colour selector" % mode
    field = param_field("tFocusColor", dimension=0)
    click_field(mode, field, what)
    field.selectAll()
    type_keys(mode, "0.5")  # (not committed)
    button = [w for w in param_widgets("tFocusColor", "QToolButton") if w.objectName() == "ColorSelectorButton"]
    check(len(button) == 1, "%s: %d colour selector buttons" % (what, len(button)))
    shown = []

    def read_selector(title, text, class_name):
        popup = QtWidgets.QApplication.activePopupWidget()
        red = popup.findChild(QtWidgets.QWidget, "ColorSelectorRed") if popup is not None else None
        shown.append(red.text() if red is not None else None)
        if popup is not None:
            popup.close()
        return None
    NatronGuiTest.setDialogAnswers([read_selector])
    click_button(mode, button[0], what)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    print("%s: the selector showed %r, the value is %r" % (what, shown, color.getValue(0)))
    check(len(shown) == 1 and shown[0] is not None, "%s: no colour selector: %r" % (what, shown))
    check(float(shown[0]) == 0.5, "%s: the selector showed red %r, not 0.5 (the typed value)" % (what, shown[0]))
    check(color.getValue(0) == 0.5, "%s: the red value is %r, not 0.5" % (what, color.getValue(0)))
    for d in range(3):
        color.setValue(0.0, d)
    wait_idle()


try:
    for mode in modes:
        case_message_dialog(mode)
        case_message_dialog(mode, select=True)
        case_undo_button(mode)
        case_color_selector(mode)
        case_file_dialog(mode)
        case_file_dialog(mode, accept=True)
        case_path_dialog(mode)
        case_path_dialog(mode, accept=True)
        for kind in ["File", "Path"]:
            case_quick_dialog(mode, kind, accept=True)
            case_quick_dialog(mode, kind, accept=False)
        case_typed_root(mode)
        case_path_table_root(mode)
        for kind, param in TYPED_PATH_CASES:
            case_typed_path(mode, kind, param)
        case_python_dialog(mode)
        case_quick_window(mode, "python")
        case_quick_window(mode, "about")
        case_pyside_dialog(mode)
        case_dialog_over_dialog(mode, "message dialog")
        case_dialog_over_dialog(mode, "file dialog")
        case_dialog_over_dialog(mode, "file dialog cancelled at once")
finally:
    if xtest:
        xtest.close()
    shutil.rmtree(scratch, ignore_errors=True)
