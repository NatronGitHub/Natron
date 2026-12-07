"""Setting a choice parameter of a Roto shape at a frame returns, and the shape follows it.

ChoiceParam.set(value, frame) on a shape's Life Time (Bezier.getParam("lifeTime")) hung: the Roto node copies
the changed parameter of its selected shape to its own parameter of the same name, which the shape's parameter is
slaved to, and KnobChoice::cloneExtraData() locked its own mutex before asking the other parameter for its active
option, which asked this one again (a self-deadlock). Found by the reference-host conformance tests (Tests/nuke,
case "Roto/lifetime single frame 5").

Skipped when openfx-misc's Roto and Merge are not installed.
"""
import natronheadless

FRAME = 5


def main(app):
    natronheadless.require_plugins("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin")
    node = app.createNode("fr.inria.built-in.Roto")
    natronheadless.check(node is not None, "createNode(Roto) failed")
    bezier = node.getRotoContext().createBezier(20., 20., 0.)
    for x, y in ((80., 20.), (80., 80.)):
        bezier.addControlPoint(x, y)
    bezier.setCurveFinished(True)
    lifetime = bezier.getParam("lifeTime")
    single = list(lifetime.getOptions()).index("Single")
    lifetime.set(single, 0.)  # hung
    natronheadless.check(lifetime.get() == single, "lifeTime is %r, expected %r" % (lifetime.get(), single))
    bezier.getParam("lifeTimeFrame").set(FRAME, 0.)
    for frame, active in ((FRAME - 1, False), (FRAME, True), (FRAME + 1, False)):
        natronheadless.check(bezier.getIsActivated(frame) == active,
                             "the shape is %sactive at frame %d" % ("not " if active else "", frame))


natronheadless.run(main)
