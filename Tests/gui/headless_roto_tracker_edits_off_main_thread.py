"""The functions that edit the Roto items and the tracks raise RuntimeError off the main thread (#2523).

A render callback (afterFrameRender) runs on a render thread, while other threads may render the shapes, whose
internal nodes the Roto node creates and connects. Creating, moving, renaming or removing an item, or editing the
points of a shape there aborted a Debug build on an assertion, and changed the shapes under the renders in a Release
build. They now raise RuntimeError, as the functions that edit the graph do (headless_graph_edits_off_main_thread.py),
and nothing changes. The functions that only set a parameter of a shape (BezierCurve.setOpacity()...), and the
parameters themselves, work on any thread, and so do Roto.getItemByName(), getBaseLayer(), getSelectedItems() and
Track.getParams(), which also aborted a Debug build. All of them work on the main thread.

The edits of a track and the start of a tracking (main_with_track_edits(), on a Tracker of their own) raise
RuntimeError there too and change nothing: Track.setUserKeyframe(), removeUserKeyframe() and reset(), and
Tracker.startTracking(). Track.getUserKeyframes(), Tracker.isTracking() and Tracker.stopTracking() (which only asks the
tracking thread to stop) work in the callback, and each edit works on the main thread.

Skipped without the plug-ins of openfx-misc that a RotoPaint or a Tracker needs (natronheadless.TRACKER_PLUGINS:
Transform and CornerPin), or openfx-io's WriteOIIO, or without OCIO.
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

# What the callback saw: the edits that raised RuntimeError, the ones that didn't, the other errors, by function
seen = {"raised": [], "not_raised": [], "errors": [], "off_main": []}


def param_edits(shape):
    """The functions that only set a parameter of shape, by name: they work on any thread."""
    return [
        ("BezierCurve.setActivated", lambda: shape.setActivated(1., False)),
        ("BezierCurve.setOpacity", lambda: shape.setOpacity(0.5, 1.)),
        ("BezierCurve.setFeatherDistance", lambda: shape.setFeatherDistance(3., 1.)),
        ("BezierCurve.setFeatherFallOff", lambda: shape.setFeatherFallOff(2., 1.)),
        ("BezierCurve.setColor", lambda: shape.setColor(1., 0., 1., 0.)),
        ("BezierCurve.setCompositingOperator", lambda: shape.setCompositingOperator(MULTIPLY)),
    ]


def param_values(shape):
    """What param_edits() sets."""
    color = shape.getColor(1.)
    return [shape.getActivatedParam().getValueAtTime(1.), shape.getOpacity(1.), shape.getFeatherDistance(1.),
            shape.getFeatherFallOff(1.), (color.r, color.g, color.b), shape.getCompositingOperator()]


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
        overlay = shape.getOverlayColor()
        points += [shape.isCurveFinished(), shape.getKeyframeInterpolation(1.), (overlay.r, overlay.g, overlay.b)]
        points += param_values(shape)
    return (items(roto.getBaseLayer()), points, roto.getItemByName("EditStroke").getNumStrokes(),
            [(t.getScriptName(), t.getLabel()) for t in tracker.getAllTracks()])


def lookups(app):
    """What the functions that look up the items of the RotoPaint node, and the parameters of a track, return."""
    roto = app.getNode("EditRoto").getRotoContext()
    names = ("EditLayer", "EditChild", "EditShape", "EditStroke", "NoSuchItem")
    found = [roto.getItemByName(name) for name in names]
    track = app.getNode("EditTracker").getTrackerContext().getTrackByName("EditTrack")
    return ([(type(i).__name__, i.getScriptName()) if i is not None else None for i in found],
            roto.getBaseLayer().getScriptName(), [i.getScriptName() for i in roto.getSelectedItems()],
            [p.getScriptName() for p in track.getParams()])


def edit_in_callback(frame, thisNode, app):
    """afterFrameRender: the items are looked up, every edit raises, but the parameters of an item can be set."""
    del frame, thisNode  # unused
    seen["off_main"].append(threading.current_thread() is not threading.main_thread())
    try:
        seen["lookups"] = lookups(app)
        roto = app.getNode("EditRoto").getRotoContext()
        refused = edits(app)
        allowed = param_edits(roto.getItemByName("EditChild"))
        allowed.append(("Param.set", lambda: roto.getItemByName("EditStroke").getParam("opacity").set(0.25)))
    except Exception as e:  # pylint: disable=broad-except
        seen["errors"].append(("lookups", repr(e)))
        return
    for name, edit in refused:
        try:
            edit()
        except RuntimeError as e:
            if str(e).startswith(name + "() must be called from the main thread"):
                seen["raised"].append(name)
            else:
                seen["errors"].append((name, repr(e)))
        except Exception as e:  # pylint: disable=broad-except
            seen["errors"].append((name, repr(e)))
        else:
            seen["not_raised"].append(name)
    try:
        # (reads the items, e.g. with Layer.getChildren(), and the tracks with Tracker.getAllTracks())
        seen["state"] = state(app)
    except Exception as e:  # pylint: disable=broad-except
        seen["errors"].append(("state", repr(e)))
    for name, edit in allowed:
        try:
            edit()
        except Exception as e:  # pylint: disable=broad-except
            seen["errors"].append((name, repr(e)))


def make_items(app):
    """A RotoPaint node with a layer that has a child, a shape and a stroke, and a Tracker with a track.

    The layer is the selected item: Roto.createLayer() selects the layer it creates, and the create*() functions of
    the shapes and the strokes don't select them (the Python reference, Roto.rst). They create the shape and the
    stroke at the top of the selected layer, this one: layer.addItem() moves each to the end of the layer, and states
    that the layer has them without relying on that rule.
    """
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
    layer.addItem(shape)
    stroke = roto.createStroke(STROKE.eRotoStrokeTypeSolid)
    stroke.setScriptName("EditStroke")
    check(stroke.addStroke([[1., 1., 1., 0.], [9., 9., 1., 1.]]))
    layer.addItem(stroke)
    node = app.createNode("fr.inria.built-in.Tracker")
    check(node is not None and node.setScriptName("EditTracker"))
    node.getTrackerContext().createTrack(False).setScriptName("EditTrack")


def main(app):
    natronheadless.require_plugins(CHECKERBOARD, WRITER, *ROTO_PLUGINS)
    app.addFormat("rotoEdits 16x16 1")
    app.getProjectParam("outputFormat").set("rotoEdits")
    make_items(app)
    before = state(app)
    roto = app.getNode("EditRoto").getRotoContext()
    child = roto.getItemByName("EditChild")
    param = roto.getItemByName("EditStroke").getParam("opacity")
    values_before = param_values(child)
    found = lookups(app)
    # getSelectedItems() off the main thread needs a selection to return: the layer (see make_items())
    check(found[2] == ["EditLayer"], "the selected items are %r, not the layer that createLayer() selected" % found[2])
    check(found[3], "the track has no parameters")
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
    check(not seen["errors"], seen["errors"])
    check(not seen["not_raised"], "did not raise off the main thread: %s" % seen["not_raised"])
    check(seen["raised"] == [name for name, _ in edits(app)], seen["raised"])
    check(seen["lookups"] == found, "%s in the callback, %s on the main thread" % (seen["lookups"], found))
    check(seen.get("state") == before, "%s\nin the callback is not\n%s" % (seen.get("state"), before))
    check(abs(param.get() - 0.25) < 1e-6, "the callback didn't set the opacity: %s" % param.get())
    # (EditShape gets the same edits on the main thread below)
    values = param_values(child)
    for (name, _), value, old in zip(param_edits(child), values, values_before):
        check(value != old, "%s() changed nothing in the callback: %s" % (name, value))
    check(state(app) == before, "%s\nis not\n%s" % (state(app), before))

    # on the main thread, each one still works and changes something (a shape is locked, then hidden...)
    shape = roto.getItemByName("EditShape")
    for name, edit in param_edits(shape) + edits(app):
        edit()
        after = state(app)
        check(after != before, "%s() changed nothing on the main thread" % name)
        before = after
    check(param_values(shape) == values, "%s in the callback, %s on the main thread" % (values, param_values(shape)))


# The edits of a track and the start of a tracking, which raise off the main thread too, on a Tracker of their own:
# in the callback, Track.setUserKeyframe(), removeUserKeyframe() and reset(), and Tracker.startTracking(), raise
# RuntimeError and change nothing, while Track.getUserKeyframes(), Tracker.isTracking() and Tracker.stopTracking() (which
# only asks the tracking thread to stop) work. On the main thread, each edit works.
track_seen = {"raised": [], "not_raised": [], "errors": [], "keys": None, "tracking": None}


def track_edits(tracker, track):
    """The edits of a track of a Tracker, and the start of its tracking, by name."""
    return [
        ("Track.setUserKeyframe", lambda: track.setUserKeyframe(7)),
        ("Track.removeUserKeyframe", lambda: track.removeUserKeyframe(5)),
        ("Track.reset", track.reset),
        ("Tracker.startTracking", lambda: tracker.startTracking([track], 1, 2, True)),
    ]


def track_edit_in_callback(frame, thisNode, app):
    """afterFrameRender: every edit of track_edits() raises; the user keyframes are read, and the tracking stopped."""
    del frame, thisNode  # unused
    try:
        tracker = app.getNode("KeyTracker").getTrackerContext()
        track = tracker.getTrackByName("KeyTrack")
        refused = track_edits(tracker, track)
    except Exception as e:  # pylint: disable=broad-except
        track_seen["errors"].append(("lookups", repr(e)))
        return
    for name, edit in refused:
        try:
            edit()
        except RuntimeError as e:
            if str(e).startswith(name + "() must be called from the main thread"):
                track_seen["raised"].append(name)
            else:
                track_seen["errors"].append((name, repr(e)))
        except Exception as e:  # pylint: disable=broad-except
            track_seen["errors"].append((name, repr(e)))
        else:
            track_seen["not_raised"].append(name)
    try:
        tracker.stopTracking()
        track_seen["keys"] = track.getUserKeyframes()
        track_seen["tracking"] = tracker.isTracking()
    except Exception as e:  # pylint: disable=broad-except
        track_seen["errors"].append(("stopTracking", repr(e)))


def main_with_track_edits(app):
    # (main() creates a Tracker too: a skip means that nothing ran)
    natronheadless.require_plugins(*natronheadless.TRACKER_PLUGINS)
    main(app)
    node = app.createNode("fr.inria.built-in.Tracker")
    check(node is not None and node.setScriptName("KeyTracker"))
    tracker = node.getTrackerContext()
    track = tracker.createTrack(False)
    track.setScriptName("KeyTrack")
    track.setUserKeyframe(5)
    check(track.getUserKeyframes() == [5], track.getUserKeyframes())
    import __main__

    __main__.trackEditInCallback = track_edit_in_callback
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        writer = app.createWriter(os.path.join(outdir, "tracks.####.pfm"))
        check(writer is not None, "createWriter() failed")
        check(writer.connectInput(0, app.createNode(CHECKERBOARD)))
        writer.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
        writer.getParam("formatType").set("project")
        writer.getParam("afterFrameRender").set("trackEditInCallback")
        app.render(writer, 1, 1)
        natronheadless.check_rendered(os.path.join(outdir, "tracks.0001.pfm"))
    app.waitForRenders(0.1)
    check(not track_seen["errors"], track_seen["errors"])
    check(not track_seen["not_raised"], "did not raise off the main thread: %s" % track_seen["not_raised"])
    check(track_seen["raised"] == [name for name, _ in track_edits(tracker, track)], track_seen["raised"])
    check(track_seen["keys"] == [5], "user keyframes in the callback: %s" % track_seen["keys"])
    check(track_seen["tracking"] is False, "tracking in the callback: %s" % track_seen["tracking"])
    check(track.getUserKeyframes() == [5], "the callback changed the user keyframes: %s" % track.getUserKeyframes())

    # on the main thread, each edit works (the Tracker has no input: startTracking() has nothing to track)
    track.setUserKeyframe(7)
    check(track.getUserKeyframes() == [5, 7], track.getUserKeyframes())
    track.removeUserKeyframe(5)
    check(track.getUserKeyframes() == [7], track.getUserKeyframes())
    track.reset()
    check(track.getUserKeyframes() == [], track.getUserKeyframes())
    tracker.startTracking([track], 1, 2, True)
    tracker.stopTracking()


natronheadless.run(main_with_track_edits)
