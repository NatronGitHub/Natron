"""The screenshots of guide/compositing-stereo.rst (multiview*.png).

The stereo image is composited.exr of the OpenEXR sample images
(https://github.com/AcademySoftwareFoundation/openexr-images, v2/Stereo,
BSD-3-Clause): two views, left and right, with an RGBA and a depth layer.
Set STEREO_EXR to its path, under a neutral folder, since the screenshots
show it (e.g. /tmp/openexr-images/v2/Stereo/composited.exr). See docshots.py
for how to run the script.
"""

import os

import NatronGuiTest
from docshots import (
    QtCore,
    QtGui,
    QtWidgets,
    frame_nodes,
    grab,
    grab_menu_over,
    grab_nodes,
    grab_window_answer,
    log,
    natron,
    node_graph_widget,
    nodes_rect,
    panel,
    param_widget,
    save_image,
    set_window_size,
    tooltip_window,
)
from natrontest import (
    check,
    find_widgets,
    mouse_click,
    project_panel_button,
    project_table,
    show_project_page,
    viewer_node,
    wait_idle,
)


EXR = os.environ.get("STEREO_EXR", "/tmp/openexr-images/v2/Stereo/composited.exr")
check(os.path.isfile(EXR), "no stereo image %s (set STEREO_EXR)" % EXR)
app = natron.getGuiInstance(0)
set_window_size(1280, 1100)


def project_panel():
    """The settings panel of the project (the only visible one)."""
    panels = find_widgets(lambda w: w.metaObject().className() == "Natron::DockablePanel" and w.isVisible())
    check(len(panels) == 1, "%d Project Settings panels" % len(panels))
    return panels[0]


def views_page(name):
    """Saves the Views page of the project settings, down to its Setup views for stereo
    button, as OUT/name."""
    show_project_page("Views")
    p = project_panel()
    # the Views page: the panel down to the "Setup views for stereo" button
    button = project_panel_button("Setup views for stereo", visible_only=True)
    bottom = button.mapTo(p, QtCore.QPoint(0, button.height())).y() + 12
    grab(p, name, QtCore.QRect(0, 0, p.width(), min(bottom, p.height())))


views_page("multiview01.png")

# reading a two-view EXR file asks whether to create its views
viewer = viewer_node(app)
NatronGuiTest.setDialogAnswers([grab_window_answer("multiview02.png", "yes")])
read = app.createNode("fr.inria.built-in.Read")
read.getParam("filename").setValue(EXR)
wait_idle()
NatronGuiTest.setDialogAnswers([])
log("dialogs: %r" % NatronGuiTest.getDialogLog())
read.setPosition(200, 100)
viewer.connectInput(0, read)
viewer.setPosition(215, 300)
views_page("multiview08.png")
# remove the Main view: select its row, then Remove
table = project_table("viewsList")
table.selectionModel().select(table.model().index(0, 0),
                              QtCore.QItemSelectionModel.ClearAndSelect | QtCore.QItemSelectionModel.Rows)
wait_idle()
mouse_click(project_panel_button("Remove", visible_only=True))
wait_idle()
views_page("multiview09.png")
log("views: %r" % (app.getViewNames(),))

# the V mark of the Read node, with its tooltip
frame_nodes([read, viewer])
graph = node_graph_widget()
items = [i for i in graph.scene().items() if "views" in i.toolTip()]
check(items, "no item with a tooltip about the views in the node graph")
mark = items[0]
view_pos = graph.mapFromScene(mark.sceneBoundingRect().center())
node_box = nodes_rect(graph, [read], 0)
tip = tooltip_window(mark.toolTip(), graph.mapToGlobal(node_box.bottomLeft() + QtCore.QPoint(0, 12)))
tip_rect = QtCore.QRect(graph.mapFromGlobal(tip.mapToGlobal(QtCore.QPoint(0, 0))), tip.size())
node_rect = nodes_rect(graph, [read], 20).united(tip_rect.adjusted(-10, -10, 10, 10))
image = QtGui.QImage(node_rect.size(), QtGui.QImage.Format_RGB32)
image.fill(graph.palette().color(QtGui.QPalette.Window))
painter = QtGui.QPainter(image)
painter.drawPixmap(0, 0, graph.grab(node_rect))
painter.drawPixmap(tip_rect.topLeft() - node_rect.topLeft(), tip.grab())
painter.end()
save_image(image, "multiview10.png")
QtWidgets.QToolTip.hideText()

# the Read node's Output Layer menu: an item's tooltip, and the menu with the layers of all views
p = panel(read)
layer = param_widget("outputLayer", "ComboBox")
grab_menu_over(p, layer, "multiview11.png", hover=0)
grab_menu_over(p, layer, "multiview04.png")

# the view menu of the viewer
NatronGuiTest.sendKey("Viewer1", "F")
app.getViewer("Viewer1").renderCurrentFrame(True)
wait_idle()
views = find_widgets(lambda w: w.objectName() == "viewerViews" and w.isVisible())
check(len(views) == 1, "%d view menus in the viewers" % len(views))
viewer_tab = views[0]
while viewer_tab.metaObject().className() != "Natron::ViewerTab":
    viewer_tab = viewer_tab.parentWidget()
grab_menu_over(viewer_tab, views[0], "multiview03.png", pane="Viewer1")

# the Write node: Views and Parts menus, a file name with %V, and OneView before it
write = app.createNode("fr.inria.built-in.Write")
write.getParam("filename").setValue("/tmp/render/stereo.####.exr")
write.connectInput(0, read)
write.setPosition(200, 300)
wait_idle()
p = panel(write)
grab_menu_over(p, param_widget("viewsSelector", "ComboBox"), "multiview05.png", top_param="outputChannels")
grab_menu_over(p, param_widget("partSplitting", "ComboBox"), "multiview07.png", top_param="outputChannels")
write.getParam("filename").setValue("/tmp/render/stereo_%V.####.exr")
wait_idle()
p = panel(write)
field = [w for w in p.findChildren(QtWidgets.QLineEdit) if w.isVisible() and "%V" in w.text()]
check(field, "no file name field with %V")
top = field[0].mapTo(p, QtCore.QPoint(0, 0)).y()
grab(p, "multiview13.png", QtCore.QRect(0, max(0, top - 30), p.width(), field[0].height() + 40))

oneview = app.createNode("fr.inria.built-in.OneView")
check(oneview is not None, "no OneView")
oneview.connectInput(0, read)
write.connectInput(0, oneview)
read.setPosition(200, 0)
oneview.setPosition(215, 200)
write.setPosition(215, 330)
viewer.setPosition(450, 200)
grab_nodes([read, oneview, write, viewer], "multiview14.png")

for node in (read, oneview, write, viewer):
    node.destroy()
wait_idle()

# JoinViews: one input per view
left = app.createNode("net.sf.openfx.CheckerBoardPlugin")
left.setLabel("Left plate")
right = app.createNode("net.sf.openfx.ColorWheel")
right.setLabel("Right plate")
join = app.createNode("fr.inria.built-in.JoinViews")
check(join is not None, "no JoinViews")
for i in range(join.getMaxInputCount()):
    join.connectInput(i, left if join.getInputLabel(i) == "Left" else right)
viewer2 = app.createNode("fr.inria.built-in.Viewer")
viewer2.connectInput(0, join)
for node, x, y in ((left, 600, 0), (right, 850, 0), (join, 725, 200), (viewer2, 740, 350)):
    node.setPosition(x, y)
grab_nodes([left, right, join, viewer2], "multiview12.png")
