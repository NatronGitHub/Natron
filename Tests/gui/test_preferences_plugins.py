# Preferences > Plug-ins (#2966, https://github.com/NatronGitHub/Natron/issues/2966): the checkboxes of the list of
# plug-ins are checkable cells of the tree, not a widget each. When the window opens they show the flags of the
# plug-ins (deprecated plug-ins are listed, disabled, and the user can enable them); a click or Space toggles the
# flag of the plug-in; the arrow keys move between the cells; Restore Defaults and Discard set the flags and their
# checkboxes back. The test mode does not save the plug-in settings. (The GPU APIs: test_gpu_api_order.py.)
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

OBSOLETE = "net.natron.test.Obsolete"  # deprecated (kOfxImageEffectPluginPropObsolete): disabled by default
GPU = "net.natron.test.GPUApis"
require_plugin(OBSOLETE, GPU)


def open_plugins_page():
    open_preferences()
    show_preferences_page("Plug-ins")
    views = find_widgets(lambda w: w.objectName() == "PreferencesPluginsView" and w.isVisible())
    check(len(views) == 1, "the list of plug-ins of the Preferences: %d" % len(views))
    return views[0]


def columns(view):
    model = view.model()
    return dict((model.headerData(c, QtCore.Qt.Horizontal), c) for c in range(model.columnCount()))


def plugin_rows(view):
    """{(plug-in ID, "major.minor"): the index of its row (column 0)}, for every plug-in row."""
    rows = {}
    for _, index in tree_rows(view):
        plugin_id = index.sibling(index.row(), 1).data()
        if plugin_id:
            rows[(plugin_id, index.sibling(index.row(), 2).data())] = index
    return rows


def row_of(rows, plugin_id):
    found = [index for (pid, _), index in rows.items() if pid == plugin_id]
    check(len(found) == 1, "%s is listed %d times" % (plugin_id, len(found)))
    return found[0]


def major_of(index):
    return int(index.sibling(index.row(), 2).data().split(".")[0])


def is_checked(index):
    value = index.data(QtCore.Qt.CheckStateRole)
    check(value is not None, "no checkbox in column %d of %s" % (index.column(), index.sibling(index.row(), 1).data()))
    return getattr(value, "value", value) == getattr(QtCore.Qt.Checked, "value", QtCore.Qt.Checked)


def check_row(index, cols):
    """The checkboxes of a plug-in row show the flags of its plug-in version."""
    plugin_id = index.sibling(index.row(), 1).data()
    version = index.sibling(index.row(), 2).data()
    flags = NatronGuiTest.getPluginFlags(plugin_id, major_of(index))
    if flags["version"] != version:
        return  # another minor version of the same major: getPluginFlags() doesn't read it
    expected = {"Enabled": flags["activated"], "R-S": flags["renderScale"], "M-T": flags["multiThreading"]}
    for name, state in expected.items():
        cell = index.sibling(index.row(), cols[name])
        check(is_checked(cell) == state, "%s %s: %s is %s, the plug-in's flag %s"
              % (plugin_id, version, name, "checked" if is_checked(cell) else "unchecked", state))


def click_cell(view, index):
    """A click on the checkbox of a cell, where the style draws it. The cell is scrolled to the middle of the list:
    scrolled into view at the bottom, a row is only partly visible when the height of the list is not a multiple of
    the height of the rows (the list scrolls by whole rows), and a click below the bottom of the list hits nothing."""
    view.scrollTo(index, QtWidgets.QAbstractItemView.PositionAtCenter)
    wait_idle()
    option = QtWidgets.QStyleOptionViewItem()
    option.rect = view.visualRect(index)
    option.features = QtWidgets.QStyleOptionViewItem.HasCheckIndicator
    option.state = QtWidgets.QStyle.State_Enabled
    rect = QtWidgets.QApplication.style().subElementRect(QtWidgets.QStyle.SE_ItemViewItemCheckIndicator, option, view)
    check(rect.isValid() and option.rect.contains(rect.center()), "no checkbox in the cell: %r" % rect)
    check(view.viewport().rect().contains(rect.center()), "the checkbox %r is out of the list %r" % (rect, view.viewport().rect()))
    mouse_click(view.viewport(), rect.center().x(), rect.center().y())
    wait_idle()


view = open_plugins_page()
cols = columns(view)
for name in ("Label", "ID", "Version", "Enabled", "R-S", "M-T"):
    check(name in cols, "no %s column in %r" % (name, sorted(cols)))
rows = plugin_rows(view)
# every plug-in version that is not for internal use, deprecated ones included, with the states of its flags
for index in rows.values():
    check_row(index, cols)
obsolete = row_of(rows, OBSOLETE)
gpu = row_of(rows, GPU)
initial = {OBSOLETE: NatronGuiTest.getPluginFlags(OBSOLETE), GPU: NatronGuiTest.getPluginFlags(GPU)}
check(initial[OBSOLETE]["deprecated"] and not initial[OBSOLETE]["activated"],
      "the deprecated plug-in: %r" % initial[OBSOLETE])


def toggled(plugin_id, key):
    """Whether a flag of the plug-in differs from its value when the window opened."""
    return NatronGuiTest.getPluginFlags(plugin_id)[key] != initial[plugin_id][key]


def toggle_all():
    """Enable the deprecated plug-in (mouse); toggle R-S (keyboard) and M-T (mouse) of GPU."""
    enabled = obsolete.sibling(obsolete.row(), cols["Enabled"])
    click_cell(view, enabled)
    check(toggled(OBSOLETE, "activated"), "the click did not enable the deprecated plug-in")
    check(is_checked(enabled), "the click did not check Enabled")
    # Right moves from Enabled to R-S, Space toggles it
    view.setCurrentIndex(gpu.sibling(gpu.row(), cols["Enabled"]))
    press_key(view, "Right")
    check(view.currentIndex().column() == cols["R-S"], "Right moved to column %d, not R-S" % view.currentIndex().column())
    press_key(view, "Space")
    wait_idle()
    check(toggled(GPU, "renderScale"), "Space did not toggle R-S")
    click_cell(view, gpu.sibling(gpu.row(), cols["M-T"]))
    check(toggled(GPU, "multiThreading"), "the click did not toggle M-T")
    check_row(gpu, cols)
    check_row(obsolete, cols)


def check_initial(what):
    for plugin_id in (OBSOLETE, GPU):
        flags = NatronGuiTest.getPluginFlags(plugin_id)
        check(flags == initial[plugin_id], "%s did not restore the flags of %s: %r, expected %r"
              % (what, plugin_id, flags, initial[plugin_id]))
    check_row(gpu, cols)
    check_row(obsolete, cols)


toggle_all()
# a second click disables the deprecated plug-in again
click_cell(view, obsolete.sibling(obsolete.row(), cols["Enabled"]))
check(not toggled(OBSOLETE, "activated"), "the second click did not disable the deprecated plug-in")
click_cell(view, obsolete.sibling(obsolete.row(), cols["Enabled"]))  # enabled again: Restore Defaults disables it
check(toggled(OBSOLETE, "activated"), "the third click did not enable the deprecated plug-in")

# Restore Defaults (answered Yes): the default flags, which the test mode starts with, and their checkboxes
NatronGuiTest.setDialogAnswers(["yes"])
preferences_button("Restore Defaults").click()
wait_idle()
NatronGuiTest.setDialogAnswers([])
check_initial("Restore Defaults")

# Discard: the flags and the checkboxes of when the window opened
toggle_all()
preferences_button("Discard").click()
wait_idle()
check(preferences_window() is None, "Discard did not close the Preferences window")
for plugin_id in (OBSOLETE, GPU):
    flags = NatronGuiTest.getPluginFlags(plugin_id)
    check(flags == initial[plugin_id], "Discard did not restore the flags of %s: %r, expected %r"
          % (plugin_id, flags, initial[plugin_id]))
view = open_plugins_page()
rows = plugin_rows(view)
for plugin_id in (OBSOLETE, GPU):
    check_row(row_of(rows, plugin_id), cols)
