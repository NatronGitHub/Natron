"""The screenshots of devel/groups.rst that show the exported PyPlug (toolbuttonGroup.png, tabMenuGroup.png).

Run it after shots_groups.py, with the PyPlug that it exported in the PyPlug search path
(NATRON_PLUGIN_PATH=<NATRON_DOCSHOTS_DIR of shots_groups.py>/pyplugs). See docshots.py for how to run it.
"""

import re

import NatronGuiTest
from docshots import QtWidgets, grab, grab_menu_over, natron, set_window_size
from natrontest import check, click, open_tab_dialog, wait_idle


app = natron.getGuiInstance(0)
check("org.example.MyBlurGroup" in natron.getPluginIDs(), "the PyPlug org.example.MyBlurGroup is not loaded")
main = set_window_size(1280, 800)

# the Other button of the toolbar, with its menu
buttons = [b for b in main.findChildren(QtWidgets.QToolButton)
           if b.isVisible() and re.sub("<[^>]*>", "", b.toolTip()) == "Other"]  # rich-text tooltips
check(buttons, "no Other button in the toolbar: %r" % [b.toolTip() for b in main.findChildren(QtWidgets.QToolButton)
                                                       if b.isVisible()][:40])
toolbar = buttons[0].parentWidget()
grab_menu_over(toolbar, buttons[0], "toolbuttonGroup.png")

# the Tab menu of the node graph, filtered by "MyBl"
while QtWidgets.QApplication.activePopupWidget() is not None:  # the menu of the toolbar, if still open
    QtWidgets.QApplication.activePopupWidget().close()
    wait_idle()
# Tab works only while the cursor is over the graph (after its enter event): move it there with a click
click("NodeGraph", 300, 300)
dialog = open_tab_dialog()
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Shift+M, Y, Shift+B, L")
wait_idle()
# the list of the matching nodes is inside the dialog
grab(dialog, "tabMenuGroup.png")
NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Escape")
wait_idle()
