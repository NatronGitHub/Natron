# A menu entry registered twice with addMenuCommand() (by Tests/data/menu_commands/initGui.py) runs the function of
# the second registration, with app set to the window's app. The second registration used to store the bare function
# name as the entry's script, so the entry neither set app nor called the function. The entry keeps the shortcut of
# its keybind (the first registration's default, Shift+F7, or the user's from the Shortcut Editor): each registration
# used to set its own default on the entry, here none.
import __main__
import os

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

# initGui.py and the menu entries run in __main__; this script runs in its own namespace
menu_command_calls = getattr(__main__, "menu_command_calls", None)
check(menu_command_calls is not None,
      "Tests/data/menu_commands/initGui.py was not loaded (NATRON_PLUGIN_PATH=%r)" % os.environ.get("NATRON_PLUGIN_PATH"))

windows = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui")
check(len(windows) == 1, "main windows: %r" % windows)


def find_action(widget, path):
    """The action of the menu entry path (a list of texts) under widget (the menu bar), or None."""
    for action in widget.actions():
        if action.text() == path[0]:
            if len(path) == 1:
                return action
            if action.menu() is not None:
                return find_action(action.menu(), path[1:])
    return None


action = find_action(windows[0].menuBar(), ["NatronTest", "Menu Command Twice"])
check(action is not None, "no NatronTest > Menu Command Twice entry in the menu bar")
shortcut = action.shortcut().toString(QtGui.QKeySequence.PortableText)
check(shortcut == "Shift+F7", "the entry's shortcut is %r, not the first registration's Shift+F7" % shortcut)
action.trigger()
wait_idle()
check([name for name, _ in menu_command_calls] == ["second"],
      "the entry ran %r, not natronTestMenuCommandSecond once" % menu_command_calls)
called_app = menu_command_calls[0][1]
check(called_app is not None and called_app.getAppID() == app.getAppID(),
      "the entry did not set app to the window's app: %r" % called_app)
