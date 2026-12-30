"""Screenshots of several pages of the User Guide (guide/*.rst):

- getstarted-about-mainconcepts.rst: mainconcepts_tree_01.png to _04.png. The Read node reads Tree.exr of the
  OpenEXR sample images (https://github.com/AcademySoftwareFoundation/openexr-images, ScanLines, BSD-3-Clause):
  set TREE_EXR to its path, under a neutral folder (the node graph shows its file name);
- getstarted-environment.rst and getstarted-environment-nodes.rst: toolbar_02.png;
- getstarted-environment-menus.rst: menu_context_nodegraph_01.png;
- compositing-projects-setup.rst: project_setup_Settings.png;
- compositing-projects-caching.rst: compositing-projects-caching_01.png;
- thenodes-image-checkerboard.rst: TheNodes-Image/Checkerboard_default.png, _grid.png and _offset.png.

See docshots.py for how to run it.
"""

import os

import NatronGuiTest
from docshots import (
    QtCore,
    QtWidgets,
    bare_viewer,
    composite,
    grab,
    grab_nodes,
    montage,
    natron,
    panel,
    save_image,
    set_window_size,
    viewer_image,
)
from natrontest import (
    check,
    find_widgets,
    open_preferences,
    show_preferences_page,
    show_project_page,
    viewer_node,
    wait_idle,
)


TREE = os.environ.get("TREE_EXR", "/tmp/openexr-images/ScanLines/Tree.exr")
check(os.path.isfile(TREE), "no image %s (set TREE_EXR)" % TREE)
app = natron.getGuiInstance(0)
main = set_window_size(1280, 800)

# the left toolbar, with the default plug-ins
bars = sorted(main.findChildren(QtWidgets.QToolBar), key=lambda b: len(b.findChildren(QtWidgets.QToolButton)))
grab(bars[-1], "toolbar_02.png")

# the Settings page of the Project Settings, before the Read node gives the project the format of its image
show_project_page("Settings")
panels = find_widgets(lambda w: w.metaObject().className() == "Natron::DockablePanel" and w.isVisible())
grab(panels[0], "project_setup_Settings.png")

# the main concepts graph: Read -> Blur, CheckerBoard, Merge (over) -> Dot -> Write and Viewer
viewer = viewer_node(app)
read = app.createNode("fr.inria.built-in.Read")
read.getParam("filename").setValue(TREE)
blur = app.createNode("net.sf.cimg.CImgBlur")
size = blur.getParam("size")
for d in range(size.getNumDimensions()):
    size.setValue(20.0, d)
texture = app.createNode("net.sf.openfx.CheckerBoardPlugin")
merge = app.createNode("net.sf.openfx.MergePlugin")
dot = app.createNode("fr.inria.built-in.Dot")
write = app.createNode("fr.inria.built-in.Write")
write.getParam("filename").setValue("/tmp/render/result.####.png")
blur.connectInput(0, read)
merge.connectInput(0, blur)  # B
merge.connectInput(1, texture)  # A
dot.connectInput(0, merge)
write.connectInput(0, dot)
viewer.connectInput(0, dot)
for node, x, y in ((read, 300, 0), (blur, 315, 150), (texture, 50, 270), (merge, 315, 270), (dot, 355, 400),
                   (write, 315, 500), (viewer, 520, 500)):
    node.setPosition(x, y)
merge.getParam("mix").setValue(0.5)  # the result shows both images
wait_idle()
# the node graph pane, shown full screen (Space), with all the nodes in view (Natron then hides the navigator)
NatronGuiTest.sendKey("NodeGraph", "Space")
wait_idle()
grab_nodes(app.getChildren(), "mainconcepts_tree_01.png", margin=10)
NatronGuiTest.sendKey("NodeGraph", "Space")
wait_idle()
bare_viewer()
for node, name in ((read, "mainconcepts_tree_03.png"), (texture, "mainconcepts_tree_02.png"),
                   (dot, "mainconcepts_tree_04.png")):
    save_image(viewer_image(node).scaledToWidth(560, QtCore.Qt.SmoothTransformation), name)

# the context menu of the node graph, with its Edit submenu


def graph_menu(title, text, class_name):
    """Answers the context menu of the node graph: opens its Edit submenu, saves both, and closes them."""
    menu = QtWidgets.QApplication.activePopupWidget()
    windows = [menu]
    edit = [a for a in menu.actions() if a.text().replace("&", "") == "Edit" and a.menu() is not None]
    if edit:
        menu.setActiveAction(edit[0])
        geometry = menu.actionGeometry(edit[0])
        edit[0].menu().popup(menu.mapToGlobal(geometry.topRight()))
        QtCore.QCoreApplication.processEvents()
        windows.append(edit[0].menu())
    save_image(composite(menu, windows[1:]), "menu_context_nodegraph_01.png")
    if edit:
        edit[0].menu().close()
    menu.close()
    return None


def edit_submenu(title, text, class_name):
    """Answers the Edit submenu that graph_menu() opens: graph_menu() closes it."""
    return None


app.clearSelection()
NatronGuiTest.setDialogAnswers([graph_menu, edit_submenu])
NatronGuiTest.penEvent("NodeGraph", "press", 0, 650, button="right")
NatronGuiTest.penEvent("NodeGraph", "release", 0, 650, button="right")
wait_idle()
NatronGuiTest.setDialogAnswers([])

# Preferences > Caching
window = open_preferences()
show_preferences_page("Caching")
grab(window, "compositing-projects-caching_01.png")
window.close()
wait_idle()

# CheckerBoard: the default pattern, a grid, and a grid shifted by G'MIC Array Regular
for node in (read, blur, texture, merge, dot, write):
    node.destroy()
wait_idle()
app.getProjectParam("outputFormat").set("HD")  # not the format of the image of the Read node
checker = app.createNode("net.sf.openfx.CheckerBoardPlugin")
checker.setPosition(0, 0)
viewer.setPosition(15, 300)


def viewer_and_panel(node, name):
    """Saves, as OUT/name, the image of node in the viewer next to its settings panel, at the height of the
    panel."""
    settings = panel(node).grab().toImage()
    image = viewer_image(node).scaledToHeight(settings.height(), QtCore.Qt.SmoothTransformation)
    save_image(montage([image, settings]), name)


viewer_and_panel(checker, "Checkerboard_default.png")
p = checker.getParam
for k in range(4):
    for d in range(4):
        p("color%d" % k).setValue(0.0 if d < 3 else 1.0, d)
p("lineWidth").setValue(8.0)
p("centerlineWidth").setValue(0.0)
viewer_and_panel(checker, "Checkerboard_grid.png")
array = app.createNode("eu.gmic.ArrayRegular")
check(array is not None, "no G'MIC Array Regular (openfx-gmic)")
array.connectInput(0, checker)
array.setPosition(0, 150)
for param in array.getParams():  # one tile: X-Tiles and Y-Tiles at 1
    if param.getLabel() in ("X-Tiles", "Y-Tiles"):
        param.setValue(1)
array.getParam("XOffset_").setValue(27.0)
array.getParam("YOffset_").setValue(27.0)
viewer_and_panel(array, "Checkerboard_offset.png")
