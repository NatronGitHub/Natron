# Regression test of a control point added after the last one of a periodic parametric curve (the curves of
# HueCorrect's Hue parameter, net.sf.openfx.HueCorrect in openfx-misc, are periodic over hues 0 to 6). A double click on
# a curve adds a control point there and drags it while the button is held (CurveWidget::addKey()); after the last
# control point of a periodic curve, its next neighbour is the first one, one period later. addKey() set that
# neighbour without hasNext, so the drag was not bounded by it: the new control point went past it, to the other side
# of the first control point as the user sees the curve, and its right derivative handle was sized without it, until
# the first change of the curve refreshed the neighbours.
import NatronGuiTest
from natrontest import *

PLUGIN = "net.sf.openfx.HueCorrect"
require_plugin(PLUGIN)
node = app.createNode(PLUGIN)
hue = node.getParam("hue")
SAT = 1  # the "sat" curve (kCurveSat), its default at 1 like the others but Hue (0) and Sat thrsh (0)
PERIOD = 6.0
FIRST, LAST, VALUE = 0.1, 4.5, 1.8  # above the other curves, so that the double click is on this one
hue.deleteAllControlPoints(SAT)
hue.addControlPoint(SAT, FIRST, VALUE)
hue.addControlPoint(SAT, LAST, VALUE)
open_settings_panel(node)
wait_idle()
PC = "ParametricCurves.hue"
ADD = 5.0  # after the last control point; the next one is the first, at FIRST + PERIOD = 6.1
check(is_visible_in(PC, ADD, VALUE), "the curve at (%g, %g) is not in its view" % (ADD, VALUE))


def times():
    out = []
    for i in range(hue.getNControlPoints(SAT)):
        status, x, y, left, right = hue.getNthControlPoint(SAT, i)
        out.append(round(x, 4))
    return out


# a double click on the curve, then a fast drag to the right, past the wrapped first control point, in one move before
# the release: that move uses the neighbours that addKey() set (each move refreshes them, through the curve change)
click(PC, ADD, VALUE)
NatronGuiTest.penEvent(PC, "doubleclick", ADD, VALUE, "left")
END = FIRST + PERIOD + 0.4
NatronGuiTest.penEvent(PC, "move", END, VALUE, "left")
NatronGuiTest.penEvent(PC, "release", END, VALUE, "left")
wait_idle()
got = times()
check(len(got) == 3 and got[:2] == [FIRST, LAST], "the double click on the curve gave the control points %r" % got)
check(got[2] > ADD + 0.5, "the drag from %g to %g did not move the added control point: %r" % (ADD, END, got))
check(LAST < got[2] < FIRST + PERIOD,
      "the control point added at %g and dragged to %g is at %g, past the next control point, the first one one "
      "period later (%g)" % (ADD, END, got[2], FIRST + PERIOD))
