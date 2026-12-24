# The viewer's active view (its Views menu, ViewerTab::updateViewsMenu()) keeps its view, found by name, when the
# project's views change: after a reorder, or after a view before it is removed, the viewer shows the same view at
# its new index. It used to keep the index, so the viewer showed another view. A renamed active view keeps its index.
# The test also checks the pixels that the viewer shows: a JoinViews node gives the Center view the 0.5 grey of a
# Generator and the other views no image, and the viewer shows the grey only on Center. When Center is removed
# while the viewer shows it, the viewer shows Left, without the grey: the views change queues a render of the
# viewers (Project::onKnobValueChanged(), AppManager::clearAllCaches()), which reads the view set by the menu.
from natrontest import *

require_plugin(GENERATOR)
viewer = app.getViewer("Viewer1")
check(viewer is not None, "no Viewer1")


def set_views(names):
    app.getProjectParam("viewsList").setValue("".join("<Name>%s</Name>" % name for name in names))
    wait_idle()


GREY = srgb8(0.5)


def check_grey(expected, what):
    red = displayed_red(cx, cy)
    if expected:
        check(abs(red - GREY) <= 2, "%s: the viewer shows %d instead of the grey of Center (%d)" % (what, red, GREY))
    else:
        check(abs(red - GREY) > 20, "%s: the viewer still shows the grey of Center (%d)" % (what, red))


set_views(["Left", "Right", "Center"])
gen = app.createNode(GENERATOR)
join = app.createNode("fr.inria.built-in.JoinViews")
center = [i for i in range(join.getMaxInputCount()) if join.getInputLabel(i) == "Center"]
check(len(center) == 1, "no Center input on JoinViews")
check(join.connectInput(center[0], gen), "cannot connect the Generator to the Center input of JoinViews")
viewer_node(app).connectInput(0, join)
cx, cy = rod_center(gen)
viewer.setCurrentView(2)  # Center
wait_idle()
fit_viewer()
check(viewer.getCurrentView() == 2, "the active view is %d instead of Center (2)" % viewer.getCurrentView())
check_grey(True, "on Center")
viewer.setCurrentView(0)  # Left
wait_idle()
check_grey(False, "on Left")
viewer.setCurrentView(2)
wait_idle()
check_grey(True, "back on Center")

set_views(["Center", "Left", "Right"])
check(viewer.getCurrentView() == 0, "after the reorder, the active view is %d instead of Center (0)" % viewer.getCurrentView())
check_grey(True, "after the reorder")

# the active view removed: the viewer shows the view now at its index, Left, which has no image
set_views(["Left", "Right"])
check(viewer.getCurrentView() == 0, "after Center was removed, the active view is %d instead of Left (0)"
      % viewer.getCurrentView())
check_grey(False, "after Center was removed")
set_views(["Center", "Left", "Right"])

viewer.setCurrentView(2)  # Right
wait_idle()
set_views(["Center", "Right"])
check(viewer.getCurrentView() == 1, "after Left was removed, the active view is %d instead of Right (1)"
      % viewer.getCurrentView())

set_views(["Center", "Rightmost"])
check(viewer.getCurrentView() == 1, "after Right was renamed, the active view is %d instead of 1" % viewer.getCurrentView())
print("viewer views menu OK")
set_views(["Main"])
