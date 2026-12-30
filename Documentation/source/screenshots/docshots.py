"""Helpers of the scripts that make the screenshots of the documentation.

Each ``shots_<page>.py`` script of this folder builds the scene of a page of
the documentation in the Natron interface and saves its screenshots, with
Qt's ``QWidget.grab()`` (``GuiApp.saveScreenshot()`` for the viewers): only
Natron's own widgets are captured, never the screen. They run as GUI tests
(see "Testing Natron's GUI from scripts" in the Developers Guide), with the
default preferences and the default (Dark) theme. The images of the
documentation were made on Linux, in an X server of their own with a window
manager (which places the menus and tooltips) and an empty home folder (so
that Natron starts with its default preferences)::

    export HOME=$(mktemp -d) NATRON_DOCSHOTS_DIR=/tmp/shots
    export PYTHONPATH=<Natron>/Tests/gui:<this folder>
    export OFX_PLUGIN_PATH=<the plug-ins> OCIO=<Natron>/Resources/OpenColorIO-Configs/natron/config.ocio
    Xvfb :63 -screen 0 1920x1200x24 & sleep 3; DISPLAY=:63 openbox &
    DISPLAY=:63 Natron --test shots_groups.py

with the plug-ins of openfx-io, openfx-misc, openfx-arena and openfx-gmic
in OFX_PLUGIN_PATH, and OCIO set to Natron's default OpenColorIO config
(natron). Each image is written to NATRON_DOCSHOTS_DIR (the current folder
by default) under the file name that the page uses; copy it next to the
page, and reduce it to a palette PNG (e.g. with pngquant) where that keeps
the image intact, before committing.
"""
import importlib.util
import os
import sys

import NatronEngine
import NatronGui
import NatronGuiTest
from natrontest import (
    all_widgets,
    check,
    find_widgets,
    mouse_click,
    param_widgets,
    qt_modules,
    settings_panel,
    top_level_widgets,
    wait_idle,
)

QtCore, QtGui, QtWidgets = qt_modules()
natron = NatronGui.natron
OUT = os.environ.get("NATRON_DOCSHOTS_DIR", os.getcwd())
# the folder of the shots_*.py scripts, where the Documentation/source folders are found
HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.dirname(HERE)


def log(text):
    """Prints text to the terminal (print() goes to the Script Editor)."""
    sys.__stderr__.write(text + "\n")
    sys.__stderr__.flush()


def main_window():
    """The main window of Natron."""
    mains = [w for w in top_level_widgets() if w.isVisible() and w.metaObject().className() == "Natron::Gui"]
    check(len(mains) == 1, "main windows: %d" % len(mains))
    return mains[0]


def set_window_size(width, height):
    """Gives the main window the size width x height (in pixels) and waits for the layout."""
    main = main_window()
    main.showNormal()
    main.resize(width, height)
    wait_idle()
    return main


def save_image(image, name):
    """Saves image (a QImage or a QPixmap) as OUT/name; returns its path."""
    path = os.path.join(OUT, name)
    check(image.save(path), "cannot save %s" % path)
    log("saved %s (%dx%d)" % (path, image.width(), image.height()))
    return path


def grab(widget, name, rect=None):
    """Saves an image of widget (of its part rect, a QRect in its coordinates) as OUT/name."""
    wait_idle()
    pixmap = widget.grab(rect) if rect is not None else widget.grab()
    return save_image(pixmap, name)


def grab_pane(script_name, name):
    """Saves an image of a tab or pane ("Viewer1", "nodeGraph", "properties"...) with its OpenGL content."""
    wait_idle()
    path = os.path.join(OUT, name)
    check(natron.getGuiInstance(0).saveScreenshot(path, script_name), "saveScreenshot(%s) failed" % script_name)
    log("saved %s" % path)
    return path


def grab_main(name):
    """Saves an image of the whole main window, with the content of its viewers."""
    wait_idle()
    path = os.path.join(OUT, name)
    check(natron.getGuiInstance(0).saveScreenshot(path), "saveScreenshot() failed")
    log("saved %s" % path)
    return path


def crop(path, rect):
    """Crops the image saved at path to rect (a QRect), in place."""
    image = QtGui.QImage(path)
    check(not image.isNull(), "cannot read %s" % path)
    image = image.copy(rect)
    check(image.save(path), "cannot save %s" % path)
    log("cropped %s to %dx%d" % (path, image.width(), image.height()))


def grab_window_answer(name, answer, before=None):
    """An answer for NatronGuiTest.setDialogAnswers() that saves an image of the dialog or menu being shown as
    OUT/name, then gives answer (a button name or a menu item). before(window), if given, is called first, e.g.
    to fill the fields of the dialog."""

    def handler(title, text, class_name):
        window = QtWidgets.QApplication.activePopupWidget() or QtWidgets.QApplication.activeModalWidget()
        if window is None:
            window = [w for w in top_level_widgets() if w.isVisible() and w.metaObject().className() == class_name][-1]
        if before is not None:
            before(window)
        QtCore.QCoreApplication.processEvents()
        save_image(window.grab(), name)
        return answer

    return handler


def panel(node, graph="NodeGraph"):
    """The settings panel of node, opened (in the properties pane) if it was not; graph is the object name of the
    node graph that holds node."""
    app = natron.getGuiInstance(0)
    app.clearSelection()
    app.selectNode(node, True)
    NatronGuiTest.sendKey(graph, "Return")
    wait_idle()
    return settings_panel(node)


def grab_panel(node, name, height=None):
    """Saves an image of the settings panel of node (its top height pixels only, if given)."""
    widget = panel(node)
    wait_idle()
    rect = None
    if height is not None:
        rect = QtCore.QRect(0, 0, widget.width(), min(height, widget.height()))
    return grab(widget, name, rect)


def frame_graph(graph="NodeGraph"):
    """Centers the node graph on all its nodes (the F key)."""
    NatronGuiTest.sendKey(graph, "F")
    wait_idle()


def node_graph_widget():
    """The node graph of the project (Natron::NodeGraph), named NodeGraph for the NatronGuiTest functions."""
    graphs = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph" and w.isVisible()
              and w.objectName() in ("nodeGraph", "NodeGraph")]
    check(graphs, "no visible node graph: %r" % [(w.objectName(), w.isVisible()) for w in all_widgets()
                                                  if w.metaObject().className() == "Natron::NodeGraph"])
    return graphs[0]


def widgets_of_class(class_name, visible=True):
    """The widgets of the class class_name (visible ones only by default)."""
    return find_widgets(lambda w: w.metaObject().className() == class_name and (w.isVisible() or not visible))


def composite(base, windows, margin=0, base_image=None):
    """An image of the widget base with the top-level windows (a menu, a tooltip...) painted over it where they
    are on the screen; the image grows to hold them, filled with the window colour."""
    origin = base.mapToGlobal(QtCore.QPoint(0, 0))
    rect = QtCore.QRect(origin, base.size())
    pixmaps = []
    for w in windows:
        r = QtCore.QRect(w.mapToGlobal(QtCore.QPoint(0, 0)), w.size())
        pixmaps.append((r, w.grab()))
        rect = rect.united(r)
    rect.adjust(-margin, -margin, margin, margin)
    image = QtGui.QImage(rect.size(), QtGui.QImage.Format_RGB32)
    image.fill(base.palette().color(QtGui.QPalette.Window))
    painter = QtGui.QPainter(image)
    if base_image is not None:
        painter.drawImage(origin - rect.topLeft(), base_image.scaled(base.size()))
    else:
        painter.drawPixmap(origin - rect.topLeft(), base.grab())
    for r, pixmap in pixmaps:
        painter.drawPixmap(r.topLeft() - rect.topLeft(), pixmap)
    painter.end()
    return image


def tooltip_window(text, global_pos):
    """Shows the tooltip text at global_pos and returns its window (Qt's QTipLabel)."""
    QtWidgets.QToolTip.showText(global_pos, text)
    QtCore.QCoreApplication.processEvents()
    tips = [w for w in top_level_widgets() if w.isVisible() and w.metaObject().className() == "QTipLabel"]
    check(tips, "the tooltip is not shown")
    return tips[-1]


def pane_image(script_name):
    """An image of a tab or pane with its OpenGL content (see grab_pane()), as a QImage."""
    path = os.path.join(OUT, ".pane.png")
    check(natron.getGuiInstance(0).saveScreenshot(path, script_name), "saveScreenshot(%s) failed" % script_name)
    image = QtGui.QImage(path)
    os.remove(path)
    return image


def grab_menu_over(base, opener, name, answer=None, hover=None, x=None, y=None, pane=None, then=(), button="left",
                   top_param=None):
    """Clicks the widget opener (e.g. a combo box of a parameter), which opens a menu, and saves an image of the
    widget base with that menu over it as OUT/name (base is the tab or pane named pane, if given, for its OpenGL
    content). With hover (the text of a menu item, or its index), the tooltip of that item
    is shown too. The menu then gets answer (an item text), or is closed; then are the answers of the dialogs
    that the item opens. With top_param, the image starts at the row of that parameter of base (a settings
    panel). button is the mouse button of the click ("right" for a context menu)."""

    def handler(title, text, class_name):
        menu = QtWidgets.QApplication.activePopupWidget()
        check(menu is not None, "no menu shown")
        windows = [menu]
        if hover is not None:
            actions = [a for a in menu.actions() if (a.text().replace("&", "") == hover if isinstance(hover, str)
                                                     else a is menu.actions()[hover])]
            check(actions, "no item %r in the menu: %r" % (hover, [a.text() for a in menu.actions()]))
            menu.setActiveAction(actions[0])
            QtCore.QCoreApplication.processEvents()
            item = menu.actionGeometry(actions[0])
            pos = menu.mapToGlobal(QtCore.QPoint(menu.width() + 4, item.top()))  # right of the menu
            windows.append(tooltip_window(actions[0].toolTip(), pos))
        image = composite(base, windows, base_image=pane_image(pane) if pane else None)
        if top_param is not None:
            top = min(w.mapTo(base, QtCore.QPoint(0, 0)).y() for w in param_widgets(top_param)) - 6
            top -= min(0, min(w.mapToGlobal(QtCore.QPoint(0, 0)).y() for w in windows)
                       - base.mapToGlobal(QtCore.QPoint(0, 0)).y())
            image = image.copy(0, top, image.width(), image.height() - top)
        save_image(image, name)
        QtWidgets.QToolTip.hideText()
        if answer is not None:
            return answer
        menu.close()
        return None

    NatronGuiTest.setDialogAnswers([handler] + list(then))
    mouse_click(opener, opener.width() // 2 if x is None else x, opener.height() // 2 if y is None else y,
                button=button)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])


def param_widget(param_name, class_name):
    """The first visible widget of class class_name (e.g. "ComboBox") of a parameter in the open settings panels."""
    widgets = param_widgets(param_name, class_name)
    check(widgets, "no %s for %s" % (class_name, param_name))
    return widgets[0]


def import_generator(name):
    """Imports the tutorial project generator guide/make_<name>.py as a module (its build() makes the graph)."""
    path = os.path.join(SOURCE, "guide", "make_%s.py" % name)
    argv = sys.argv
    sys.argv = [argv[0], "-t", path]  # the generators find their folder from NatronRenderer's command line
    try:
        spec = importlib.util.spec_from_file_location("make_" + name.replace("-", "_"), path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
    finally:
        sys.argv = argv
    return module


def bare_viewer(name="Viewer1"):
    """Hides the toolbars, the player and the timeline of a viewer, so that its screenshot is the image only."""
    viewer = natron.getGuiInstance(0).getViewer(name)
    for hide in (viewer.setLeftToolbarVisible, viewer.setRightToolbarVisible, viewer.setTopToolbarVisible,
                 viewer.setPlayerVisible, viewer.setInfobarVisible, viewer.setTimelineVisible):
        hide(False)
    wait_idle()
    return viewer


def viewer_image(node, alpha=False, name="Viewer1"):
    """The image that the viewer name shows of node (its alpha channel if alpha), fitted, as a QImage."""
    app = natron.getGuiInstance(0)
    viewer_node = app.getNode(name)
    viewer_node.disconnectInput(0)  # connectInput() does not replace a connected input
    viewer_node.connectInput(0, node)
    viewer = app.getViewer(name)
    viewer.setAInput(0)
    channels = NatronEngine.Natron.DisplayChannelsEnum
    viewer.setChannels(channels.eDisplayChannelsA if alpha else channels.eDisplayChannelsRGB)
    viewer.fit()
    viewer.renderCurrentFrame(True)
    wait_idle()
    viewer.redraw()
    wait_idle()
    return pane_image(name)


def montage(images, captions=None, columns=None, spacing=8, scale=True):
    """The images (QImages) side by side, in rows of columns, each with its caption below it, on the window
    colour; as a QImage. With scale, the images are scaled to the height of the first one; otherwise they keep
    their size, aligned at the top."""
    columns = columns or len(images)
    if scale:
        height = images[0].height()
        images = [i if i.height() == height else i.scaledToHeight(height, QtCore.Qt.SmoothTransformation)
                  for i in images]
    else:
        height = max(i.height() for i in images)
    caption_height = 28 if captions else 0
    width = max(sum(i.width() for i in images[r:r + columns]) + spacing * (len(images[r:r + columns]) - 1)
                for r in range(0, len(images), columns))
    rows = (len(images) + columns - 1) // columns
    out = QtGui.QImage(width, rows * (height + caption_height) + (rows - 1) * spacing, QtGui.QImage.Format_RGB32)
    out.fill(main_window().palette().color(QtGui.QPalette.Window))
    painter = QtGui.QPainter(out)
    painter.setPen(main_window().palette().color(QtGui.QPalette.WindowText))
    font = painter.font()
    font.setPixelSize(16)
    painter.setFont(font)
    x = y = 0
    for k, image in enumerate(images):
        if k and k % columns == 0:
            x = 0
            y += height + caption_height + spacing
        painter.drawImage(x, y, image)
        if captions:
            painter.drawText(QtCore.QRect(x, y + height, image.width(), caption_height), QtCore.Qt.AlignCenter,
                             captions[k])
        x += image.width() + spacing
    painter.end()
    return out


def nodes_scene_rect(nodes):
    """The rectangle of the node graph coordinates that holds nodes."""
    rect = QtCore.QRectF()
    for node in nodes:
        x, y = node.getPosition()
        w, h = node.getSize()
        rect = rect.united(QtCore.QRectF(x, y, w, h))
    return rect


def frame_nodes(nodes, graph=None):
    """Centers the node graph widget graph (the project's by default) on all its nodes (the F key), then zooms in
    on nodes (mouse wheel notches, centering on them after each) while they fit, at most to 100%. Natron shows the
    navigator (a thumbnail of the whole graph) while some nodes are out of view: include every node, Backdrops
    included, in nodes."""
    graph = graph or node_graph_widget()
    target = graph.objectName()
    wait_idle()
    for _ in range(2):  # the second time, the graph knows the size of the nodes made just before
        NatronGuiTest.sendKey(target, "F")
        wait_idle()
    # the view does not scroll past the graph's scene rectangle, which ends at the outermost nodes: the margin is
    # kept only where there is room for it
    rect = nodes_scene_rect(nodes).adjusted(-5, -5, 5, 5)
    center = rect.center()

    def visible():
        """The part of the scene that the graph shows."""
        x, y, w, h = NatronGuiTest.getVisibleRect(target)
        return QtCore.QRectF(x, y, w, h)

    def zoom(notch):
        """Zooms by notch wheel notches, then centers the view on the nodes."""
        # the wheel zooms around the cursor; then centering works once the scene is larger than the view
        NatronGuiTest.wheelEvent(target, center.x(), center.y(), notch)
        wait_idle()
        wx, wy, _, _ = NatronGuiTest.getWidgetPosition(target, center.x(), center.y())
        graph.centerOn(graph.mapToScene(graph.viewport().mapFrom(graph, QtCore.QPoint(int(wx), int(wy)))))
        wait_idle()

    for _ in range(30):
        if visible().width() <= graph.width() + 1:  # 100%
            break
        zoom(120)
        if not visible().contains(rect):
            zoom(-120)
            break
    for _ in range(30):  # F zoomed in too far for nodes (they are not all the graph's nodes)
        if visible().contains(rect):
            break
        zoom(-120)


def param_rect(panel_widget, first, last, margin=6):
    """The rectangle of panel_widget (a settings panel) from the row of the parameter first to the row of last."""
    top = min(w.mapTo(panel_widget, QtCore.QPoint(0, 0)).y() for w in param_widgets(first))
    bottom = max(w.mapTo(panel_widget, QtCore.QPoint(0, w.height())).y() for w in param_widgets(last))
    return QtCore.QRect(0, max(0, top - margin), panel_widget.width(), bottom - top + 2 * margin)


def nodes_rect(graph, nodes, margin=30):
    """The rectangle of the node graph widget graph that holds nodes (with margin pixels around them)."""
    rect = QtCore.QRect()
    for node in nodes:
        x, y = node.getPosition()
        w, h = node.getSize()
        x0, y0, _, _ = NatronGuiTest.getWidgetPosition(graph.objectName(), x, y)
        x1, y1, _, _ = NatronGuiTest.getWidgetPosition(graph.objectName(), x + w, y + h)
        top_left = QtCore.QPoint(int(x0), int(y0))
        bottom_right = QtCore.QPoint(int(x1), int(y1))
        rect = rect.united(QtCore.QRect(top_left, bottom_right))
    return rect.adjusted(-margin, -margin, margin, margin).intersected(graph.rect())


def nodes_image(nodes, margin=50, graph=None):
    """Centers the node graph on nodes and returns the part of it that holds them, as a QImage."""
    graph = graph or node_graph_widget()
    frame_nodes(nodes, graph)
    return graph.grab(nodes_rect(graph, nodes, margin)).toImage()


def grab_nodes(nodes, name, margin=50, graph=None):
    """Centers the node graph on nodes and saves an image of the part of it that holds them as OUT/name."""
    graph = graph or node_graph_widget()
    frame_nodes(nodes, graph)
    return grab(graph, name, nodes_rect(graph, nodes, margin))
