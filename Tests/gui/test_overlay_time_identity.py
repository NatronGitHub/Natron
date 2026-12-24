# Regression test for #254 (https://github.com/NatronGitHub/Natron/issues/254): the overlay of a node upstream of an
# identity node is drawn at the identity time of that node, the time its output comes from, not at the first frame it
# says it needs. The two disagree for a plug-in with a bug (FrameBlend of openfx-misc with a range of one frame gave
# the time asked as its identity time, and the frame of its range as the frame needed); the frames needed are only
# what its render action would read, and an identity is not rendered (kOfxImageEffectActionIsIdentity). The
# renders follow the identity time (Tests/IdentityFramesNeeded_Test.cpp).
# Generator -> OverlayDrag -> IdentityFrames (an identity at t + identityOffset that needs the frame neededFrame) ->
# Viewer, at the viewer's frame 5.
import NatronGuiTest
from natrontest import *

DRAG = "net.natron.test.OverlayDrag"
IDENTITY = "net.natron.test.IdentityFrames"
FRAME = 5
require_plugin(GENERATOR)
require_plugin(DRAG)
require_plugin(IDENTITY)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
drag = app.createNode(DRAG)
check(gen is not None and drag is not None, "createNode failed")
for i in range(drag.getMaxInputCount()):
    drag.disconnectInput(i)
check(drag.connectInput(0, gen), "could not connect %s" % drag.getScriptName())
identity = app.createNode(IDENTITY)
check(identity is not None, "createNode(%s) failed" % IDENTITY)
identity.disconnectInput(0)
check(identity.connectInput(0, drag), "could not connect IdentityFrames")
viewer.disconnectInput(0)
check(viewer.connectInput(0, identity), "could not connect the viewer")
app.timelineSetTime(FRAME)
wait_idle(60.0)
fit_viewer()
open_settings_panel(drag)


def drawn_time(what):
    app.getViewer("Viewer1").redraw()
    wait_idle()
    times = dict((o["node"], o["time"]) for o in NatronGuiTest.getOverlayInfo("Viewer1") if o["kind"] == "ofx")
    print("%s: %r" % (what, times))
    return times.get(drag.getScriptName())


for offset, needed in ((0.0, -5.0), (-2.0, 7.0)):
    identity.getParam("identityOffset").setValue(offset)
    identity.getParam("neededFrame").setValue(needed)
    wait_idle()
    what = "identity at %+g frames, needs frame %g" % (offset, needed)
    t = drawn_time(what)
    check(t == FRAME + offset, "%s: the overlay upstream was drawn at %r, not at the identity time %r" % (what, t, FRAME + offset))
