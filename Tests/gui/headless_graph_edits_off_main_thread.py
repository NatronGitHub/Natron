"""The functions that edit the graph raise RuntimeError off the main thread, e.g. in a render callback (#2515).

A render callback (afterFrameRender) runs on a render thread, while other threads render the graph. Creating a node,
connecting or disconnecting an input, renaming a node, changing its label, clone link, position, size, color, pages,
planes or user parameters there changed the graph under the renders, and several of these asserted in a Debug
build. They now raise RuntimeError, as Effect.destroy() does, and the graph is unchanged. So do the functions that edit
the keyframes or the curve color of a parameter, which asserted in a Debug build too (#2523); they work on the main
thread. Effect.getParams() and natron.getSettings().getParams(), which asserted there too, list the parameters on any
thread.

Skipped without openfx-misc's CheckerBoard and openfx-io's WriteOIIO, or without OCIO.
"""
import os
import tempfile
import threading

import NatronEngine

import natronheadless

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
WRITER = "fr.inria.openfx.WriteOIIO"
DOT = "fr.inria.built-in.Dot"
GROUP = "fr.inria.built-in.Group"
CONSTANT = NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeConstant

# What the callback saw: the edits that raised, and the ones that didn't
seen = {"raised": [], "not_raised": [], "off_main": []}


def edits(app):
    """The edits to try, by name. Each one would change the graph."""
    source = app.getNode("EditSource")
    dot = app.getNode("EditDot")
    other = app.getNode("EditOther")
    group = app.getNode("EditGroup")
    path = os.path.join(tempfile.gettempdir(), "graph_edits.####.pfm")
    return [
        ("App.createNode", lambda: app.createNode(DOT)),
        ("App.createReader", lambda: app.createReader(path)),
        ("App.createWriter", lambda: app.createWriter(path)),
        ("Effect.connectInput", lambda: other.connectInput(0, source)),
        ("Effect.disconnectInput", lambda: dot.disconnectInput(0)),
        ("Effect.setScriptName", lambda: dot.setScriptName("Renamed")),
        ("Effect.setLabel", lambda: dot.setLabel("Relabelled")),
        ("Effect.setCloneOf", lambda: other.setCloneOf(dot)),
        ("Effect.setPosition", lambda: dot.setPosition(100., 200.)),
        ("Effect.setSize", lambda: dot.setSize(50., 50.)),
        ("Effect.setColor", lambda: dot.setColor(1., 0., 0.)),
        ("Effect.setPagesOrder", lambda: group.setPagesOrder(["Node"])),
        ("Effect.setSubGraphEditable", lambda: group.setSubGraphEditable(False)),
        ("Effect.addUserPlane", lambda: dot.addUserPlane("extra", ["R"])),
        ("Effect.createIntParam", lambda: group.createIntParam("added", "Added")),
        ("Effect.removeParam", lambda: group.removeParam(group.getParam("userInt"))),
        ("Effect.refreshUserParamsGUI", group.refreshUserParamsGUI),
    ] + param_edits(group)


def param_edits(group):
    """The edits of the keyframes and of the curve color of the parameters of group, by name."""
    animated = group.getParam("userDouble")
    parametric = group.getParam("userCurve")
    return [
        ("AnimatedParam.setInterpolationAtTime", lambda: animated.setInterpolationAtTime(1., CONSTANT)),
        ("AnimatedParam.setDerivativesAtTime", lambda: animated.setDerivativesAtTime(10., 2., 2.)),
        ("ParametricParam.setCurveColor", lambda: parametric.setCurveColor(0, 0.25, 0.5, 0.75)),
    ]


def param_state(group):
    """What param_edits() changes."""
    animated = group.getParam("userDouble")
    color = group.getParam("userCurve").getCurveColor(0)
    return [animated.getInterpolationAtTime(1.), animated.getInterpolationAtTime(10.),
            animated.getDerivativeAtTime(10.), (color.r, color.g, color.b)]


def param_names(app):
    """The script names of the parameters of the Group and of the settings, from getParams()."""
    return ([p.getScriptName() for p in app.getNode("EditGroup").getParams()],
            [p.getScriptName() for p in natronheadless.natron.getSettings().getParams()])


def edit_in_callback(frame, thisNode, app):
    """afterFrameRender: every edit raises."""
    del thisNode  # unused
    seen["off_main"].append(threading.current_thread() is not threading.main_thread())
    if frame != 1:
        return
    try:
        seen["params"] = param_names(app)
    except Exception as e:  # pylint: disable=broad-except
        seen["params"] = repr(e)
    for name, edit in edits(app):
        try:
            edit()
        except RuntimeError as e:
            natronheadless.check("main thread" in str(e), "%s: %s" % (name, e))
            seen["raised"].append(name)
        else:
            seen["not_raised"].append(name)


def main(app):
    natronheadless.require_plugins(CHECKERBOARD, WRITER)
    app.addFormat("graphEdits 32x32 1")
    app.getProjectParam("outputFormat").set("graphEdits")
    source = app.createNode(CHECKERBOARD)
    natronheadless.check(source.setScriptName("EditSource"))
    dot = app.createNode(DOT)
    natronheadless.check(dot.setScriptName("EditDot"))
    natronheadless.check(dot.connectInput(0, source))
    other = app.createNode(DOT)
    natronheadless.check(other.setScriptName("EditOther"))
    group = app.createNode(GROUP)
    natronheadless.check(group.setScriptName("EditGroup"))
    group.createIntParam("userInt", "User int")
    animated = group.createDoubleParam("userDouble", "User double")
    animated.setValueAtTime(0., 1.)
    animated.setValueAtTime(1., 10.)
    group.createParametricParam("userCurve", "User curve", 1)
    group.refreshUserParamsGUI()
    params = param_state(group)
    names = param_names(app)
    natronheadless.check("userDouble" in names[0] and names[1], names)
    nodes = sorted(n.getScriptName() for n in app.getChildren())
    position = dot.getPosition()
    label = dot.getLabel()
    import __main__

    __main__.editInCallback = edit_in_callback
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        writer = app.createWriter(os.path.join(outdir, "edits.####.pfm"))
        natronheadless.check(writer is not None, "createWriter() failed")
        natronheadless.check(writer.connectInput(0, dot))
        writer.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
        writer.getParam("formatType").set("project")
        writer.getParam("afterFrameRender").set("editInCallback")
        app.render(writer, 1, 1)
        natronheadless.check_rendered(os.path.join(outdir, "edits.0001.pfm"))
    natronheadless.check(seen["off_main"] == [True], seen["off_main"])
    natronheadless.check(not seen["not_raised"], "did not raise off the main thread: %s" % seen["not_raised"])
    natronheadless.check(len(seen["raised"]) == len(edits(app)), seen["raised"])
    app.waitForRenders(0.1)
    # nothing changed
    nodes.append(writer.getScriptName())
    natronheadless.check(sorted(n.getScriptName() for n in app.getChildren()) == sorted(nodes),
                         [n.getScriptName() for n in app.getChildren()])
    natronheadless.check(dot.getInput(0) == source and other.getInput(0) is None)
    natronheadless.check(dot.getLabel() == label and other.getCloneOf() is None, dot.getLabel())
    natronheadless.check(dot.getPosition() == position, (dot.getPosition(), position))
    natronheadless.check(group.getParam("userInt") is not None and group.getParam("added") is None)
    natronheadless.check(param_state(group) == params, (param_state(group), params))
    natronheadless.check(seen.get("params") == names,
                         "%s in the callback, %s on the main thread" % (seen.get("params"), names))

    # on the main thread, each edit of a parameter works and changes something
    for name, edit in param_edits(group):
        natronheadless.check(edit() is not False, "%s() failed on the main thread" % name)
        after = param_state(group)
        natronheadless.check(after != params, "%s() changed nothing on the main thread: %s" % (name, after))
        params = after


natronheadless.run(main)
