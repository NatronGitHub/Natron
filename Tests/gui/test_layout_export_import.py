"""Layout > Export Layout, Restore Default Layout and Import Layout (panes and windows of #2316).

Guards the layout menu: a layout with an extra split and a floating window is exported to a file
(the file dialog answered with a path), Restore Default Layout brings back the layout of the start (no
floating window, the closed panes deleted), and Import Layout brings back the exported layout, panes,
tabs and floating window included. GuiApp.getActiveTabWidget() (the pane last entered by the mouse)
must not return a pane that the restore deleted (up to Natron 2.5, it returned the deleted pane).
"""
import os
import shutil
import tempfile

from natronpanes import *

default = layout_description()
print("default layout: %r" % (default,))
n_default = len(pane_widgets())

# a custom layout: the Curve Editor in a new pane beside the Node Graph, the Dope Sheet in a floating window
home = pane_of(NODE_GRAPH_LABEL)[0]
beside = split(home, vertical=False)
pane_menu(beside, "Curve Editor here")
floating = split(beside)
pane_menu(floating, "Dope Sheet Editor here")
pane_menu(floating, "Float pane")
custom = layout_description()
print("custom layout: %r" % (custom,))
check(custom != default and len(custom[1]) == 1, "the custom layout has %d floating windows" % len(custom[1]))

root = tempfile.mkdtemp(prefix="natron-test-layout-")
try:
    path = os.path.join(root, "custom.nl")
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([type_file_name(path)])
    choose_in_menu_bar("Layout", "Export Layout...")
    check(os.path.isfile(path), "Export Layout did not write %s (dialogs: %r)" % (path, NatronGuiTest.getDialogLog()))

    # the pane last entered by the mouse is one that the restore deletes
    c = pane_widget(beside).rect().center()
    NatronGuiTest.penEvent(beside, "move", c.x(), c.y(), "none")
    active = app.getActiveTabWidget()
    check(active is not None and active.getScriptName() == beside, "the active pane is not %s" % beside)

    choose_in_menu_bar("Layout", "Restore Default Layout")
    process_deferred_deletes()
    check(layout_description() == default, "Restore Default Layout gave %r, not %r" % (layout_description(), default))
    check(len(pane_widgets()) == n_default, "%d panes alive after Restore Default Layout, %d at the start"
          % (len(pane_widgets()), n_default))
    check_layout_consistent("Restore Default Layout")
    active = app.getActiveTabWidget()
    if active is not None:  # a pane of the restored layout: its functions work
        check(active.getScriptName() in open_pane_names(), "the active pane %r is not open" % active.getScriptName())

    NatronGuiTest.setDialogAnswers([type_file_name(path)])
    choose_in_menu_bar("Layout", "Import Layout...")
    process_deferred_deletes()
    check(layout_description() == custom, "Import Layout gave %r, not the exported %r" % (layout_description(), custom))
    check_layout_consistent("Import Layout")
    log = NatronGuiTest.getDialogLog()
    check(all(d["type"] == "dialog" and d["answer"] == "handler" for d in log), "dialogs: %r" % log)
finally:
    shutil.rmtree(root, ignore_errors=True)
print("the layout was exported, reset to the default and imported back")
