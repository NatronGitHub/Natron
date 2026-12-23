# Preferences (found with #3252, https://github.com/NatronGitHub/Natron/issues/3252): the colours of
# Preferences > Appearance apply as soon as they are changed. The Expression colour (the background of a
# parameter driven by an expression) is one of the colours of the application stylesheet: changing it gives the
# stylesheet its new value, as the other stylesheet colours do.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
qapp = QtWidgets.QApplication.instance()
settings = natron.getSettings()


def rgb(r, g, b):
    """The text of a colour in the application stylesheet (Gui::loadStyleSheet())."""
    return "rgb(%d,%d,%d)" % (r, g, b)


def set_color(name, r, g, b):
    """Sets the colour preference name to the 8-bit colour (r, g, b)."""
    param = settings.getParam(name)
    check(param is not None, "no %s preference" % name)
    param.set(r / 255., g / 255., b / 255., 1.)


def values(name):
    param = settings.getParam(name)
    return [param.getValue(i) for i in range(3)]


def restore(name, rgb_values):
    settings.getParam(name).set(rgb_values[0], rgb_values[1], rgb_values[2], 1.)


expr = values("exprColor")
set_color("exprColor", 21, 43, 65)
wait_idle()
check(rgb(21, 43, 65) in qapp.styleSheet(), "the stylesheet doesn't have the new Expression colour")
restore("exprColor", expr)
wait_idle()
check(rgb(21, 43, 65) not in qapp.styleSheet(), "the stylesheet still has the changed Expression colour")
