# A viewer with no area renders nothing, without an error: in a pane at its minimum height (a small screen, or two
# viewers stacked), the image area of the viewer may be 0 pixels high, and its render computed the region displayed
# with its last pixel row before its first one, which a build with assertions aborted on (RectI's x2 >= x1, y2 >= y1).
# Once the viewer has an area again, it displays the image.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

QtCore, QtGui, QtWidgets = qt_modules()
QWIDGETSIZE_MAX = (1 << 24) - 1

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
areas = find_widgets(lambda w: w.metaObject().className() == "Natron::ViewerGL")
check(len(areas) == 1, "%d viewer image areas" % len(areas))
area = areas[0]
area.setMaximumHeight(0)  # what a pane at its minimum height leaves it
wait_idle()
check(area.height() == 0, "the viewer image area is %d pixels high, not 0" % area.height())
check(viewer.connectInput(0, gen), "the viewer cannot show the generator")  # renders it
wait_idle()
area.setMaximumHeight(QWIDGETSIZE_MAX)
wait_idle()
check(area.height() > 0, "the viewer image area is still 0 pixels high")
fit_viewer()
x, y = rod_center(gen)
red = displayed_red(x, y)
check(abs(red - srgb8(0.5)) <= 1, "once it has an area, the viewer displays %d at the centre, not %d"
      % (red, srgb8(0.5)))
