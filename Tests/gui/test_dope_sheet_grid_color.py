# Regression test of the Dope Sheet colours (#3252, https://github.com/NatronGitHub/Natron/issues/3252): the
# vertical grid lines of the Dope Sheet are drawn in Preferences > Appearance > Dope Sheet > "Sheet grid color",
# and its frame numbers in "Sheet scale color", as the Curve Editor draws its own grid and scale. The grid lines
# used to be drawn in the scale colour, and "Sheet grid color" coloured nothing.
# With a black background, a blue grid and green frame numbers, the Dope Sheet shows blue lines and green text.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
settings = natron.getSettings()

# the colours of the test, and the ones that would hide them (the project bounds and the playhead, drawn over
# the grid) set to the background colour
COLORS = {
    "dopesheetBackground": (0., 0., 0.),
    "timelineBound": (0., 0., 0.),
    "timelinePlayhead": (0., 0., 0.),
    "dopesheetGrid": (0., 0., 1.),
    "dopesheetScale": (0., 1., 0.),
}
saved = {}
for name, rgb in COLORS.items():
    param = settings.getParam(name)
    check(param is not None, "no %s preference" % name)
    saved[name] = [param.getValue(i) for i in range(3)]
    param.set(rgb[0], rgb[1], rgb[2], 1.)

views = find_widgets(lambda w: w.metaObject().className() == "Natron::DopeSheetView")
check(len(views) == 1, "DopeSheetView widgets: %d" % len(views))
view = views[0]
show_tab("DopeSheetEditor")
view.update()
wait_idle()
image = view.grab().toImage().convertToFormat(QtGui.QImage.Format_RGB32)
check(image.width() > 10 and image.height() > 10, "the Dope Sheet is %dx%d" % (image.width(), image.height()))


def counts():
    """The numbers of blue (grid) and green (frame numbers) pixels of the Dope Sheet, and of the other non-black
    pixels."""
    blue = green = other = 0
    for y in range(image.height()):
        for x in range(image.width()):
            c = QtGui.QColor(image.pixel(x, y))
            r, g, b = c.red(), c.green(), c.blue()
            if r + g + b < 30:
                continue
            if b > 60 and r < 20 and g < 20:
                blue += 1
            elif g > 60 and r < 20 and b < 20:
                green += 1
            else:
                other += 1
    return blue, green, other


blue, green, other = counts()
print("Dope Sheet %dx%d: %d grid (blue) pixels, %d frame number (green) pixels, %d other pixels"
      % (image.width(), image.height(), blue, green, other))
# the strongest grid lines (alpha 1) cross the whole height of the view
check(blue >= image.height(), "the grid lines are not in the grid colour: %d blue pixels" % blue)
check(green > 0, "the frame numbers are not in the scale colour: no green pixels")

for name, rgb in saved.items():
    settings.getParam(name).set(rgb[0], rgb[1], rgb[2], 1.)
wait_idle()
