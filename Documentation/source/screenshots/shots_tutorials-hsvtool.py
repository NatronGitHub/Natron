"""The screenshots of guide/tutorials-hsvtool.rst (hsvtool_*.png).

The scene is the one of the tutorial's project (guide/make_hsvtool-tutorial.py): a ColorWheel stands in for the
photograph, and a Constant with a Radial over it for the green-screen plate. See docshots.py for how to run it.
"""

from docshots import (
    QtCore,
    bare_viewer,
    frame_nodes,
    grab,
    grab_main,
    grab_menu_over,
    import_generator,
    montage,
    natron,
    nodes_image,
    panel,
    param_rect,
    param_widget,
    save_image,
    set_window_size,
    viewer_image,
)
from natrontest import viewer_node, wait_idle


app = natron.getGuiInstance(0)
set_window_size(1280, 800)
gen = import_generator("hsvtool-tutorial")
gen.tutorial_project.set_format(app, gen.FORMAT)
gen.build(app)
wait_idle()
node = gen.tutorial_project.node_by_label
nodes = {label: node(app, label) for label in (gen.COLOR_WHEEL, gen.REPLACEMENT, gen.PLATE, gen.CHROMA, gen.KEYER,
                                              gen.KEY_HUE, gen.KEY_HUE_SAT, gen.LOOKUP)}
wheel, replace = nodes[gen.COLOR_WHEEL], nodes[gen.REPLACEMENT]
viewer = viewer_node(app)
viewer.setPosition(250, 200)
viewer.connectInput(0, replace)
WIDTH = 480  # of each viewer image in the montages

# the whole window: the source, the replaced colour and the matte, the graph and the panel
frame_nodes([wheel, replace, viewer])
p = panel(replace)
app.getViewer("Viewer1").fit()
grab_main("hsvtool_02.png")
grab(p, "hsvtool_01.png", param_rect(p, "srcColor", "dstColor"))
grab(p, "hsvtool_03.png")
grab_menu_over(p, param_widget("outputAlpha", "ComboBox"), "hsvtool_04.png")

bare_viewer()


def alpha_of(node, output_alpha):
    """The alpha that node outputs with its Output Alpha set to output_alpha, as a QImage WIDTH pixels wide."""
    gen.tutorial_project.set_params(node, {"outputAlpha": output_alpha})
    return viewer_image(node, alpha=True).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)


source = viewer_image(wheel).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)
save_image(montage([source, alpha_of(replace, "hue")], ["Source", "Output Alpha: Hue"]), "hsvtool_05.png")
save_image(montage([source, alpha_of(replace, "saturation")], ["Source", "Output Alpha: Saturation"]),
           "hsvtool_06.png")
choices = (("minhuesaturation", "min(Hue,Saturation)"), ("minhuebrightness", "min(Hue,Brightness)"),
           ("minsaturationbrightness", "min(Saturation,Brightness)"), ("min", "min(all)"))
save_image(montage([alpha_of(replace, c) for c, _ in choices], [label for _, label in choices], columns=2),
           "hsvtool_07.png")
gen.tutorial_project.set_params(replace, {"outputAlpha": "hue"})

# the keyers
plate = viewer_image(nodes[gen.PLATE]).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)
chroma = nodes[gen.CHROMA]
save_image(montage([plate, viewer_image(chroma, alpha=True).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)],
                   ["Green screen", "ChromaKeyer: alpha"]), "hsvtool_08.png")
grab(panel(chroma), "hsvtool_09.png")
keyer = nodes[gen.KEYER]
save_image(montage([plate, viewer_image(keyer, alpha=True).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)],
                   ["Green screen", "HSVTool, Output Alpha min(all): alpha"]), "hsvtool_10.png")
grab(panel(keyer), "hsvtool_11.png")
hue = viewer_image(nodes[gen.KEY_HUE], alpha=True).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)
hue_sat = viewer_image(nodes[gen.KEY_HUE_SAT], alpha=True).scaledToWidth(WIDTH, QtCore.Qt.SmoothTransformation)
save_image(montage([plate, hue, hue_sat], ["Green screen", "Output Alpha: Hue", "Output Alpha: min(Hue,Saturation)"]),
           "hsvtool_12.png")
# the graph of the keyers, with the ColorLookup after the Hue one
# (the colour replacement's nodes are removed first, so that the graph shows all its nodes, without the navigator)
for n in (wheel, replace, node(app, "Color replacement")):
    n.destroy()
set_window_size(1600, 1150)
wait_idle()
lookup = nodes[gen.LOOKUP]
viewer.disconnectInput(0)
viewer.connectInput(0, lookup)
viewer.setPosition(1015, 650)
frame_nodes([nodes[gen.PLATE], chroma, keyer, nodes[gen.KEY_HUE], nodes[gen.KEY_HUE_SAT], lookup, viewer])
graph = nodes_image([node(app, "Using HSVTool as a keyer"), lookup, viewer], margin=10)
lookup_panel = panel(lookup).grab().toImage()
save_image(montage([graph, lookup_panel], scale=False), "hsvtool_13.png")  # both at their size, readable
