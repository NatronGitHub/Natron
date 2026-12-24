# Manage User Parameters: "Edit..." on a group parameter edits it, and the group keeps the parameters in it, in their
# order, with their values and expressions, and its own place (#129, https://github.com/NatronGitHub/Natron/issues/129):
# "Edit..." was disabled for groups, and replacing a group deleted the parameters in it.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

require_plugin(GENERATOR)
node = app.createNode(GENERATOR)
check(node is not None, "createNode(%s) failed" % GENERATOR)


def double(name, value):
    param = node.createDoubleParam(name, name)
    param.setValue(value)
    return param


# grp holds c_b, c_a and c_c, in that order; c_a reads c_b, and outside, after the group, reads c_c.
group = node.createGroupParam("grp", "Old label")
group.setHelp("Old tooltip")
for name, value in (("c_b", 0.25), ("c_a", 0.0), ("c_c", 0.5)):
    group.addParam(double(name, value))
check(node.getParam("c_a").setExpression("thisNode.c_b.get() + 1", False), "setExpression(c_a) failed")
outside = double("outside", 0.0)
check(outside.setExpression("thisNode.c_c.get() * 2", False), "setExpression(outside) failed")
# A group that a script put in another group, after a sibling: outer holds sib, then inner, which holds deep.
outer = node.createGroupParam("outer", "Outer")
outer.addParam(double("sib", 0.0))
inner = node.createGroupParam("inner", "Old inner")
outer.addParam(inner)
inner.addParam(double("deep", 0.75))
# A group with an alias: the dialog makes the new group with createDuplicateOnHolder() from its alias, src of node2.
alias_group = node.createGroupParam("agrp", "Old alias")
alias_group.addParam(double("ac", 0.125))
node2 = app.createNode(GENERATOR)
check(node2 is not None, "createNode(%s) failed" % GENERATOR)
check(alias_group.setAsAlias(node2.createGroupParam("src", "Source")), "setAsAlias() failed")
node2.refreshUserParamsGUI()
# A second user page, after the User page (the second item of the dialog's Page menu), with one parameter.
page2 = node.createPageParam("page2", "Page 2")
page2.addParam(double("p2x", 0.0))
node.refreshUserParamsGUI()
open_settings_panel(node)
panel = settings_panel(node)


def open_groups(*names):
    """Shows the page of the user parameters and opens the groups names, where their parameters are shown."""
    click_page(node, "User")
    for name in names:
        node.getParam(name).setOpened(True)
    wait_idle()


def row_y(name):
    """The vertical position, in the settings panel, of the field of the parameter name (in an open group)."""
    widgets = param_widgets(name, "SpinBox")
    check(widgets, "no field for the parameter %s" % name)
    return widgets[0].mapTo(panel, QtCore.QPoint(0, 0)).y()


def check_parent(name, parent_name):
    param = node.getParam(name)
    check(param is not None, "the parameter %s is gone" % name)
    parent = param.getParent()
    check(parent is not None and parent.getScriptName() == parent_name,
          "the parent of %s: %r" % (name, parent.getScriptName() if parent else None))


def edit(param_name, change):
    """Manage User Parameters: select param_name, click "Edit...", apply change(dialog) to the parameter dialog and
    click OK there, then close Manage User Parameters."""
    failures = []

    def manage(title, text, className):
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "the Manage User Parameters dialog is not modal")

        def click_edit():
            try:
                # find_widgets() and tree_rows(): no stale wrapper of an earlier dialog or of a QTreeWidgetItem
                trees = find_widgets(lambda w: isinstance(w, QtWidgets.QTreeWidget) and dialog.isAncestorOf(w))
                if len(trees) != 1:
                    failures.append("%d trees in the Manage User Parameters dialog" % len(trees))
                    return
                # an alias is listed as "name (alias of node.param)"
                rows = [index for text, index in tree_rows(trees[0])
                        if text == param_name or text.startswith(param_name + " (alias of ")]
                if len(rows) != 1:
                    failures.append("%d items %s in the tree" % (len(rows), param_name))
                    return
                trees[0].setCurrentIndex(rows[0])
                buttons = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and w.text() == "Edit..."
                                       and dialog.isAncestorOf(w))
                if len(buttons) != 1 or not buttons[0].isEnabled():
                    failures.append("Edit... is disabled for the group parameter %s" % param_name)
                    return
                buttons[0].click()  # runs the parameter dialog (edit_dialog)
            finally:
                dialog.accept()

        QtCore.QTimer.singleShot(0, click_edit)
        return None

    def edit_dialog(title, text, className):
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "the parameter dialog is not modal")
        change(dialog)
        return "ok"

    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([manage, edit_dialog])
    check(QtCore.QMetaObject.invokeMethod(panel, "onManageUserParametersActionTriggered"),
          "onManageUserParametersActionTriggered() failed")
    wait_idle()
    check(not failures, "; ".join(failures))
    log = NatronGuiTest.getDialogLog()
    check([entry["answer"] for entry in log] == ["handler", "ok"], "dialog log for %s: %r" % (param_name, log))


_kept = []


def keep_alive(obj):
    """Keeps obj until Natron exits (a QObject whose signal a dialog may still use)."""
    _kept.append(obj)
    return obj


class MenuSelector(QtCore.QObject):
    """Calls the setCurrentIndex(int) slot of a ComboBox, which has no Python bindings."""
    select = QtCore.Signal(int)

    def __init__(self, widget):
        super(MenuSelector, self).__init__()
        check(QtCore.QObject.connect(self, QtCore.SIGNAL("select(int)"), widget, QtCore.SLOT("setCurrentIndex(int)")),
              "cannot connect to ComboBox::setCurrentIndex(int)")


def line_edit(dialog, text):
    fields = [w for w in dialog.findChildren(QtWidgets.QLineEdit) if w.text() == text]
    check(len(fields) == 1, "%d fields with the text %r" % (len(fields), text))
    return fields[0]


def new_label_and_tooltip(dialog):
    line_edit(dialog, "Old label").setText("New label")
    tooltips = [w for w in dialog.findChildren(QtWidgets.QTextEdit) if w.toPlainText() == "Old tooltip"]
    check(len(tooltips) == 1, "%d tooltip fields with the group's tooltip" % len(tooltips))
    tooltips[0].setPlainText("New tooltip")


def group_as_tab(dialog):
    """Check "Group As Tab", the check box whose tooltip says that the group will be a tab (find_widgets() keeps the
    wrappers alive, see natrontest.py)."""
    boxes = find_widgets(lambda w: isinstance(w, QtWidgets.QCheckBox) and w.isVisible()
                         and "the group will be a tab" in w.toolTip() and dialog.isAncestorOf(w))
    check(len(boxes) == 1, "%d Group As Tab check boxes" % len(boxes))
    check(not boxes[0].isChecked(), "Group As Tab is already checked")
    boxes[0].setChecked(True)


# 1. A new label and tooltip: the parameters stay in the group, in their order, with their values and expressions.
edit("grp", new_label_and_tooltip)
group = node.getParam("grp")
check(group is not None, "the group grp is gone")
check(group.getLabel() == "New label", "the label of the group: %r" % group.getLabel())
check(group.getHelp() == "New tooltip", "the tooltip of the group: %r" % group.getHelp())
for name in ("c_b", "c_a", "c_c"):
    check_parent(name, "grp")
open_groups("grp")
rows = [row_y(name) for name in ("c_b", "c_a", "c_c", "outside")]
check(rows == sorted(rows) and len(set(rows)) == len(rows),
      "the rows of c_b, c_a, c_c and outside are at %r, not in that order" % rows)
check(node.getParam("c_b").getValue() == 0.25, "the value of c_b: %r" % node.getParam("c_b").getValue())
check(node.getParam("c_a").getExpression(0)[0] == "thisNode.c_b.get() + 1",
      "the expression of c_a: %r" % (node.getParam("c_a").getExpression(0),))
node.getParam("c_b").setValue(2.0)
check(node.getParam("c_a").getValue() == 3.0, "c_a = c_b + 1 gives %r" % node.getParam("c_a").getValue())
node.getParam("c_c").setValue(5.0)
check(node.getParam("outside").getValue() == 10.0, "outside = c_c * 2 gives %r" % node.getParam("outside").getValue())

# 2. A group in a group: it stays there, after its sibling, with the parameter in it.
edit("inner", lambda dialog: line_edit(dialog, "Old inner").setText("New inner"))
check(node.getParam("inner").getLabel() == "New inner", "the label of inner: %r" % node.getParam("inner").getLabel())
check_parent("inner", "outer")
check_parent("sib", "outer")
check_parent("deep", "inner")
open_groups("outer", "inner")
check(row_y("sib") < row_y("deep"), "inner is no longer after sib in outer")
check(node.getParam("deep").getValue() == 0.75, "the value of deep: %r" % node.getParam("deep").getValue())

# 3. "Group As Tab": the group becomes a tab, with its parameters.
edit("grp", group_as_tab)
tabs = [w for w in panel.findChildren(QtWidgets.QTabWidget) if "New label" in [w.tabText(i) for i in range(w.count())]]
check(len(tabs) == 1, "%d tab widgets with a tab New label" % len(tabs))
for name in ("c_b", "c_a", "c_c"):
    check_parent(name, "grp")
check(node.getParam("c_a").getValue() == 3.0, "c_a after Group As Tab: %r" % node.getParam("c_a").getValue())

# 4. A group with an alias: the parameters go into the new group too.
edit("agrp", lambda dialog: line_edit(dialog, "Old alias").setText("New alias"))
check(node.getParam("agrp").getLabel() == "New alias", "the label of agrp: %r" % node.getParam("agrp").getLabel())
check_parent("ac", "agrp")
check(node.getParam("ac").getValue() == 0.125, "the value of ac: %r" % node.getParam("ac").getValue())

# 5. A group in a group moved to another page in the dialog: it leaves its group and goes last on that page, with the
#    parameter in it.
def to_page2(dialog):
    menus = find_widgets(lambda w: w.metaObject().className() == "Natron::ComboBox" and w.isVisible()
                         and "under which this parameter will appear" in w.toolTip() and dialog.isAncestorOf(w))
    check(len(menus) == 1, "%d Page menus" % len(menus))
    selector = keep_alive(MenuSelector(menus[0]))
    selector.select.emit(1)


edit("inner", to_page2)
check_parent("inner", "page2")
check_parent("deep", "inner")
check_parent("sib", "outer")
check(node.getParam("deep").getValue() == 0.75, "the value of deep: %r" % node.getParam("deep").getValue())
click_page(node, "Page 2")
node.getParam("inner").setOpened(True)
wait_idle()
check(row_y("p2x") < row_y("deep"), "inner is not after p2x on Page 2")
