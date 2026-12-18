# The edits of the Views list and of the Default Layers list of the Project Settings panel are undo steps of the
# panel: a row added with Add..., a cell edited in the table and a row removed with Remove are each undone by the
# panel's Undo button and redone by its Redo button. Both parameters don't evaluate on change, which made them
# not undoable (KnobHelper::getCanUndo()): the panel applied each edit and dropped its undo step.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def in_project_panel(w):
    """Whether w is in the Project Settings panel (a Natron::DockablePanel; node panels are NodeSettingsPanels)."""
    while w is not None:
        if w.metaObject().className() == "Natron::DockablePanel":
            return True
        w = w.parentWidget()
    return False


def panel_button(text, visible_only=False):
    """The button of the Project Settings panel with that tooltip or text (Natron::Button has no Q_OBJECT)."""
    buttons = find_widgets(lambda w: w.metaObject().className() == "QPushButton" and in_project_panel(w)
                           and (text in w.toolTip() or w.text() == text) and (w.isVisible() or not visible_only))
    check(len(buttons) == 1, "%d buttons \"%s\" in the Project Settings panel" % (len(buttons), text))
    return buttons[0]


def show_page(label):
    """Show a page of the Project Settings panel (S in the Node Graph opens the panel)."""
    NatronGuiTest.sendKey("NodeGraph", "S")
    wait_idle()
    bars = find_widgets(lambda w: w.metaObject().className() == "QTabBar" and w.isVisible() and in_project_panel(w))
    check(len(bars) >= 1, "no pages in the Project Settings panel")
    bar = bars[0]
    labels = [bar.tabText(i) for i in range(bar.count())]
    check(label in labels, "no %s page in the Project Settings panel: %r" % (label, labels))
    center = bar.tabRect(labels.index(label)).center()
    mouse_click(bar, center.x(), center.y())
    wait_idle()


def table_of(param_name):
    tables = [w for w in param_widgets(param_name, "TableView") if in_project_panel(w)]
    check(len(tables) == 1, "%d tables for %s" % (len(tables), param_name))
    return tables[0]


def click(text):
    panel_button(text, visible_only=True).click()
    wait_idle()


def check_undo_redo(value, before, after, what):
    """The panel's Undo gives before back, its Redo after (value(): the value of the parameter)."""
    check(value() == after, "%s: %r" % (what, value()))
    click("Undo the last change")
    check(value() == before, "the undo of %s: %r instead of %r" % (what, value(), before))
    click("Redo the last change")
    check(value() == after, "the redo of %s: %r instead of %r" % (what, value(), after))


def edit_cell(param_name, row, text):
    """Commit text in the first cell of row, as the table's editor does (it sets the model's data)."""
    table = table_of(param_name)
    model = table.model()
    check(model.setData(model.index(row, 0), text, QtCore.Qt.EditRole), "setData() failed on %s" % param_name)
    wait_idle()


def select_row(param_name, row):
    table = table_of(param_name)
    table.selectionModel().select(table.model().index(row, 0),
                                  QtCore.QItemSelectionModel.ClearAndSelect | QtCore.QItemSelectionModel.Rows)
    wait_idle()


def run_checks_on(value, param_name, add_answers):
    """Add..., an edited cell and Remove on the table of the parameter param_name, each undone and redone."""
    v0 = value()
    NatronGuiTest.setDialogAnswers(add_answers)
    click("Add...")
    v1 = value()
    check(v1 != v0, "Add... did not change %s" % param_name)
    check_undo_redo(value, v0, v1, "Add... on %s" % param_name)

    rows = table_of(param_name).model().rowCount()
    edit_cell(param_name, rows - 1, "Edited")
    v2 = value()
    check(v2 != v1 and "Edited" in str(v2), "the edited cell did not change %s: %r" % (param_name, v2))
    check_undo_redo(value, v1, v2, "the edited cell of %s" % param_name)

    select_row(param_name, rows - 1)
    click("Remove")
    v3 = value()
    check(v3 == v0, "Remove of the added row of %s: %r instead of %r" % (param_name, v3, v0))
    check_undo_redo(value, v2, v3, "Remove on %s" % param_name)


def fill_new_layer(title, text, class_name):
    """The New Layer dialog: a name, the RGBA channels (its Set RGBA button), OK."""
    dialog = QtWidgets.QApplication.activeModalWidget()
    check(dialog is not None, "no modal dialog for %r" % title)
    edits = [w for w in dialog.findChildren(QtWidgets.QLineEdit) if w.isVisible()]
    check(len(edits) >= 1, "no fields in the New Layer dialog")
    edits[0].setText("added")  # the layer name, the first field
    buttons = [b for b in dialog.findChildren(QtWidgets.QPushButton) if b.text() == "Set RGBA"]
    check(len(buttons) == 1, "no Set RGBA button in the New Layer dialog")
    buttons[0].click()
    return "ok"


def shown_rows(param_name):
    """The rows of the table of a parameter, which shows its value (KnobGuiTable::updateGUI())."""
    model = table_of(param_name).model()
    return [tuple(model.data(model.index(r, c)) for c in range(model.columnCount()))
            for r in range(model.rowCount())]


views = app.getProjectParam("viewsList")
check(views is not None, "no viewsList project parameter")

show_page("Views")
run_checks_on(views.getValue, "viewsList", [])  # a single-column list: Add... adds a row without a dialog
# the Default Layers list has no Python parameter (a KnobLayers): its table shows its value
show_page("Layers")
run_checks_on(lambda: shown_rows("defaultLayers"), "defaultLayers", [fill_new_layer])
print("project tables undo OK")
