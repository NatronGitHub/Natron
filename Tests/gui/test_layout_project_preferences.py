"""The layout saved with a project, and the "Default layout file" preference (panes and windows of #2316).

Guards the two other ways a layout comes back: a project saved with a custom layout (an extra split and a
floating window) brings it back when it is loaded and "Load workspace embedded within projects" is checked,
and keeps the current layout when it is not; and Layout > Restore Default Layout uses the layout file of the
"Default layout file" preference when it is set (here an exported layout), and Natron's own default layout
when it is empty. The test sets the preferences with the Python API (Natron runs with --no-settings).
"""
import os
import shutil
import tempfile

from natronpanes import *

settings = natron.getSettings()
load_workspace = settings.getParam("loadProjectWorkspace")
default_layout_file = settings.getParam("defaultLayout")
check(load_workspace is not None and default_layout_file is not None, "the layout preferences are missing")
saved_preferences = (load_workspace.getValue(), default_layout_file.getValue())

default = layout_description()
n_default = len(pane_widgets())
print("default layout: %r" % (default,))


def make_custom_layout():
    """The Curve Editor in a new pane beside the Node Graph, the Dope Sheet in a floating window."""
    home = pane_of(NODE_GRAPH_LABEL)[0]
    beside = split(home, vertical=False)
    pane_menu(beside, "Curve Editor here")
    floating = split(beside)
    pane_menu(floating, "Dope Sheet Editor here")
    pane_menu(floating, "Float pane")
    return layout_description()


def check_layout(expected, what):
    process_deferred_deletes()
    check(layout_description() == expected, "after %s, the layout is %r, not %r" % (what, layout_description(), expected))
    check_layout_consistent(what)


def load(path, what):
    """Loads the project path in this window: its project is reset first (Natron opens a project in a new window
    unless the current one is empty)."""
    check(app.resetProject(), "cannot reset the project before %s" % what)  # restores the default layout (no viewer)
    wait_idle()  # the reset centers the emptied node graph with a timer (Gui::centerAllNodeGraphsWithTimer())
    check_graph_near_origin("resetting the project before %s" % what)
    loaded = app.loadProject(path)
    check(loaded is not None, "%s: cannot load %s" % (what, path))
    check(natron.getInstance(1) is None, "%s opened another window" % what)
    check_graph_near_origin(what)
    wait_idle()
    check_graph_near_origin(what)


def check_graph_near_origin(what):
    """The scene of the node graph stays near the origin: up to Natron 2.5, centering an empty graph moved its root,
    and the nodes created next, by about 2^31 (and the navigator then drew a huge image of the scene)."""
    graphs = [w for w in QtWidgets.QApplication.allWidgets() if class_name(w) == "Natron::NodeGraph"]
    check(len(graphs) == 1, "found %d node graphs" % len(graphs))
    r = graphs[0].sceneRect()
    check(max(abs(r.left()), abs(r.top()), abs(r.right()), abs(r.bottom())) < 1e8,
          "after %s, the scene of the node graph is (%g, %g, %g x %g): moved far away" % (what, r.x(), r.y(), r.width(), r.height()))


root = tempfile.mkdtemp(prefix="natron-test-layout-project-")
try:
    # 1. a project saved with a custom layout
    custom = make_custom_layout()
    print("custom layout: %r" % (custom,))
    check(custom != default and len(custom[1]) == 1, "the custom layout has %d floating windows" % len(custom[1]))
    project = os.path.join(root, "layout.ntp")
    check(app.saveProjectAs(project) and os.path.isfile(project), "cannot save the project %s" % project)

    # 2. loaded with "Load workspace embedded within projects" unchecked: the layout stays the current one
    load_workspace.setValue(False)
    load(project, "loading the project without its workspace")
    check_layout(default, "loading the project without its workspace")

    # 3. loaded with it checked: the layout of the project comes back, floating window included
    load_workspace.setValue(True)
    load(project, "loading the project with its workspace")
    check_layout(custom, "loading the project with its workspace")

    # 4. the "Default layout file" preference: Restore Default Layout uses it when set
    path = os.path.join(root, "custom.nl")
    NatronGuiTest.setDialogAnswers([type_file_name(path)])
    choose_in_menu_bar("Layout", "Export Layout...")
    check(os.path.isfile(path), "Export Layout did not write %s" % path)
    default_layout_file.setValue("")
    choose_in_menu_bar("Layout", "Restore Default Layout")
    check_layout(default, "Restore Default Layout without a default layout file")
    check(len(pane_widgets()) == n_default, "%d panes alive, %d at the start" % (len(pane_widgets()), n_default))
    default_layout_file.setValue(path)
    choose_in_menu_bar("Layout", "Restore Default Layout")
    check_layout(custom, "Restore Default Layout with the default layout file %s" % path)
    default_layout_file.setValue("")
    choose_in_menu_bar("Layout", "Restore Default Layout")
    check_layout(default, "Restore Default Layout after the default layout file was unset")
finally:
    load_workspace.setValue(saved_preferences[0])
    default_layout_file.setValue(saved_preferences[1])
    shutil.rmtree(root, ignore_errors=True)
print("the layout comes back with its project, and from the default layout file")
