"""The screenshots of devel/groups.rst, but those of the exported PyPlug (see shots_groups_pyplug.py).

The script builds a group whose Blur size is driven by a user parameter of the group, then exports it as a
PyPlug, org.example.MyBlurGroup, into OUT/pyplugs, for shots_groups_pyplug.py. See docshots.py for how to run it.
"""

import os

import NatronGuiTest
from docshots import (
    OUT,
    QtCore,
    QtWidgets,
    grab,
    grab_menu_over,
    grab_nodes,
    grab_window_answer,
    log,
    montage,
    natron,
    nodes_image,
    nodes_rect,
    panel,
    save_image,
    set_window_size,
)
from natrontest import (
    check,
    click_page,
    find_widgets,
    mouse_click,
    param_widgets,
    show_tab,
    top_level_widgets,
    viewer_node,
    wait_idle,
)


app = natron.getGuiInstance(0)
set_window_size(1280, 1100)
viewer = viewer_node(app)
source = app.createNode("net.sf.openfx.CheckerBoardPlugin")
source.setPosition(0, 0)
group = app.createNode("fr.inria.built-in.Group")
group.setScriptName("MyBlurGroup")
group.setLabel("MyBlurGroup")
group.setPosition(0, 200)
group.connectInput(0, source)
viewer.connectInput(0, group)
viewer.setPosition(15, 400)
wait_idle()

# inside the group: Input1 -> Blur -> Output1, and a second input, renamed Mask, for the mask of the Blur
inner = {n.getPluginID(): n for n in group.getChildren()}
group_input = inner["fr.inria.built-in.Input"]
output = inner["fr.inria.built-in.Output"]
blur = app.createNode("net.sf.cimg.CImgBlur", -1, group)
check(blur is not None, "no CImgBlur (openfx-misc)")
mask = app.createNode("fr.inria.built-in.Input", -1, group)
mask.setScriptName("Mask")
mask.getParam("isMask").setValue(True)
group_input.setLabel("Source")
group_input.setPosition(0, 0)
blur.setPosition(0, 150)
mask.setPosition(250, 150)
output.setPosition(0, 300)
blur.connectInput(0, group_input)
for i in range(blur.getMaxInputCount()):
    if blur.getInputLabel(i) == "Mask":
        blur.connectInput(i, mask)
output.connectInput(0, blur)
wait_idle()

# the graph of the project and the graph of the group
group_panel = panel(group)
root = nodes_image([source, group, viewer])
grab_nodes([source, group, viewer], "inputLabels.png")
graphs = find_widgets(lambda w: w.metaObject().className() == "Natron::NodeGraph" and w.objectName() == "MyBlurGroup")
check(graphs, "no node graph for MyBlurGroup")
# the button of the group's settings panel that shows its graph, in a tab of the project graph's pane
enter = [b for b in group_panel.findChildren(QtWidgets.QAbstractButton) if "underlying node graph" in b.toolTip()]
check(enter, "no button to show the graph of MyBlurGroup")
enter[0].click()
wait_idle()
show_tab("MyBlurGroup")
inner_graph = graphs[0]
inner_graph.setObjectName("MyBlurGroup_shots")
inner_image = nodes_image([group_input, blur, mask, output], graph=inner_graph)
save_image(montage([root, inner_image], ["Node Graph", "MyBlurGroup"]), "subGroups.png")

# Settings and presets > Manage user parameters... > Add..., before the group has user parameters
group_panel = panel(group)
settings_buttons = [w for w in group_panel.findChildren(QtWidgets.QWidget)
                    if w.isVisible() and "Settings and presets" in w.toolTip()]
check(settings_buttons, "no Settings and presets button")


def add_dialog(window):
    """Fills the name and the label of the new parameter in the Add Parameter dialog window."""
    edits = [w for w in window.findChildren(QtWidgets.QLineEdit) if w.isVisible()]
    edits[0].setText("blurSize")
    edits[1].setText("Blur size")


def add_page(title, text, class_name):
    """Answers the Add Page dialog (its window has the title title) with the page user, labelled User."""
    window = [w for w in top_level_widgets() if w.isVisible() and w.windowTitle() == title][-1]
    edits = [w for w in window.findChildren(QtWidgets.QLineEdit) if w.isVisible()]
    check(len(edits) >= 2, "the fields of %s: %r" % (title, [e.objectName() for e in edits]))
    edits[0].setText("user")
    edits[1].setText("User")
    return "ok"


def manage_dialog(title, text, class_name):
    """Saves the Manage User Parameters dialog, adds the Blur size parameter with Add... (saving the Add
    Parameter dialog) and closes it."""
    dialog = QtWidgets.QApplication.activeModalWidget()
    QtCore.QCoreApplication.processEvents()
    save_image(dialog.grab(), "addUserParams.png")
    add = [b for b in dialog.findChildren(QtWidgets.QPushButton) if b.text().replace("&", "") == "Add..."]
    check(add, "no Add... button")
    # the group has no user page yet: Add... says so, then asks for one (the Add Page dialog), then for the parameter
    NatronGuiTest.setDialogAnswers(["ok", add_page,
                                    grab_window_answer("addNewParamDialog.png", "ok", before=add_dialog)])
    mouse_click(add[0])
    QtCore.QCoreApplication.processEvents()
    close = [b for b in dialog.findChildren(QtWidgets.QPushButton) if b.text().replace("&", "") == "Close"]
    mouse_click(close[0])
    return None


grab_menu_over(group_panel, settings_buttons[0], "manageUserParams.png", answer="Manage user parameters...",
               then=[manage_dialog])
log("dialogs: %r" % NatronGuiTest.getDialogLog())

# the user parameter that the dialog made (an Integer), and the expression of the Blur size
blur_size = group.getParam("blurSize")
check(blur_size is not None, "the dialog did not add blurSize: %r" % [q.getScriptName() for q in group.getParams()])
blur_size.setHelp("The size of the blur of this group.")
blur_size.setMinimum(0)
blur_size.setDisplayMinimum(0)
blur_size.setDisplayMaximum(100)
blur_size.setDefaultValue(16)
blur_size.setValue(16)
group.refreshUserParamsGUI()
size = blur.getParam("size")
for d in range(size.getNumDimensions()):
    size.setExpression("thisGroup.blurSize.get()", False, d)
wait_idle()

# the E indicator of the Blur node, which has an expression
grab(inner_graph, "exprIndicator.png", nodes_rect(inner_graph, [blur], 30))

# the User page of the group
click_page(group, "User")
grab(group_panel, "userPage.png")

# the expression of the Blur size: its dialog (Edit expression... in the menu of the field), the panel of the Blur
blur_panel = panel(blur, "MyBlurGroup_shots")
fields = [w for w in param_widgets("size") if w.metaObject().className().endswith("SpinBox")]
check(fields, "no field for the Blur size")


def edit_expression(title, text, class_name):
    """Chooses the Edit expression... item of the parameter's right-click menu."""
    menu = QtWidgets.QApplication.activePopupWidget()
    items = [a.text().replace("&", "") for a in menu.actions() if a.text().startswith("Edit expression")]
    check(items, "no Edit expression item: %r" % [a.text() for a in menu.actions()])
    return items[0]


NatronGuiTest.setDialogAnswers([edit_expression])
# Natron opens this menu on customContextMenuRequested, which the window system sends on a right click
fields[0].customContextMenuRequested.emit(QtCore.QPoint(5, 5))
wait_idle()
NatronGuiTest.setDialogAnswers([])
# the expression dialog is not modal
dialogs = [w for w in QtWidgets.QApplication.topLevelWidgets() if isinstance(w, QtWidgets.QDialog) and w.isVisible()]
check(len(dialogs) == 1, "the expression dialog: %r" % [d.windowTitle() for d in dialogs])
save_image(dialogs[0].grab(), "blurExpression.png")
dialogs[0].reject()
wait_idle()
grab(blur_panel, "settingsPanelExpression.png")

# Export as PyPlug, for shots_groups_pyplug.py
pyplugs = os.path.join(OUT, "pyplugs")
os.makedirs(pyplugs, exist_ok=True)


def fill_export(_title, _text, class_name):
    """Fills the Export as PyPlug dialog (the field right of each label) and accepts it."""
    dialog = QtWidgets.QApplication.activeModalWidget()
    layout = dialog.layout()
    rows = {}
    for i in range(layout.count()):
        widget = layout.itemAt(i).widget()
        row, column = layout.getItemPosition(i)[:2]
        if column == 0 and widget is not None and hasattr(widget, "text"):
            rows[widget.text()] = row
    values = {"Unique ID": "org.example.MyBlurGroup", "Label": "MyBlurGroup", "Grouping": "Other",
              "Directory": pyplugs}
    check(set(values) <= set(rows), "the fields of the Export dialog: %r" % sorted(rows))
    for label, value in values.items():
        layout.itemAtPosition(rows[label], 1).widget().setText(value)
    return "ok"


NatronGuiTest.setDialogAnswers([fill_export, "no"])
group.getParam("exportAsPyPlug").trigger()
wait_idle()
NatronGuiTest.setDialogAnswers([])
check(os.path.isfile(os.path.join(pyplugs, "MyBlurGroup.py")), "the PyPlug was not written")
log("dialogs: %r" % NatronGuiTest.getDialogLog())
