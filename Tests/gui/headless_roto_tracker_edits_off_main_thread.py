"""The functions that edit the Roto items and the tracks raise RuntimeError off the main thread (#2523).

A render callback (afterFrameRender) runs on a render thread, while other threads may render the shapes, whose
internal nodes the Roto node creates and connects. Creating, moving, renaming or removing an item, or editing the
points of a shape there aborted a Debug build on an assertion, and changed the shapes under the renders in a Release
build. They now raise RuntimeError, as the functions that edit the graph do (headless_graph_edits_off_main_thread.py),
and nothing changes. The same functions work on the main thread, and the parameters of a shape can be set on any
thread.

Skipped without the plug-ins of openfx-misc that a RotoPaint needs, or openfx-io's WriteOIIO, or without OCIO.
"""
import os
import tempfile
import threading

import NatronEngine

import natronheadless
from natronheadless import check

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
WRITER = "fr.inria.openfx.WriteOIIO"
ROTO_PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.ConstantPlugin")
STROKE = NatronEngine.Natron.RotoStrokeType
CONSTANT = NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeConstant
MULTIPLY = NatronEngine.Natron.MergingFunctionEnum.eMergeMultiply

# What the callback saw: the edits that raised, and the ones that didn't
seen = {"raised": [], "not_raised": [], "off_main": []}


def edits(app):
    """The edits to try, by name. Each one would change the items of the RotoPaint node, or the tracks."""
    roto = app.getNode("EditRoto").getRotoContext()
    layer = roto.getItemByName("EditLayer")
    child = roto.getItemByName("EditChild")
    shape = roto.getItemByName("EditShape")
    stroke = roto.getItemByName("EditStroke")
    tracker = app.getNode("EditTracker").getTrackerContext()
    track = tracker.getTrackByName("EditTrack")
    return [
        ("Roto.createLayer", roto.createLayer),
        ("Roto.createBezier", lambda: roto.createBezier(1., 1., 1.)),
        ("Roto.createOpenBezier", lambda: roto.createOpenBezier(1., 1., 1.)),
        ("Roto.createEllipse", lambda: roto.createEllipse(8., 8., 4., True, 1.)),
        ("Roto.createRectangle", lambda: roto.createRectangle(2., 2., 4., 1.)),
        ("Roto.createStroke", lambda: roto.createStroke(STROKE.eRotoStrokeTypeSolid)),
        ("StrokeItem.addStroke", lambda: stroke.addStroke([[1., 1., 1., 0.], [5., 5., 1., 1.]])),
        ("ItemBase.setLabel", lambda: shape.setLabel("Relabelled")),
        ("ItemBase.setLocked", lambda: shape.setLocked(True)),
        ("ItemBase.setVisible", lambda: shape.setVisible(False)),
        ("BezierCurve.setCurveFinished", lambda: shape.setCurveFinished(False)),
        ("BezierCurve.addControlPoint", lambda: shape.addControlPoint(3., 12.)),
        ("BezierCurve.addControlPointOnSegment", lambda: shape.addControlPointOnSegment(0, 0.5)),
        ("BezierCurve.movePointByIndex", lambda: shape.movePointByIndex(0, 1., 2., 2.)),
        ("BezierCurve.moveFeatherByIndex", lambda: shape.moveFeatherByIndex(0, 1., 2., 2.)),
        ("BezierCurve.moveLeftBezierPoint", lambda: shape.moveLeftBezierPoint(0, 1., 2., 2.)),
        ("BezierCurve.moveRightBezierPoint", lambda: shape.moveRightBezierPoint(0, 1., 2., 2.)),
        ("BezierCurve.setPointAtIndex", lambda: shape.setPointAtIndex(0, 1., 5., 5., 5., 5., 5., 5.)),
        ("BezierCurve.setFeatherPointAtIndex", lambda: shape.setFeatherPointAtIndex(0, 1., 5., 5., 5., 5., 5., 5.)),
        ("BezierCurve.setPointBroken", lambda: shape.setPointBroken(0, True)),
        ("BezierCurve.setFeatherPointBroken", lambda: shape.setFeatherPointBroken(0, True)),
        ("BezierCurve.setKeyframeInterpolation", lambda: shape.setKeyframeInterpolation(1., CONSTANT)),
        ("BezierCurve.setActivated", lambda: shape.setActivated(1., False)),
        ("BezierCurve.setOpacity", lambda: shape.setOpacity(0.5, 1.)),
        ("BezierCurve.setFeatherDistance", lambda: shape.setFeatherDistance(3., 1.)),
        ("BezierCurve.setFeatherFallOff", lambda: shape.setFeatherFallOff(2., 1.)),
        ("BezierCurve.setColor", lambda: shape.setColor(1., 0., 1., 0.)),
        ("BezierCurve.setCompositingOperator", lambda: shape.setCompositingOperator(MULTIPLY)),
        ("BezierCurve.setOverlayColor", lambda: shape.setOverlayColor(0., 1., 0.)),
        ("BezierCurve.removeControlPointByIndex", lambda: shape.removeControlPointByIndex(0)),
        ("Layer.addItem", lambda: layer.addItem(shape)),
        ("Layer.insertItem", lambda: layer.insertItem(0, shape)),
        ("Layer.removeItem", lambda: layer.removeItem(child)),
        ("ItemBase.setScriptName", lambda: shape.setScriptName("Renamed")),
        ("Tracker.createTrack", tracker.createTrack),
        ("Tracker.createTrack", lambda: tracker.createTrack(False)),
        ("Track.setLabel", lambda: track.setLabel("Relabelled")),
        ("Track.setScriptName", lambda: track.setScriptName("Renamed")),
    ]


def state(app):
    """What the edits would change."""
    roto = app.getNode("EditRoto").getRotoContext()
    tracker = app.getNode("EditTracker").getTrackerContext()

    def items(layer):
        # (getChildren() gives an ItemBase for a layer: getItemByName() gives the Layer)
        children = [roto.getItemByName(i.getScriptName()) for i in layer.getChildren()]
        return [(i.getScriptName(), i.getLabel(), i.getLocked(), i.getVisible(),
                 items(i) if isinstance(i, NatronEngine.Layer) else None) for i in children]

    shape = roto.getItemByName("EditShape")
    points = []
    if shape is not None:
        points = [(shape.getControlPointPosition(i, 1.), shape.getFeatherPointPosition(i, 1.), shape.isPointBroken(i),
                   shape.isFeatherPointBroken(i)) for i in range(shape.getNumControlPoints())]
        color, overlay = shape.getColor(1.), shape.getOverlayColor()
        points += [shape.isCurveFinished(), shape.getKeyframeInterpolation(1.),
                   shape.getActivatedParam().getValueAtTime(1.),
                   shape.getOpacity(1.), shape.getFeatherDistance(1.), shape.getFeatherFallOff(1.),
                   (color.r, color.g, color.b), shape.getCompositingOperator(), (overlay.r, overlay.g, overlay.b)]
    return (items(roto.getBaseLayer()), points, roto.getItemByName("EditStroke").getNumStrokes(),
            [(t.getScriptName(), t.getLabel()) for t in tracker.getAllTracks()])


def edit_in_callback(frame, thisNode, app):
    """afterFrameRender: every edit raises, and the opacity of a shape is set through its parameter."""
    del frame, thisNode, app  # unused
    seen["off_main"].append(threading.current_thread() is not threading.main_thread())
    for name, edit in seen["edits"]:
        try:
            edit()
        except RuntimeError as e:
            check(str(e).startswith(name + "() must be called from the main thread"), "%s: %s" % (name, e))
            seen["raised"].append(name)
        else:
            seen["not_raised"].append(name)
    seen["param"].set(0.25)


def make_items(app):
    """A RotoPaint node with a layer that has a child, a shape and a stroke, and a Tracker with a track."""
    node = app.createNode("fr.inria.built-in.RotoPaint")
    check(node is not None and node.setScriptName("EditRoto"))
    roto = node.getRotoContext()
    layer = roto.createLayer()
    layer.setScriptName("EditLayer")
    child = roto.createEllipse(8., 8., 4., True, 1.)
    child.setScriptName("EditChild")
    layer.addItem(child)
    shape = roto.createBezier(2., 2., 1.)
    for x, y in ((12., 2.), (12., 12.)):
        shape.addControlPoint(x, y)
    shape.setCurveFinished(True)
    shape.setScriptName("EditShape")
    stroke = roto.createStroke(STROKE.eRotoStrokeTypeSolid)
    stroke.setScriptName("EditStroke")
    check(stroke.addStroke([[1., 1., 1., 0.], [9., 9., 1., 1.]]))
    node = app.createNode("fr.inria.built-in.Tracker")
    check(node is not None and node.setScriptName("EditTracker"))
    node.getTrackerContext().createTrack(False).setScriptName("EditTrack")


def main(app):
    natronheadless.require_plugins(CHECKERBOARD, WRITER, *ROTO_PLUGINS)
    app.addFormat("rotoEdits 16x16 1")
    app.getProjectParam("outputFormat").set("rotoEdits")
    make_items(app)
    before = state(app)
    # (the callback looks up no item)
    param = app.getNode("EditRoto").getRotoContext().getItemByName("EditChild").getOpacityParam()
    seen.update(edits=edits(app), param=param)
    import __main__

    __main__.editInCallback = edit_in_callback
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        writer = app.createWriter(os.path.join(outdir, "edits.####.pfm"))
        check(writer is not None, "createWriter() failed")
        check(writer.connectInput(0, app.createNode(CHECKERBOARD)))
        writer.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
        writer.getParam("formatType").set("project")
        writer.getParam("afterFrameRender").set("editInCallback")
        app.render(writer, 1, 1)
        natronheadless.check_rendered(os.path.join(outdir, "edits.0001.pfm"))
    app.waitForRenders(0.1)
    check(seen["off_main"] == [True], seen["off_main"])
    check(not seen["not_raised"], "did not raise off the main thread: %s" % seen["not_raised"])
    check(len(seen["raised"]) == len(seen["edits"]), seen["raised"])
    check(abs(param.get() - 0.25) < 1e-6, "the callback didn't set the opacity: %s" % param.get())
    check(state(app) == before, "%s\nis not\n%s" % (state(app), before))

    # on the main thread, each one still works and changes something (a shape is locked, then hidden...)
    for name, edit in edits(app):
        edit()
        after = state(app)
        # moving an item to the layer that it is in, at the same place, changes nothing
        check(after != before or name == "Layer.insertItem", "%s() changed nothing on the main thread" % name)
        before = after


natronheadless.run(main)
