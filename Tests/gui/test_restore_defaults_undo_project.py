# Regression test for https://github.com/NatronGitHub/Natron/issues/2788, in the Project Settings: the undo of Restore
# Defaults put the old values back without telling the project, so the nodes' layer menus kept the default layers
# without the layer that came back in the Default Layers, and the viewers kept the views of the defaults. The undo
# now calls the project's handlers: the Output Layer menu of a node lists the layer again, and the viewer shows its
# view chooser again (it is hidden while the project has one view). Restore Defaults itself already did both (#2787).
import NatronEngine
import NatronGuiTest
from natrontest import *

PARAMS = "net.natron.test.Params"
LAYER = "natronTestLayer"
require_plugin(PARAMS)
viewer_node(app)  # the viewer that shows the views of the project

node = app.createNode(PARAMS)
check(node is not None, "createNode(%s) failed" % PARAMS)
menu = node.getParam("channels")
check(menu is not None, "%s has no Output Layer menu (channels)" % PARAMS)


def menu_has_layer():
    return any(LAYER in option for option in menu.getOptions())


def viewer_shows_views():
    return find_widget("viewerViews").isVisible()


app.addProjectLayer(NatronEngine.ImageLayer(LAYER, LAYER, ["U", "V"]))
app.getProjectParam("viewsList").setValue("<Name>Main</Name><Name>Right</Name>")
wait_idle()
check(menu_has_layer(), "the Output Layer menu doesn't list the project layer: %r" % (menu.getOptions(),))
check(viewer_shows_views(), "the viewer hides its view chooser with two views")


def in_project_panel(w):
    """Whether w is in the Project Settings panel (a Natron::DockablePanel; node panels are NodeSettingsPanels)."""
    while w is not None:
        if w.metaObject().className() == "Natron::DockablePanel":
            return True
        w = w.parentWidget()
    return False


def panel_button(tooltip):
    """The button of the Project Settings panel with tooltip (Natron::Button has no Q_OBJECT: its metaObject() is
    the one of QPushButton)."""
    buttons = find_widgets(lambda w: w.metaObject().className() == "QPushButton" and tooltip in w.toolTip()
                           and in_project_panel(w))
    check(len(buttons) == 1, "%d buttons \"%s\" in the Project Settings panel" % (len(buttons), tooltip))
    return buttons[0]


NatronGuiTest.sendKey("NodeGraph", "S")  # the Project Settings panel
wait_idle()
panel_button("Restore default values").click()
wait_idle()
check(not menu_has_layer(), "Restore Defaults left the project layer in the Output Layer menu")
check(not viewer_shows_views(), "Restore Defaults left the view chooser of the viewer shown")

panel_button("Undo the last change").click()
wait_idle()
check("Right" in app.getProjectParam("viewsList").getValue(), "the undo of Restore Defaults didn't give the views back")
check(menu_has_layer(), "the undo of Restore Defaults left the Output Layer menu without the project layer: %r"
      % (menu.getOptions(),))
check(viewer_shows_views(), "the undo of Restore Defaults left the view chooser of the viewer hidden")

panel_button("Redo the last change").click()
wait_idle()
check(not menu_has_layer(), "the redo of Restore Defaults left the project layer in the Output Layer menu")
check(not viewer_shows_views(), "the redo of Restore Defaults left the view chooser of the viewer shown")
print("Restore Defaults in the Project Settings: its undo and redo refresh the layer menus and the viewers")
