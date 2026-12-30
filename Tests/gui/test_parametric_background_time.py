# The parameter interacts are drawn at the current frame, and drawn again when it changes: kOfxInteractActionDraw has
# "kOfxPropTime the effect time at which changed occurred" in its inArgs (ofxInteract.h). The background interact of a
# parametric parameter (kOfxParamPropParametricInteractBackground, drawn by the curve widget of the parameter in its
# settings panel) was always drawn at time 0, and neither it nor a parameter interact (kOfxParamPropInteractV1) was
# drawn again when the frame changed, so that a plug-in whose interact depends on the time showed an old frame. The
# background interact of "curve" and the parameter interact of "custom", in net.natron.test.GuiConformance
# (Tests/OfxTestPlugin/NatronTestPluginGuiConformance.cpp), record the time of their last Draw action.
from natrontest import *

PLUGIN = "net.natron.test.GuiConformance"
require_plugin(PLUGIN)


def drawn_times(frame):
    """The time of the Draw action of each interact after the timeline moves to frame, which redraws them."""
    draws = dict((name, test_plugin_counter("GuiConformance.%sDraw" % name)) for name in ("background", "param"))
    app.timelineSetTime(frame)
    times = {}
    for name in ("background", "param"):
        check(wait_until(lambda: test_plugin_counter("GuiConformance.%sDraw" % name) > draws[name], 10.0),
              "frame %d: the %s interact was not drawn again" % (frame, name))
        times[name] = test_plugin_counter("GuiConformance.%sTime" % name) / 1000.0
    return times


node = app.createNode(PLUGIN)
check(node is not None, "createNode(%s) failed" % PLUGIN)
open_settings_panel(node)
for frame in (7, 12):
    times = drawn_times(frame)
    print("frame %d: interacts drawn at %r" % (frame, times))
    for name, t in times.items():
        check(t == frame, "the %s interact was drawn at time %g, not at the current frame %d" % (name, t, frame))
