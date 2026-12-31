# Node Graph, right-click menu (#2981, https://github.com/NatronGitHub/Natron/issues/2981): a node created from the
# plug-in menus at its end goes where the menu was opened, as with the Tab dialog. It used to go to the centre of the
# view, as from the toolbar, which has the same menus. With a node selected, it is still placed below that node and
# connected to it. The menu opens at the pointer, to the pixel.
import NatronGuiTest
from natrontest import *


QtCore, QtGui, QtWidgets = qt_modules()
_menus = []


def choose_dot(title, text, class_name):
    """The answer to the menu: note where it opened, and choose Other > Dot."""
    del title, text, class_name  # unused
    menu = QtWidgets.QApplication.activePopupWidget()
    _menus.append(QtCore.QRect(menu.pos(), menu.size()))
    return "Other/Dot"


def create_from_menu(x, y):
    """Right-click at (x, y) in the node graph and choose Other > Dot; return the node created."""
    before = set(n.getScriptName() for n in app.getChildren())
    _menus[:] = []
    NatronGuiTest.setDialogAnswers([choose_dot])
    click("NodeGraph", x, y, button="right")
    created = [n for n in app.getChildren() if n.getScriptName() not in before]
    check([n.getPluginID() for n in created] == [DOT], "the menu created %r" % [n.getPluginID() for n in created])
    return created[0]


left, top, width, height = NatronGuiTest.getVisibleRect()

# the menu opens at the pointer, to the pixel: it used to open one pixel up and to the left of it, by the frame of the
# node graph (the click, in the coordinates of the view's viewport, was mapped to the screen as if it were in those of
# the view). With many plug-ins, or on a small screen, the menu may be too tall to fit below the pointer: Qt then moves
# it up, inside the screen. Qt keeps a menu in the available part of the screen (without the macOS menu bar and Dock),
# or in the whole screen where the platform says so (QPlatformTheme::UseFullScreenForPopupMenu, on X11): a menu that
# fits below the pointer in the available part opens at the pointer everywhere.
x, y = left + width * 0.2, top + height * 0.25
create_from_menu(x, y)
pointer = graph_to_global(x, y)
check(len(_menus) == 1, "the right-click menu was shown %d times" % len(_menus))
menu = _menus[0]
screen = QtGui.QGuiApplication.screenAt(pointer)
check(menu.x() == pointer.x(),
      "the right-click menu opened at x = %d, not at the pointer, x = %d" % (menu.x(), pointer.x()))
if pointer.y() + menu.height() <= screen.availableGeometry().bottom() + 1:
    check(menu.y() == pointer.y(),
          "the right-click menu opened at y = %d, not at the pointer, y = %d" % (menu.y(), pointer.y()))
elif (QtGui.QGuiApplication.platformName() == "xcb" and pointer.y() + menu.height() <= screen.geometry().bottom() + 1
      and menu.y() == pointer.y()):
    # on X11, it fits below the pointer in the whole screen, where the platform keeps popups (UseFullScreenForPopupMenu)
    check(screen.geometry().contains(menu), "the right-click menu %r, opened at the pointer %r, leaves the screen %r"
          % (menu, pointer, screen.geometry()))
else:
    check(menu.y() < pointer.y() and screen.geometry().contains(menu),
          "the right-click menu %r, too tall to open below the pointer %r in the available part %r of the screen, is "
          "not moved up inside the screen %r" % (menu, pointer, screen.availableGeometry(), screen.geometry()))

for fx, fy in ((0.2, 0.25), (0.8, 0.7)):
    x, y = left + width * fx, top + height * fy
    app.clearSelection()
    dot = create_from_menu(x, y)
    cx, cy = node_center(dot)
    check(abs(cx - x) < 50 and abs(cy - y) < 50,
          "the menu opened at (%g, %g) created the Dot at (%g, %g)" % (x, y, cx, cy))

# with a node selected: below it, connected to it
app.clearSelection()
app.selectNode(dot, True)
wait_idle()
below = create_from_menu(left + width * 0.2, top + height * 0.6)
check(input_name(below, 0) == dot.getScriptName(), "the new Dot is connected to %r" % input_name(below, 0))
check(abs(node_center(below)[0] - node_center(dot)[0]) < 50 and node_center(below)[1] > node_center(dot)[1],
      "the new Dot is at %r, not below %r" % (node_center(below), node_center(dot)))
