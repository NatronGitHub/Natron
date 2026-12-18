# The view params of the Nuke OpenFX extension, drawn by the host: the view chooser "view" of
# net.natron.test.ViewParams (Tests/OfxTestPlugin/NatronTestPluginViewParams.cpp) is one menu of the project's views,
# its view pair "views" two menus, one per view. Selecting a menu item (ComboBox::setCurrentIndex(), as a click in the
# menu does) sets the view index of its dimension; the menus get the views that the project settings add, and a
# chosen view keeps its view when another one is removed (Tests/OfxViewParams_Test.cpp checks the values in detail).
# The menu of a OneView node shows the main view that replaces its removed view, without a warning.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

VIEW_PARAMS = "net.natron.test.ViewParams"
require_plugin(VIEW_PARAMS)


def find_comboboxes(param_name):
    """The menus of a parameter in the open settings panels, by their paramName property, left to right."""
    boxes = [w for w in all_widgets()
             if w.property("paramName") == param_name
             and w.metaObject().className() == "Natron::ComboBox"]  # KnobComboBox has no Q_OBJECT
    return sorted(boxes, key=lambda w: w.mapToGlobal(QtCore.QPoint(0, 0)).x())


class MenuSelector(QtCore.QObject):
    """Calls the setCurrentIndex(int) slot of a ComboBox, which has no Python bindings."""
    select = QtCore.Signal(int)

    def __init__(self, widget):
        super(MenuSelector, self).__init__()
        check(QtCore.QObject.connect(self, QtCore.SIGNAL("select(int)"), widget, QtCore.SLOT("setCurrentIndex(int)")),
              "cannot connect to ComboBox::setCurrentIndex(int)")

    def choose(self, index):
        """Select the menu item index, as a click in the menu does (keys need the keyboard focus)."""
        self.select.emit(index)
        wait_idle()


def set_views(names):
    """The views of the project (the Views tab of the project settings)."""
    app.getProjectParam("viewsList").setValue("".join("<Name>%s</Name>" % name for name in names))
    wait_idle()


set_views(["Left", "Right"])
node = app.createNode(VIEW_PARAMS)
check(node is not None, "createNode(%s) failed" % VIEW_PARAMS)
open_settings_panel(node)

view = node.getParam("view")
views = node.getParam("views")
view_menus = find_comboboxes("view")
views_menus = find_comboboxes("views")
check(len(view_menus) == 1, "%d menus for the view chooser" % len(view_menus))
check(len(views_menus) == 2, "%d menus for the view pair" % len(views_menus))
view_menu = MenuSelector(view_menus[0])
pair_menus = [MenuSelector(w) for w in views_menus]
check((views.getValue(0), views.getValue(1)) == (0, 1), "defaults of the pair: %r" % ((views.getValue(0), views.getValue(1)),))

view_menu.choose(1)
check(view.getValue() == 1, "view: the menu item 1 selected %d" % view.getValue())
pair_menus[1].choose(0)
pair_menus[0].choose(1)
check((views.getValue(0), views.getValue(1)) == (1, 0), "views: the menu items selected %r" % ((views.getValue(0), views.getValue(1)),))

# a third view: the menus get it
set_views(["Left", "Right", "Center"])
view_menu.choose(2)
check(view.getValue() == 2, "view: the menu item 2 (Center) selected %d" % view.getValue())
pair_menus[1].choose(2)
check(views.getValue(1) == 2, "views: the second menu item 2 (Center) selected %d" % views.getValue(1))

# Right removed: Center is the view 1 now, the first view of the pair (Right) becomes the main view
set_views(["Left", "Center"])
check(view.getValue() == 1, "view: Center is %d instead of 1" % view.getValue())
check((views.getValue(0), views.getValue(1)) == (0, 1), "views after Right was removed: %r" % ((views.getValue(0), views.getValue(1)),))

# a OneView node on the view at index 0, which is removed: the main view that replaces it has the same index, and its
# menu shows it, without the warning that the chosen view no longer exists
set_views(["Left", "Center"])
one = app.createNode("fr.inria.built-in.OneView")
check(one is not None, "no OneView node")
open_settings_panel(one)
one_view = one.getParam("view")
# Left, chosen by a change of the index (0 is the default: setting it changes nothing and leaves the active entry unset)
one_view.setValue(1)
wait_idle()
one_view.setValue(0)
wait_idle()
set_views(["Center"])
wait_idle()
check((one_view.getValue(), one_view.getOption(one_view.getValue())) == (0, "Center"),
      "OneView after Left was removed: %r" % ((one_view.getValue(), one_view.getOption(one_view.getValue())),))
warnings = [w.toolTip() for w in all_widgets() if w.isVisible() and "no longer exist" in w.toolTip()]
check(not warnings, "a menu warns after Left was removed: %r" % warnings)
print("view menus OK")
set_views(["Main"])
