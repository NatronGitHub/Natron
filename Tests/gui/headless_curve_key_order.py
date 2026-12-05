"""Keyframes set in any order give the same curve, which a .py project keeps (#2009).

The derivatives of the keyframes are computed from the keyframes, not from the
order in which a script sets them: the keyframes of the issue, Smooth or Cubic,
set in three orders, give the same curve. App.saveProjectAsPython() writes the
derivatives of a keyframe (and makes it Free) only when they differ from the
ones a script that sets the keyframes gets: the keyframes and control points
set out of order keep their interpolation in the .py project. A control point
given its derivatives with ParametricParam.setNthControlPoint() keeps them when
another control point is added.
"""

import os
import tempfile

import NatronEngine

import natronheadless

KeyframeType = NatronEngine.Natron.KeyframeTypeEnum
# (value, time), the keyframes of the issue
KEYS = ((0.1, 1.), (-1., 2.), (3.14, 30.))
ORDERS = ((0, 1, 2), (1, 2, 0), (2, 0, 1))
SAMPLES = [1. + 0.25 * i for i in range(120)]
# the control points of a parametric curve, out of order
CONTROL_POINTS = (1., 0., 0.5, 0.25, 0.75)


def main(app):
    group = app.createNode("fr.inria.built-in.Group")
    for interpolation in (KeyframeType.eKeyframeTypeSmooth, KeyframeType.eKeyframeTypeCubic):
        curves = []
        for n, order in enumerate(ORDERS):
            param = group.createDoubleParam("k%d_%d" % (int(interpolation), n), "Keys")
            for i in order:
                value, time = KEYS[i]
                param.setValueAtTime(value, time)
                if interpolation != KeyframeType.eKeyframeTypeSmooth:
                    assert param.setInterpolationAtTime(time, interpolation), time
            curves.append([param.getValueAtTime(t) for t in SAMPLES])
        for n, curve in enumerate(curves[1:], 1):
            assert curve == curves[0], (int(interpolation), ORDERS[n])

    lut = group.createParametricParam("lut", "Lut", 1)
    lut.deleteAllControlPoints(0)
    for x in CONTROL_POINTS:
        lut.addControlPoint(0, x, x * x, KeyframeType.eKeyframeTypeCubic)

    # the derivatives given to a control point stay when another one is added
    tangents = group.createParametricParam("tangents", "Tangents", 1)
    tangents.deleteAllControlPoints(0)
    tangents.addControlPoint(0, 0., 0.)
    tangents.addControlPoint(0, 1., 1.)
    assert tangents.setNthControlPoint(0, 1, 1., 1., 2., 3.) == NatronEngine.Natron.StatusEnum.eStatusOK
    tangents.addControlPoint(0, 0.5, 0.25)
    status, key, value, left, right = tangents.getNthControlPoint(0, 2)
    assert status == NatronEngine.Natron.StatusEnum.eStatusOK
    assert (key, value, left, right) == (1., 1., 2., 3.), (key, value, left, right)

    # no keyframe of the .py project gets its own derivatives, but the control point above
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "keyorder.py")
        assert app.saveProjectAsPython(path), path
        with open(path, encoding="utf-8") as f:
            script = f.read()
    assert "setDerivativesAtTime" not in script, script
    assert script.count("eKeyframeTypeFree") == 1, script
    assert script.count("eKeyframeTypeCubic") >= len(KEYS) + len(CONTROL_POINTS), script


natronheadless.run(main)
