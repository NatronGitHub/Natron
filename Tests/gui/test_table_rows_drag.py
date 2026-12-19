# #2857: the rows of a single-column parameter table (the Views list of the Project Settings) move by drag and drop.
# A row dragged onto another one goes above it if dropped on the upper half of that row, below it if dropped on the
# lower half, and at the end if dropped below the last row. The parameter gets the new order as one undo step of the
# panel, and the panel's Undo and Redo give the old and the new order back. A row dropped just above or below
# itself stays where it is. Several selected rows move together, also when dropped next to one of them. The table
# used to refuse every drop (its model supported no move). The tables of several columns (Default Layers) keep
# their order. Remove removes the selected rows, also when the selection has gaps or was made out of order (it
# removed the rows that followed the first selected one). A reorder, then the removal of a view, are undone one
# after the other, with a JoinViews node and a OneView node that keep their views.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def panel_table(param_name):
    """The table of a parameter of the Project Settings panel, its viewport named so that NatronGuiTest.penEvent()
    can target it."""
    table = project_table(param_name)
    table.viewport().setObjectName("natronTestTable")
    return table


def drag_rows(table, row, y):
    """Press on the row row, drag it (and the other selected rows) to the viewport's y, and drop it there."""
    src = table.visualRect(table.model().index(row, 0))
    x = src.center().x()
    sy = src.center().y()
    NatronGuiTest.penEvent("natronTestTable", "move", x, sy, button="none")
    NatronGuiTest.penEvent("natronTestTable", "press", x, sy, button="left")
    for i in range(1, 6):
        NatronGuiTest.penEvent("natronTestTable", "move", x + 4 * i, sy, button="none")  # starts the drag
    NatronGuiTest.penEvent("natronTestTable", "move", x, y, button="none")
    NatronGuiTest.penEvent("natronTestTable", "release", x, y, button="left")
    wait_idle()


def drag_row(table, row, target_row, where):
    """Drag the row row onto the row target_row: near its top edge ("top"), on the upper or lower half of its middle
    ("upper", "lower"), near its bottom edge ("bottom")."""
    dst = table.visualRect(table.model().index(target_row, 0))
    y = {"top": dst.top() + 1, "upper": dst.center().y() - 2, "lower": dst.center().y() + 2,
         "bottom": dst.bottom() - 1}[where]
    drag_rows(table, row, y)


def shown_rows(table):
    model = table.model()
    return [tuple(model.data(model.index(r, c)) for c in range(model.columnCount())) for r in range(model.rowCount())]


def views_list(*names):
    return "".join("<Name>%s</Name>" % name for name in names)


def check_views(names, what):
    check(views.getValue() == views_list(*names), "%s: the Views list is %r" % (what, views.getValue()))
    check(list(app.getViewNames()) == list(names), "%s: the project's views are %r" % (what, list(app.getViewNames())))
    rows = shown_rows(panel_table("viewsList"))
    check(rows == [(name,) for name in names], "%s: the table shows %r" % (what, rows))


def undo():
    project_panel_button("Undo the last change").click()
    wait_idle()


def redo():
    project_panel_button("Redo the last change").click()
    wait_idle()


views = app.getProjectParam("viewsList")
views.setValue(views_list("Left", "Right", "Center"))
wait_idle()
show_project_page("Views")
check_views(["Left", "Right", "Center"], "at the start")

# Center dropped above Left: the first view, one undo step
drag_row(panel_table("viewsList"), 2, 0, "top")
check_views(["Center", "Left", "Right"], "Center dropped above Left")

# one undo step: the panel's Undo gives the old order back, its Redo the new one
undo()
check_views(["Left", "Right", "Center"], "the undo of the drop")
redo()
check_views(["Center", "Left", "Right"], "the redo of the drop")

# Center dropped below Right: the last view again
drag_row(panel_table("viewsList"), 0, 2, "bottom")
check_views(["Left", "Right", "Center"], "Center dropped below Right")

# Right dropped just above itself, then just below itself: it stays, and no undo step
drag_row(panel_table("viewsList"), 1, 1, "top")
check_views(["Left", "Right", "Center"], "Right dropped above itself")
drag_row(panel_table("viewsList"), 1, 1, "bottom")
check_views(["Left", "Right", "Center"], "Right dropped below itself")
undo()  # the drop of Center below Right, not a drop on Right
check_views(["Center", "Left", "Right"], "the undo after the drops on the dragged row")
redo()

# dropped on the middle of a row: above it on its upper half, below it on its lower half
drag_row(panel_table("viewsList"), 0, 2, "upper")
check_views(["Right", "Left", "Center"], "Left dropped on the upper half of Center")
drag_row(panel_table("viewsList"), 0, 2, "lower")
check_views(["Left", "Center", "Right"], "Right dropped on the lower half of Center")

# dropped below the last row: the last view
table = panel_table("viewsList")
last = table.visualRect(table.model().index(2, 0))
check(last.bottom() + 10 < table.viewport().height(), "no room below the last row of the Views table")
drag_rows(table, 0, last.bottom() + 10)
check_views(["Center", "Right", "Left"], "Left dropped below the last row")

# several rows: they move together; contiguous rows dropped next to themselves stay; rows that are not contiguous
# dropped next to one of them move next to it
table = panel_table("viewsList")
selection = table.selectionModel()
model = table.model()
flags = QtCore.QItemSelectionModel.Select | QtCore.QItemSelectionModel.Rows
selection.clearSelection()
selection.select(model.index(0, 0), flags)
selection.select(model.index(2, 0), flags)
drag_row(table, 2, 1, "top")  # a press on a selected row keeps the selection
check_views(["Center", "Left", "Right"], "Center and Left dropped above Right")
undo()
check_views(["Center", "Right", "Left"], "the undo of the drop of two rows")
table = panel_table("viewsList")
selection = table.selectionModel()
model = table.model()
selection.clearSelection()
selection.select(model.index(0, 0), flags)
selection.select(model.index(1, 0), flags)
drag_row(table, 0, 2, "bottom")
check_views(["Left", "Center", "Right"], "Center and Right dropped below Left")
selection = panel_table("viewsList").selectionModel()
model = panel_table("viewsList").model()
selection.clearSelection()
selection.select(model.index(1, 0), flags)
selection.select(model.index(2, 0), flags)
drag_row(panel_table("viewsList"), 1, 1, "lower")  # contiguous, next to themselves: they stay
check_views(["Left", "Center", "Right"], "Center and Right dropped on the lower half of Center")
selection = panel_table("viewsList").selectionModel()
model = panel_table("viewsList").model()
selection.clearSelection()
selection.select(model.index(0, 0), flags)
selection.select(model.index(2, 0), flags)
drag_row(panel_table("viewsList"), 0, 0, "lower")  # not contiguous: Right goes next to Left
check_views(["Left", "Right", "Center"], "Left and Right dropped on the lower half of Left")

def select_rows(rows):
    """Select the rows of the Views table, in that order."""
    table = panel_table("viewsList")
    selection = table.selectionModel()
    selection.clearSelection()
    for row in rows:
        selection.select(table.model().index(row, 0), flags)
    wait_idle()


def click_remove():
    project_panel_button("Remove", visible_only=True).click()
    wait_idle()


# Remove of two rows with a gap, selected from the last one: those two rows go, one undo step
views.setValue(views_list("Left", "Right", "Center"))
wait_idle()
select_rows([2, 0])
click_remove()
check_views(["Right"], "Remove of Center and Left")
undo()
check_views(["Left", "Right", "Center"], "the undo of the Remove of Center and Left")

# a reorder, then a removal, each undone, with nodes on the views
join = app.createNode("fr.inria.built-in.JoinViews")
dots = {}
for i in range(join.getMaxInputCount()):
    dots[join.getInputLabel(i)] = app.createNode("fr.inria.built-in.Dot")
    check(join.connectInput(i, dots[join.getInputLabel(i)]), "cannot connect %s" % join.getInputLabel(i))
one = app.createNode("fr.inria.built-in.OneView")
one.getParam("view").setValue(0)  # Left
wait_idle()
show_project_page("Views")


def check_nodes(what):
    for i in range(join.getMaxInputCount()):
        label = join.getInputLabel(i)
        check(same_node(join.getInput(i), dots[label]), "%s: JoinViews' %s input" % (what, label))
    one_view = one.getParam("view")
    check(one_view.getOption(one_view.getValue()) == "Left",
          "%s: OneView is on %r" % (what, one_view.getOption(one_view.getValue())))


select_rows([1])
drag_row(panel_table("viewsList"), 1, 0, "top")
check_views(["Right", "Left", "Center"], "Right dropped above Left")
check_nodes("after the reorder")
select_rows([1])
click_remove()
check_views(["Right", "Center"], "Remove of Left after the reorder")
check(join.getMaxInputCount() == 2, "JoinViews has %d inputs for 2 views" % join.getMaxInputCount())
one_view = one.getParam("view")
check(one_view.getOption(one_view.getValue()) == "Right", "OneView after Left was removed: %r"
      % one_view.getOption(one_view.getValue()))
undo()
check_views(["Right", "Left", "Center"], "the undo of the Remove of Left")
check_nodes("after the undo of the Remove of Left")
undo()
check_views(["Left", "Right", "Center"], "the undo of the reorder")
check_nodes("after the undo of the reorder")

# a table of several columns: its rows don't move
panel_table("viewsList").viewport().setObjectName("")  # penEvent() targets the viewport of Default Layers
show_project_page("Layers")
layers = panel_table("defaultLayers")
before = shown_rows(layers)
check(len(before) >= 2 and len(before[0]) >= 2, "the Default Layers table: %r" % before)
drag_row(layers, 0, 1, "bottom")
check(shown_rows(panel_table("defaultLayers")) == before,
      "a row of Default Layers dragged below the next one: %r" % shown_rows(panel_table("defaultLayers")))
print("views table drag OK")
views.setValue(views_list("Main"))
