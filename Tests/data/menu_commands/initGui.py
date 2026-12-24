# The initGui.py of gui.menu_command_twice (on its NATRON_PLUGIN_PATH): it registers the same menu entry twice with
# addMenuCommand(), the second time with another function, which replaces the first one. The test triggers the entry
# and reads menu_command_calls.
import NatronGui

menu_command_calls = []


def natronTestMenuCommandFirst():
    menu_command_calls.append(("first", app))


def natronTestMenuCommandSecond():
    menu_command_calls.append(("second", app))


NatronGui.natron.addMenuCommand("NatronTest/Menu Command Twice", "natronTestMenuCommandFirst")
NatronGui.natron.addMenuCommand("NatronTest/Menu Command Twice", "natronTestMenuCommandSecond")
