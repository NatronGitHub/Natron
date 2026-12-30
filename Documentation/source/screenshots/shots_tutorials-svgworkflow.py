"""The Natron screenshots of guide/tutorials-svgworkflow.rst (svgworkflow_01.png and _04.png to _10.png).

The scene is the one of the tutorial's project (guide/make_svgworkflow-tutorial.py), with its two drawings, written
to SVG_DIR (/tmp/svgworkflow-tutorial by default). svgworkflow_02.png and _03.png show Inkscape, not Natron. See
docshots.py for how to run it.
"""

import os

import NatronGuiTest
from docshots import (
    QtCore,
    QtGui,
    bare_viewer,
    grab_menu_over,
    grab_nodes,
    import_generator,
    montage,
    natron,
    panel,
    param_widget,
    save_image,
    set_window_size,
    viewer_image,
)
from natrontest import check, find_widgets, viewer_node, wait_idle


app = natron.getGuiInstance(0)
set_window_size(1280, 800)
gen = import_generator("svgworkflow-tutorial")
folder = os.environ.get("SVG_DIR", "/tmp/svgworkflow-tutorial")
os.makedirs(folder, exist_ok=True)
for name, per_letter in ((gen.GROUPED, False), (gen.PATHS, True)):
    with open(os.path.join(folder, name), "w") as f:
        f.write(gen.drawing(per_letter=per_letter))
app.saveProjectAs(os.path.join(folder, "svgworkflow-shots.ntp"))  # [Project] is the folder of the saved project
gen.tutorial_project.set_format(app, gen.FORMAT, gen.SIZE)
gen.build(app)
wait_idle()


def by_label(label):
    """The node of the tutorial's graph labelled label."""
    return gen.tutorial_project.node_by_label(app, label)


read1, read2, merge3 = by_label(gen.READ_GROUPED), by_label(gen.READ_PATHS), by_label(gen.MERGE_PATHS)
merge2 = by_label("Merge2")
viewer = viewer_node(app)
viewer.setPosition(400, 520)
viewer.disconnectInput(0)
viewer.connectInput(0, merge2)
WIDTH = 480

# the colour and the alpha of the drawing
bare_viewer()
color = viewer_image(read1)
alpha = viewer_image(read1, alpha=True)
save_image(montage([color.scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation),
                    alpha.scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)], ["Color", "Alpha"]),
           "svgworkflow_04.png")
# the title image: the word SVG, the first of the three lines of the drawing (its red box, found in the image),
# read at four times the default DPI so that the viewer shows it without upscaling it
dpi = read1.getParam("dpi")
default_dpi = dpi.getValue()
dpi.setValue(4 * default_dpi)
sharp = viewer_image(read1)
dpi.setValue(default_dpi)
red = [(x, y) for y in range(0, sharp.height(), 2) for x in range(0, sharp.width(), 2)
       if QtGui.QColor(sharp.pixel(x, y)).red() > 100]
check(red, "no red box in the image of the drawing")
left, top = min(x for x, _ in red), min(y for _, y in red)
right, bottom = max(x for x, _ in red), max(y for _, y in red)
save_image(sharp.copy(QtCore.QRect(left, top, (right - left) // 2, (bottom - top) // 3))
           .scaledToHeight(128, QtCore.Qt.SmoothTransformation), "svgworkflow_01.png")

# the layer menus of the Merge nodes: one image layer per word, then one per letter too
merge1 = by_label("Merge1")
p = panel(merge1)
grab_menu_over(p, param_widget("B_channels", "ComboBox"), "svgworkflow_05.png")
# Merge3 merges the letters of Read2 (its A inputs) over a Solid (its B input): its A Layer menu
grab_menu_over(panel(merge3), param_widget("A_channels", "ComboBox"), "svgworkflow_06.png")

# the layer menu of the viewer, and the alpha of one letter
viewer.disconnectInput(0)
viewer.connectInput(0, read2)
v = app.getViewer("Viewer1")
for show in (v.setTopToolbarVisible, v.setInfobarVisible):
    show(True)
v.fit()
v.renderCurrentFrame(True)
wait_idle()
layers = find_widgets(lambda w: w.objectName() == "viewerLayer" and w.isVisible())
check(layers, "no layer menu in the viewer: %r" % sorted(set(w.objectName() for w in find_widgets(
    lambda w: w.metaObject().className() == "Natron::ComboBox" and w.isVisible()))))
tab = layers[0]
while tab.metaObject().className() != "Natron::ViewerTab":
    tab = tab.parentWidget()
grab_menu_over(tab, layers[0], "svgworkflow_07.png", pane="Viewer1")

# the channel menu of a Shuffle node: every channel of every image layer
shuffle = by_label("GONE Layer")
grab_menu_over(panel(shuffle), param_widget("outputR", "ComboBox"), "svgworkflow_08.png")

# the words, taken apart and merged again, and the letters merged over a Solid
bare_viewer()
save_image(montage([viewer_image(merge2).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation),
                    viewer_image(merge3).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)],
                   ["Merge2: the three words", "Merge3: S, V and G over the Solid"]), "svgworkflow_09.png")
viewer.disconnectInput(0)
viewer.connectInput(0, merge2)
# the node graph pane, shown full screen (Space), with all the nodes in view (Natron then hides the navigator)
set_window_size(1900, 1150)
NatronGuiTest.sendKey("NodeGraph", "Space")
wait_idle()
grab_nodes(app.getChildren(), "svgworkflow_10.png", margin=10)
NatronGuiTest.sendKey("NodeGraph", "Space")
wait_idle()
