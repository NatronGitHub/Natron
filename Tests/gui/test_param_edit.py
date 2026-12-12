# Properties panel (#2316, https://github.com/NatronGitHub/Natron/issues/2316): editing a parameter of each type
# in a settings panel as the user does (typing in a field and Return, clicking a checkbox, choosing in a menu,
# the arrow keys in a numeric field, a button that runs the node's callback, folding a group of parameters), the
# undo and redo of each edit with the panel's shortcuts, and the pages of the panel.
import __main__

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode("fr.inria.built-in.Group")
check(node is not None, "createNode(Group) failed")
panel = node.getScriptName()
p_double = node.createDoubleParam("tDouble", "Double")
p_int = node.createIntParam("tInt", "Int")
p_bool = node.createBooleanParam("tBool", "Bool")
p_choice = node.createChoiceParam("tChoice", "Choice")
p_choice.setOptions([("first", ""), ("second", ""), ("third", "")])
p_string = node.createStringParam("tString", "String")
p_2d = node.createDouble2DParam("tDouble2D", "Double 2D")
p_color = node.createColorParam("tColor", "Color", False)
for i in range(3):  # a display range makes its slider visible, and with it the button that folds the channels
    p_color.setDisplayMinimum(0.0, i)
    p_color.setDisplayMaximum(1.0, i)
p_file = node.createFileParam("tFile", "File")
p_output = node.createOutputFileParam("tOutput", "Output file")
p_path = node.createPathParam("tPath", "Path")
p_paths = node.createPathParam("tPaths", "Paths")
p_paths.setAsMultiPathTable()
p_paths.setValue("".join("<Name>%s</Name><Value>/tmp/%s0</Value>" % (n, n.lower()) for n in "ABC"))
p_button = node.createButtonParam("tButton", "Button")
p_group = node.createGroupParam("tGroup", "Group")
p_in_group = node.createDoubleParam("tInGroup", "In the group")
p_group.addParam(p_in_group)
p_group.setOpened(True)
page2 = node.createPageParam("tPage2", "Second")
p_page2 = node.createIntParam("tOnPage2", "On page 2")
page2.addParam(p_page2)
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")  # the user parameters are on the User page


def only(widgets, what):
    check(len(widgets) == 1, "%s: %d widgets" % (what, len(widgets)))
    return widgets[0]


def check_undo_redo(param_get, before, after, what):
    """Ctrl+Z in the panel restores before, redo sets after again."""
    undo(panel)
    check(param_get() == before, "%s: undo gave %r, expected %r" % (what, param_get(), before))
    redo(panel)
    check(param_get() == after, "%s: redo gave %r, expected %r" % (what, param_get(), after))


# Double: type a value and Return
box = only(param_widgets("tDouble", "SpinBox"), "tDouble spin box")
set_field(box, "2.5")
check_close(p_double.get(), 2.5, 1e-9, "typed Double")
check_undo_redo(p_double.get, 0.0, 2.5, "Double")
# an expression typed in the field is evaluated (Python)
set_field(box, "1+2*3")
check_close(p_double.get(), 7.0, 1e-9, "typed Double formula")
# each value typed and committed is its own undo step, also in the same field: Ctrl+Z undoes only the last one
set_field(box, "4")
check_close(p_double.get(), 4.0, 1e-9, "4 typed after the formula")
undo(panel)
check_close(p_double.get(), 7.0, 1e-9, "undo of 4 typed after the formula: only the last value typed is undone")
undo(panel)
check_close(p_double.get(), 2.5, 1e-9, "undo of the formula")

# Int: type a value; the Up arrow increments the digit at the cursor
box = only(param_widgets("tInt", "SpinBox"), "tInt spin box")
set_field(box, "12")
check(p_int.get() == 12, "typed Int: %r" % p_int.get())
box.end(False)  # Up increments the digit before the cursor (the units)
press_key(box, "Up")
wait_idle()
check(p_int.get() == 13, "Up in the Int field: %r" % p_int.get())
# the typed value and the Up arrow are two undo steps (the steps of the arrow keys, the wheel and a slider drag merge
# with each other, a typed value with none)
check_undo_redo(p_int.get, 12, 13, "Up after 12 typed")
undo(panel)
check(p_int.get() == 12, "undo of Up after 12 typed: %r" % p_int.get())
undo(panel)
check(p_int.get() == 0, "undo of 12 typed: %r" % p_int.get())
redo(panel)
redo(panel)
check(p_int.get() == 13, "redo of 12 typed and Up: %r" % p_int.get())

# Bool: a click toggles the checkbox
check_box = only(param_widgets("tBool", "AnimatedCheckBox"), "tBool checkbox")
mouse_click(check_box)
wait_idle()
check(p_bool.get() is True, "click on the checkbox: %r" % p_bool.get())
check_undo_redo(p_bool.get, False, True, "Bool")

# Choice: the menu of the combo box
combo = only(param_widgets("tChoice", "ComboBox"), "tChoice combo box")
NatronGuiTest.clearDialogLog()
NatronGuiTest.setDialogAnswers(["third"])
mouse_click(combo)  # the menu runs in the press
wait_idle()
check(p_choice.get() == 2, "choosing third in the menu: %r (dialogs %r)" % (p_choice.get(),
      NatronGuiTest.getDialogLog()))
check_undo_redo(p_choice.get, 0, 2, "Choice")

# String: type and Return
line = only(param_widgets("tString", "LineEdit"), "tString line edit")
set_field(line, "hello")
check(p_string.get() == "hello", "typed String: %r" % p_string.get())
check_undo_redo(p_string.get, "", "hello", "String")
# a second string typed and committed in the same field is its own undo step
set_field(line, "world")
check(p_string.get() == "world", "second typed String: %r" % p_string.get())
check_undo_redo(p_string.get, "hello", "world", "second String")
undo(panel)
check(p_string.get() == "hello", "undo of the second String: %r" % p_string.get())

# Double 2D: each dimension has its field
boxes = param_widgets("tDouble2D", "SpinBox")
check(len(boxes) == 2, "tDouble2D: %d spin boxes" % len(boxes))
set_field(boxes[1], "4")
check(p_2d.get()[0] == 0.0 and p_2d.get()[1] == 4.0, "typed y of Double 2D: %r" % (p_2d.get(),))
set_field(boxes[0], "-3")
check(p_2d.get()[0] == -3.0 and p_2d.get()[1] == 4.0, "typed x of Double 2D: %r" % (p_2d.get(),))
undo(panel)
check(p_2d.get()[0] == 0.0 and p_2d.get()[1] == 4.0, "undo of x of Double 2D: %r" % (p_2d.get(),))
undo(panel)
check(p_2d.get()[1] == 0.0, "undo of y of Double 2D: %r" % (p_2d.get(),))

# Color: typing in the folded field sets all the channels.
# The edit, its undo and its redo are one value change each: one "After param changed" call, which reads the new
# value of every channel. Their undo command set the channels with the changes of all but the last one blocked, but it
# called unblockValueChanges() for every channel after one blockValueChanges(): every channel was reported, the first
# calls with the channels after it not set yet, and the block counter of the parameter went negative.
color_calls = []


def onColorChanged(thisParam, thisNode, thisGroup, app, userEdited):
    if thisParam.getScriptName() == "tColor":
        color_calls.append(tuple(thisParam.getValue(i) for i in range(3)))


__main__.natronTestOnColorChanged = onColorChanged
node.getParam("onParamChanged").set("natronTestOnColorChanged")
boxes = param_widgets("tColor", "SpinBox")
if len(boxes) > 1:  # fold the channels with the dimension switch button (all equal: no question)
    switch = [w for w in param_widgets("tColor", "Button") if w.isCheckable() and w.isChecked()]
    check(len(switch) == 1, "tColor: %d checked dimension switch buttons" % len(switch))
    mouse_click(switch[0])
    wait_idle()
    boxes = param_widgets("tColor", "SpinBox")
check(len(boxes) == 1, "tColor: %d spin boxes, expected the folded field" % len(boxes))
set_field(boxes[0], "0.5")
c = p_color.get()
check(abs(c.r - 0.5) < 1e-9 and abs(c.g - 0.5) < 1e-9 and abs(c.b - 0.5) < 1e-9,
      "typed folded Color: %r" % ((c.r, c.g, c.b),))
check(color_calls == [(0.5, 0.5, 0.5)], "typed folded Color: callbacks %r" % (color_calls,))
del color_calls[:]
undo(panel)
c = p_color.get()
check((c.r, c.g, c.b) == (0.0, 0.0, 0.0), "undo of the Color: %r" % ((c.r, c.g, c.b),))
check(color_calls == [(0.0, 0.0, 0.0)], "undo of the folded Color: callbacks %r" % (color_calls,))
del color_calls[:]
redo(panel)
check(color_calls == [(0.5, 0.5, 0.5)], "redo of the folded Color: callbacks %r" % (color_calls,))
undo(panel)
# The same with an animated Color, whose edit modifies the keys at the current frame (keys at frame 1), or adds them
# (keys at frame 10 only): the undo sets the old keys back, or removes the new ones, with the old values.
for key_frame in (1, 10):
    for i in range(3):
        p_color.setValueAtTime(0.25, key_frame, i)
    wait_idle()
    del color_calls[:]
    set_field(only(param_widgets("tColor", "SpinBox"), "animated tColor spin box"), "0.5")
    what = "animated folded Color, keys at frame %d" % key_frame
    check(color_calls == [(0.5, 0.5, 0.5)], "typed %s: callbacks %r" % (what, color_calls))
    check([p_color.getNumKeys(i) for i in range(3)] == [1 if key_frame == 1 else 2] * 3,
          "typed %s: keys %r" % (what, [p_color.getNumKeys(i) for i in range(3)]))
    del color_calls[:]
    undo(panel)
    check(color_calls == [(0.25, 0.25, 0.25)], "undo of the %s: callbacks %r" % (what, color_calls))
    check([p_color.getNumKeys(i) for i in range(3)] == [1] * 3,
          "undo of the %s: keys %r" % (what, [p_color.getNumKeys(i) for i in range(3)]))
    del color_calls[:]
    redo(panel)
    check(color_calls == [(0.5, 0.5, 0.5)], "redo of the %s: callbacks %r" % (what, color_calls))
    undo(panel)
    for i in range(3):
        p_color.removeAnimation(i)
    wait_idle()
node.getParam("onParamChanged").set("")

# File: type a path and Return
line = only(param_widgets("tFile", "LineEdit"), "tFile line edit")
set_field(line, "/tmp/some/file.png")
check(p_file.get() == "/tmp/some/file.png", "typed File: %r" % p_file.get())
undo(panel)
check(p_file.get() == "", "undo of the File: %r" % p_file.get())
# File, Output file and Path: two paths typed in a row, each with Return, are two undo steps
for param, kind in ((p_file, "File"), (p_output, "Output file"), (p_path, "Path")):
    line = only(param_widgets(param.getScriptName(), "LineEdit"), "%s line edit" % param.getScriptName())
    set_field(line, "/tmp/first")
    set_field(line, "/tmp/second")
    check(param.get() == "/tmp/second", "%s: two typed paths: %r" % (kind, param.get()))
    undo(panel)
    check(param.get() == "/tmp/first", "%s: undo of the second typed path: %r" % (kind, param.get()))
    undo(panel)
    check(param.get() == "", "%s: undo of the first typed path: %r" % (kind, param.get()))

# A multi-path table: two paths typed in a row in the same cell, each with Return, are two undo steps
view = only(param_widgets("tPaths", "TableView"), "tPaths table")


def edit_cell(text):
    """Edit the path of the first row as the user does (the editor of the cell, the text, Return)."""
    index = view.model().index(0, 1)
    view.setCurrentIndex(index)
    view.edit(index)
    wait_idle()
    editors = [w for w in view.findChildren(QtWidgets.QLineEdit) if w.isVisible()]
    check(len(editors) == 1, "the editor of the tPaths cell: %d line edits" % len(editors))
    editors[0].selectAll()
    type_text(editors[0], text)
    press_key(editors[0], "Return")
    wait_idle()


edit_cell("/tmp/first")
edit_cell("/tmp/second")
check("/tmp/second" in p_paths.get(), "Paths: two typed paths: %r" % p_paths.get())
undo(panel)
check("/tmp/first" in p_paths.get(), "Paths: undo of the second typed path: %r" % p_paths.get())
undo(panel)
check("/tmp/a0" in p_paths.get(), "Paths: undo of the first typed path: %r" % p_paths.get())
# two rows removed in a row with the Remove button are two undo steps too
container = view.parentWidget()  # the table and its Add, Remove and Edit buttons
remove = [b for b in container.findChildren(QtWidgets.QPushButton) if b.text() == "Remove"]
check(len(remove) == 1,
      "the Remove button of tPaths: %r" % [b.text() for b in container.findChildren(QtWidgets.QPushButton)])
for removed in ("/tmp/b0", "/tmp/c0"):
    view.selectionModel().select(view.model().index(1, 0), QtCore.QItemSelectionModel.ClearAndSelect |
                                 QtCore.QItemSelectionModel.Rows)  # the second row
    wait_idle()
    mouse_click(remove[0])
    wait_idle()
    check(removed not in p_paths.get(), "Paths: %s removed: %r" % (removed, p_paths.get()))
undo(panel)
check("/tmp/c0" in p_paths.get() and "/tmp/b0" not in p_paths.get(),
      "Paths: undo of the second removed row: %r" % p_paths.get())
undo(panel)
check("/tmp/b0" in p_paths.get(), "Paths: undo of the first removed row: %r" % p_paths.get())

# Button: a click runs the node's "After param changed" callback, for the button, as a user edit
calls = []


def onParamChanged(thisParam, thisNode, thisGroup, app, userEdited):
    calls.append((thisParam.getScriptName(), userEdited))


__main__.natronTestOnParamChanged = onParamChanged
node.getParam("onParamChanged").set("natronTestOnParamChanged")
buttons = [w for w in param_widgets("tButton") if isinstance(w, QtWidgets.QAbstractButton)]
check(len(buttons) == 1, "tButton: buttons %r" % [w.metaObject().className() for w in param_widgets("tButton")])
buttons[0].click()
wait_idle()
check(("tButton", True) in calls, "the button did not run the callback: %r" % calls)
node.getParam("onParamChanged").set("")

# Group: a click on its title folds it (its parameters are hidden), another one unfolds it
check(len(param_widgets("tInGroup", "SpinBox")) == 1, "the parameter of the open group is not shown")
title = only(param_widgets("tGroup", "GroupBoxLabel"), "the title of the group")
mouse_click(title)
wait_idle()
check(param_widgets("tInGroup", "SpinBox") == [], "the parameter of the folded group is still shown")
mouse_click(title)
wait_idle()
check(len(param_widgets("tInGroup", "SpinBox")) == 1, "the parameter of the unfolded group is not shown")

# Pages: the parameters of the other page are shown when its tab is clicked
check(param_widgets("tOnPage2", "SpinBox") == [], "a parameter of the Second page is shown on the User page")
click_page(node, "Second")
check(param_widgets("tDouble", "SpinBox") == [], "a parameter of the User page is shown on the Second page")
box = only(param_widgets("tOnPage2", "SpinBox"), "tOnPage2 field")
set_field(box, "3")
check(p_page2.get() == 3, "typed on the Second page: %r" % p_page2.get())
click_page(node, "User")
check(len(param_widgets("tDouble", "SpinBox")) == 1, "back to the User page")
