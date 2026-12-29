# The initGui.py of gui.menu_command_twice (on its NATRON_PLUGIN_PATH): it registers the same menu entry twice with
# addMenuCommand(), the first time with the shortcut Shift+F7, the second time with another function, which replaces
# the first one, and no shortcut, which leaves the first one's. The test checks the shortcut, triggers the entry and
# reads menu_command_calls.
import sys

import NatronGui

if "PySide6.QtCore" in sys.modules:
    from PySide6 import QtCore
else:
    from PySide2 import QtCore

menu_command_calls = []


def natronTestMenuCommandFirst():
    menu_command_calls.append(("first", app))


def natronTestMenuCommandSecond():
    menu_command_calls.append(("second", app))


NatronGui.natron.addMenuCommand("NatronTest/Menu Command Twice", "natronTestMenuCommandFirst",
                                QtCore.Qt.Key.Key_F7, QtCore.Qt.KeyboardModifier.ShiftModifier)
NatronGui.natron.addMenuCommand("NatronTest/Menu Command Twice", "natronTestMenuCommandSecond")
