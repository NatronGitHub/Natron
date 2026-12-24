# The Display > Viewer(s) > View > Display View N menu items of a project with more than two views: each item shows
# its view in the viewers. "Display View 9" and "Display View 10" showed views 7 and 8 (#3018,
# https://github.com/NatronGitHub/Natron/issues/3018).
from natronpanes import *

QtCore, QtGui, QtWidgets = qt_modules()

N_VIEWS = 10

app.getProjectParam("viewsList").setValue("".join("<Name>view%d</Name>" % (i + 1) for i in range(N_VIEWS)))
wait_idle()
viewer = app.getViewer("Viewer1")
check(viewer is not None, "no Viewer1")


def display_view_action(n):
    """The item "Display View n" of the menu Display > Viewer(s) > View, through the menus: Gui.updateViewsActions()
    replaces the items, and findChildren() may give the wrapper of a deleted one."""
    path = ["Display", "Viewer(s)", "View", "Display View %d" % n]
    actions = keep(main_window().menuBar()).actions()
    for i, text in enumerate(path):
        found = [a for a in actions if a.text().replace("&", "") == text]
        check(len(found) == 1, "%d items %r in the menu %r" % (len(found), text, path[:i]))
        if i == len(path) - 1:
            return found[0]
        check(found[0].menu() is not None, "%r is not a menu" % text)
        actions = keep(found[0].menu()).actions()


# from the last view down, so that every item changes the current view
for n in range(N_VIEWS, 0, -1):
    display_view_action(n).trigger()
    wait_idle()
    check(viewer.getCurrentView() == n - 1,
          "Display View %d shows the view index %d, not %d" % (n, viewer.getCurrentView(), n - 1))
