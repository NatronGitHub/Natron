.. currentmodule:: NatronEngine
.. _BezierCurve:

BezierCurve
***********

**Inherits** :doc:`ItemBase`

Synopsis
--------

A BezierCurve is the class used for beziers, ellipses and rectangles.
See :ref:`detailed<bezier.details>` description....

Functions
^^^^^^^^^

- def :meth:`addControlPoint<NatronEngine.BezierCurve.addControlPoint>` (x, y)
- def :meth:`addControlPointOnSegment<NatronEngine.BezierCurve.addControlPointOnSegment>` (index, t)
- def :meth:`getActivatedParam<NatronEngine.BezierCurve.getActivatedParam>` ()
- def :meth:`getColor<NatronEngine.BezierCurve.getColor>` (time)
- def :meth:`getColorParam<NatronEngine.BezierCurve.getColorParam>` ()
- def :meth:`getCompositingOperator<NatronEngine.BezierCurve.getCompositingOperator>` ()
- def :meth:`getCompositingOperatorParam<NatronEngine.BezierCurve.getCompositingOperatorParam>` ()
- def :meth:`getControlPointPosition<NatronEngine.BezierCurve.getControlPointPosition>` (index,time)
- def :meth:`getFeatherDistance<NatronEngine.BezierCurve.getFeatherDistance>` (time)
- def :meth:`getFeatherDistanceParam<NatronEngine.BezierCurve.getFeatherDistanceParam>` ()
- def :meth:`getFeatherFallOff<NatronEngine.BezierCurve.getFeatherFallOff>` (time)
- def :meth:`getFeatherFallOffParam<NatronEngine.BezierCurve.getFeatherFallOffParam>` ()
- def :meth:`getFeatherPointPosition<NatronEngine.BezierCurve.getFeatherPointPosition>` (index,time)
- def :meth:`getIsActivated<NatronEngine.BezierCurve.getIsActivated>` (time)
- def :meth:`getKeyframeInterpolation<NatronEngine.BezierCurve.getKeyframeInterpolation>` (time)
- def :meth:`getKeyframes<NatronEngine.BezierCurve.getKeyframes>` ()
- def :meth:`getNumControlPoints<NatronEngine.BezierCurve.getNumControlPoints>` ()
- def :meth:`getOpacity<NatronEngine.BezierCurve.getOpacity>` (time)
- def :meth:`getOpacityParam<NatronEngine.BezierCurve.getOpacityParam>` ()
- def :meth:`getOverlayColor<NatronEngine.BezierCurve.getOverlayColor>` ()
- def :meth:`getPointOpenSplineFeather<NatronEngine.BezierCurve.getPointOpenSplineFeather>` (index)
- def :meth:`getPointOpenSplineWidth<NatronEngine.BezierCurve.getPointOpenSplineWidth>` (index)
- def :meth:`isCurveFinished<NatronEngine.BezierCurve.isCurveFinished>` ()
- def :meth:`isFeatherPointBroken<NatronEngine.BezierCurve.isFeatherPointBroken>` (index)
- def :meth:`isOpenBezier<NatronEngine.BezierCurve.isOpenBezier>` ()
- def :meth:`isPointBroken<NatronEngine.BezierCurve.isPointBroken>` (index)
- def :meth:`moveFeatherByIndex<NatronEngine.BezierCurve.moveFeatherByIndex>` (index, time, dx, dy)
- def :meth:`moveLeftBezierPoint<NatronEngine.BezierCurve.moveLeftBezierPoint>` (index, time, dx, dy)
- def :meth:`movePointByIndex<NatronEngine.BezierCurve.movePointByIndex>` (index, time, dx, dy)
- def :meth:`moveRightBezierPoint<NatronEngine.BezierCurve.moveRightBezierPoint>` (index, time, dx, dy)
- def :meth:`removeControlPointByIndex<NatronEngine.BezierCurve.removeControlPointByIndex>` (index)
- def :meth:`setActivated<NatronEngine.BezierCurve.setActivated>` (time, activated)
- def :meth:`setColor<NatronEngine.BezierCurve.setColor>` (time, r, g, b)
- def :meth:`setCompositingOperator<NatronEngine.BezierCurve.setCompositingOperator>` (op)
- def :meth:`setCurveFinished<NatronEngine.BezierCurve.setCurveFinished>` (finished)
- def :meth:`setFeatherDistance<NatronEngine.BezierCurve.setFeatherDistance>` (dist, time)
- def :meth:`setFeatherFallOff<NatronEngine.BezierCurve.setFeatherFallOff>` (falloff, time)
- def :meth:`setFeatherPointAtIndex<NatronEngine.BezierCurve.setFeatherPointAtIndex>` (index, time, x, y, lx, ly, rx, ry)
- def :meth:`setFeatherPointBroken<NatronEngine.BezierCurve.setFeatherPointBroken>` (index, broken)
- def :meth:`setKeyframeInterpolation<NatronEngine.BezierCurve.setKeyframeInterpolation>` (time, interpolation)
- def :meth:`setOpacity<NatronEngine.BezierCurve.setOpacity>` (opacity, time)
- def :meth:`setOverlayColor<NatronEngine.BezierCurve.setOverlayColor>` (r, g, b)
- def :meth:`setPointOpenSplineFeather<NatronEngine.BezierCurve.setPointOpenSplineFeather>` (index, feather)
- def :meth:`setPointOpenSplineWidth<NatronEngine.BezierCurve.setPointOpenSplineWidth>` (index, multiplier)
- def :meth:`setPointAtIndex<NatronEngine.BezierCurve.setPointAtIndex>` (index, time, x, y, lx, ly, rx, ry)
- def :meth:`setPointBroken<NatronEngine.BezierCurve.setPointBroken>` (index, broken)


.. _bezier.details:

Detailed Description
--------------------

Almost all functionalities available to the user have been made available to the Python API,
although in practise making a shape just by calling functions might be tedious due to the
potential huge number of control points and keyframes. You can use the Natron Group node's export
functionality to generate automatically a script from a Roto node within that group.

A Bezier initially is in an *opened* state, meaning it doesn't produce a shape yet.
At this stage you can then add control points using the :func:`addControlPoint(x,y)<NatronEngine.BezierCurve.addControlPoint>`
function.
Once you're one adding control points, call the function :func:`setCurveFinished(finished)<NatronEngine.BezierCurve.setCurveFinished>`
to close the shape by connecting the last control point with the first.

Once finished, you can refine the Bezier curve by adding control points with the :func:`addControlPointOnSegment(index,t)<NatronEngine.BezierCurve.addControlPointOnSegment>` function.
You can then move and remove control points of the Bezier.

The parameters of a Bezier take expressions, which read it as **thisItem** (see :ref:`the expressions of Roto
shapes<rotoItemExpressions>`).

To get the position of the control points of the Bezier as well as the position of the feather
points, use the functions :func:`getControlPointPosition<NatronEngine.BezierCurve.getControlPointPosition>` and
:func:`getFeatherPointPosition<NatronEngine.BezierCurve.getFeatherPointPosition>`.
The *index* passed to the function must be between 0 and :func:`getNumControlPoints<NatronEngine.BezierCurve.getNumControlPoints>` -1:
the functions that take the index of a point raise :class:`IndexError` otherwise, except
:func:`removeControlPointByIndex<NatronEngine.BezierCurve.removeControlPointByIndex>`, which does nothing, and
:func:`addControlPointOnSegment<NatronEngine.BezierCurve.addControlPointOnSegment>`, which takes the index of a segment.

The *time* passed to the function corresponds to a time on the timeline's in frames.
If it lands on a keyframe of the Bezier shape, then the position at that keyframe is returned,
otherwise the position is sampled between the surrounding keyframes.

To get a list of all keyframes time for a Bezier call the function :func:`getKeyframes()<NatronEngine.BezierCurve.getKeyframes>`.

The two tangents of a point are aligned with it, unless they are
*broken* (a point whose tangents were moved separately in the Viewer): a point whose tangents are not
broken has them realigned with the point when they are read and rendered, whatever positions
:func:`setPointAtIndex<NatronEngine.BezierCurve.setPointAtIndex>` gave them. To make a cusp, or any point
whose tangents are not aligned, also call
:func:`setPointBroken(index, True)<NatronEngine.BezierCurve.setPointBroken>` (and
:func:`setFeatherPointBroken<NatronEngine.BezierCurve.setFeatherPointBroken>` for its feather point).
The broken state is not animated: it applies at all times.

A Bezier curve has several parameters that the API allows you to modify:

- opacity
- color
- feather distance
- feather fall-off
- enable state
- overlay color
- compositing operator

Each of them is a regular :class:`Param<NatronEngine.Param>` that you can access to modify
or query its properties.
All parameters can be retrieved with their *script-name* with the function :func:`getParam(scriptName)<NatronEngine.ItemBase.getParam>`.

The motion blur of a shape has no function of its own: its parameters are ``motionBlurOn`` (off by default),
``motionBlur`` (the samples: the shape is rendered floor(20 × samples) times over the shutter, 1 by default; below
0.05, once at the current frame, without blur),
``motionBlurShutter`` (in frames, 0.5 by default), ``motionBlurShutterOffset`` (a choice: Centered, the
default, Start, End or Custom, as in the Shutter Offset of the transform plug-ins) and ``motionBlurCustomShutterOffset``
(in frames from the current frame, for Custom). For example::

    shape.getParam("motionBlurOn").set(True)
    shape.getParam("motionBlurShutter").set(1.)
    shape.getParam("motionBlurShutterOffset").set(1)  # Start: from the frame to the frame + 1

The functions that edit the items raise :class:`RuntimeError` off the main thread: see :ref:`here<roto.mainThread>`.

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^



.. method:: BezierCurve.addControlPoint(x, y)


    :param x: :class:`float`
    :param y: :class:`float`


Adds a new control point to an *opened* shape (see :func:`isCurveFinished()<NatronEngine.BezierCurve.isCurveFinished>`) at coordinates (x,y).
By default the feather point attached to this point will be equivalent to the control point.
If the auto-keying is enabled in the user interface, then this function will set a keyframe at
the timeline's current time for this shape.



.. method:: BezierCurve.addControlPointOnSegment(index, t)


    :param index: :class:`int`
    :param t: :class:`float`

Adds a new control point to a *closed* shape (see :func:`isCurveFinished()<NatronEngine.BezierCurve.isCurveFinished>`).
The *index* is the index of the Bezier segment linking the control points at *index* and *index + 1*,
or -1 for the segment linking the last control point to the first one. It raises :class:`IndexError` if there
is no such segment: the index is below -1 or not below the number of control points, or the shape is not
finished and the index is -1 or the index of its last control point (a shape that is not finished has no
segment from its last control point to the first).
*t* is a value between [0,1] indicating the distance from the control point *index* the new control point should be.
The closer to 1 *t* is, the closer the new control point will be to the control point at *index +1*.
By default the feather point attached to this point will be equivalent to the control point.

If the auto-keying is enabled in the user interface, then this function will set a keyframe at
the timeline's current time for this shape.


.. method:: BezierCurve.getActivatedParam()


    :rtype: :class:`BooleanParam<NatronEngine.BooleanParam>`

Returns the :doc:`Param` controlling the enabled state of the Bezier.




.. method:: BezierCurve.getColor(time)


    :param time: :class:`int`
    :rtype: :class:`ColorTuple<NatronEngine.ColorTuple>`

Returns the value of the color parameter at the given time as an [R,G,B,A] tuple. Note that
alpha will always be 1.



.. method:: BezierCurve.getColorParam()


    :rtype: :class:`ColorParam<NatronEngine.ColorParam>`

Returns the :doc:`Param` controlling the color of the Bezier.




.. method:: BezierCurve.getCompositingOperator()


    :rtype: :attr:`MergingFunctionEnum<NatronEngine.Natron.MergingFunctionEnum>`


Returns the blending mode for this shape. See :attr:`Natron.MergingFunctionEnum<NatronEngine.Natron.MergingFunctionEnum>`
for the possible values.



.. method:: BezierCurve.getCompositingOperatorParam()


    :rtype: :class:`NatronEngine.ChoiceParam`


Returns the :doc:`Param` controlling the blending mode of the Bezier.

.. method:: BezierCurve.getControlPointPosition(index, time)

    :param index: :class:`int`
    :param time: :class:`float`
    :rtype: :class:`PyTuple`

Returns a tuple with the position of the control point at the given *index* as well as the
position of its left and right tangents.

The tuple is encoded as such::

    (x,y, leftTangentX, leftTangentY, rightTangentX, rightTangentY)

The position of the left and right tangents is absolute and not relative to (x,y).

The *index* passed to the function must be between 0 and :func:`getNumControlPoints<NatronEngine.BezierCurve.getNumControlPoints>` -1.
The *time* passed to the function corresponds to a time on the timeline's in frames.
If it lands on a keyframe of the Bezier shape, then the position at that keyframe is returned,
otherwise the position is sampled between the surrounding keyframes.

To get a list of all keyframes time for a Bezier call the function :func:`getKeyframes()<NatronEngine.BezierCurve.getKeyframes>`.


.. method:: BezierCurve.getFeatherDistance(time)


    :param time: :class:`int`
    :rtype: :class:`float`


Returns the feather distance of this shape at the given *time*.



.. method:: BezierCurve.getFeatherDistanceParam()


    :rtype: :class:`NatronEngine.DoubleParam`


Returns the :doc:`Param` controlling the feather distance of the Bezier.




.. method:: BezierCurve.getFeatherFallOff(time)


    :param time: :class:`int`
    :rtype: :class:`float`


Returns the feather fall-off of this shape at the given *time*: the exponent of its fall-off curve, the choice
parameter ``featherFallOffCurve`` (``getParam("featherFallOffCurve")``), Linear by default.



.. method:: BezierCurve.getFeatherFallOffParam()


    :rtype: :class:`DoubleParam<NatronEngine.DoubleParam>`


Returns the :doc:`Param` controlling the feather fall-off of the Bezier.


.. method:: BezierCurve.getFeatherPointPosition(index, time)

    :param index: :class:`int`
    :param time: :class:`float`
    :rtype: :class:`PyTuple`

Returns a tuple with the position of the feather point at the given *index* as well as the
position of its left and right tangents.

The tuple is encoded as such::

    (x,y, leftTangentX, leftTangentY, rightTangentX, rightTangentY)

The position of the left and right tangents is absolute and not relative to (x,y).

The *index* passed to the function must be between 0 and :func:`getNumControlPoints<NatronEngine.BezierCurve.getNumControlPoints>` -1.
The *time* passed to the function corresponds to a time on the timeline's in frames.
If it lands on a keyframe of the Bezier shape, then the position at that keyframe is returned,
otherwise the position is sampled between the surrounding keyframes.

To get a list of all keyframes time for a Bezier call the function :func:`getKeyframes()<NatronEngine.BezierCurve.getKeyframes>`.



.. method:: BezierCurve.getIsActivated(time)


    :param time: :class:`int`
    :rtype: :class:`bool`


Returns whether the curve is enabled or not at the given *time*. When
not activated the curve will not be rendered at all in the image.


.. method:: BezierCurve.getKeyframes()


    :rtype: :class:`PyList`


Returns a list of all keyframes set on the Bezier animation.


.. method:: BezierCurve.getKeyframeInterpolation(time)

    :param time: :class:`float`
    :rtype: :class:`KeyframeTypeEnum<NatronEngine.Natron.KeyframeTypeEnum>`

Returns the interpolation of the shape's keyframe at *time*: how its control points move
between this keyframe and the next one. It returns *eKeyframeTypeNone* if there is no keyframe
at *time*. The keyframes of a new shape are smooth (*eKeyframeTypeSmooth*); Natron 2.3.15 and
earlier made them linear.

.. versionadded:: 2.6


.. method:: BezierCurve.setKeyframeInterpolation(time, interpolation)

    :param time: :class:`float`
    :param interpolation: :class:`KeyframeTypeEnum<NatronEngine.Natron.KeyframeTypeEnum>`
    :rtype: :class:`bool`

Sets the interpolation of the shape's keyframe at *time*, for all its control and feather points,
as the Curve Editor does. It returns *False* if there is no keyframe at *time*.

.. versionadded:: 2.6


.. method:: BezierCurve.getNumControlPoints()


    :rtype: :class:`int`

Returns the number of control points for this shape.




.. method:: BezierCurve.getOpacity(time)


    :param time: :class:`int`
    :rtype: :class:`float`

Returns the opacity of the curve at the given *time*.



.. method:: BezierCurve.getOpacityParam()


    :rtype: :class:`DoubleParam<NatronEngine.DoubleParam>`


Returns the :doc:`Param` controlling the opacity of the Bezier.



.. method:: BezierCurve.getOverlayColor()


    :rtype: :class:`ColorTuple<NatronEngine.ColorTuple>`


Returns the overlay color of this shape as a [R,G,B,A] tuple. Alpha will always be 1.



.. method:: BezierCurve.getPointOpenSplineFeather(index)

    :param index: :class:`int`
    :rtype: :class:`float`

Returns the feather of the ribbon of an open shape at the control point at the given *index* (zero-based), see
:func:`setPointOpenSplineFeather<NatronEngine.BezierCurve.setPointOpenSplineFeather>`.

.. versionadded:: 2.6



.. method:: BezierCurve.getPointOpenSplineWidth(index)

    :param index: :class:`int`
    :rtype: :class:`float`

Returns the width of the ribbon of an open shape at the control point at the given *index* (zero-based), a multiplier
of the shape's Width, see :func:`setPointOpenSplineWidth<NatronEngine.BezierCurve.setPointOpenSplineWidth>`.

.. versionadded:: 2.6



.. method:: BezierCurve.setPointOpenSplineFeather(index, feather)

    :param index: :class:`int`
    :param feather: :class:`float`

An open shape is drawn as a ribbon along its curve. Sets the feather of the ribbon at the control point at the given
*index* (zero-based): the distance, in pixels, over which the ribbon fades out beyond its edge (0 by default, a hard
edge). Between two control points, the feather is interpolated along the curve. It is not animated, and it has no
effect on a closed shape. A negative or non-finite *feather* raises :class:`ValueError`.

.. versionadded:: 2.6



.. method:: BezierCurve.setPointOpenSplineWidth(index, multiplier)

    :param index: :class:`int`
    :param multiplier: :class:`float`

An open shape is drawn as a ribbon along its curve. Sets the width of the ribbon at the control point at the given
*index* (zero-based), as a multiplier of the shape's Width (``openSplineWidth``, 1 by default). Between two control
points, the width is interpolated along the curve, so that a ribbon can taper. It is not animated, and it has no effect
on a closed shape. A negative or non-finite *multiplier* raises :class:`ValueError`.

.. versionadded:: 2.6



.. method:: BezierCurve.isCurveFinished()


    :rtype: :class:`bool`


Returns whether the curve is finished or not. A finished curve will have a Bezier segment between
the last control point and the first control point and the Bezier will be rendered in the image.
An open Bezier (see :func:`isOpenBezier()<NatronEngine.BezierCurve.isOpenBezier>`) is never finished, and is rendered
all the same.



.. method:: BezierCurve.isFeatherPointBroken(index)

    :param index: :class:`int`
    :rtype: :class:`bool`

Returns whether the tangents of the feather point at the given *index* (zero-based) are broken,
see :func:`setFeatherPointBroken<NatronEngine.BezierCurve.setFeatherPointBroken>`.

.. versionadded:: 2.6



.. method:: BezierCurve.isOpenBezier()


    :rtype: :class:`bool`


Returns whether the curve is an open Bezier, made by :func:`createOpenBezier()<NatronEngine.Roto.createOpenBezier>` or the
**Pencil Tool**: it is painted along its curve with its brush, and
:func:`isCurveFinished()<NatronEngine.BezierCurve.isCurveFinished>` is always False.

.. versionadded:: 2.6




.. method:: BezierCurve.isPointBroken(index)

    :param index: :class:`int`
    :rtype: :class:`bool`

Returns whether the tangents of the control point at the given *index* (zero-based) are broken,
see :func:`setPointBroken<NatronEngine.BezierCurve.setPointBroken>`.

.. versionadded:: 2.6



.. method:: BezierCurve.moveFeatherByIndex(index, time, dx, dy)


    :param index: :class:`int`
    :param time: :class:`int`
    :param dx: :class:`float`
    :param dy: :class:`float`

Moves the feather point at the given *index* (zero-based) by the given delta (dx,dy).
The *time* parameter is given so that if auto-keying is enabled a new keyframe will be set.




.. method:: BezierCurve.moveLeftBezierPoint(index, time, dx, dy)


    :param index: :class:`int`
    :param time: :class:`int`
    :param dx: :class:`float`
    :param dy: :class:`float`


Moves the left Bezier point of the control point at the given *index* by the given delta.
The *time* parameter is given so that if auto-keying is enabled a new keyframe will be set.


.. method:: BezierCurve.movePointByIndex(index, time, dx, dy)


    :param index: :class:`int`
    :param time: :class:`int`
    :param dx: :class:`float`
    :param dy: :class:`float`

Moves the point at the given *index* (zero-based) by the given delta (dx,dy).
The *time* parameter is given so that if auto-keying is enabled a new keyframe will be set.




.. method:: BezierCurve.moveRightBezierPoint(index, time, dx, dy)


    :param index: :class:`int`
    :param time: :class:`int`
    :param dx: :class:`float`
    :param dy: :class:`float`

Moves the right Bezier point at the given *index* (zero-based) by the given delta (dx,dy).
The *time* parameter is given so that if auto-keying is enabled a new keyframe will be set.




.. method:: BezierCurve.removeControlPointByIndex(index)


    :param index: :class:`int`

Removes the control point at the given *index* (zero-based). An *index* out of range does nothing.




.. method:: BezierCurve.setActivated(time, activated)


    :param time: :class:`int`
    :param activated: :class:`bool`


Set a new keyframe for the *activated* parameter at the given *time*


.. method:: BezierCurve.setColor(time, r, g, b)


    :param time: :class:`int`
    :param r: :class:`float`
    :param g: :class:`float`
    :param b: :class:`float`


Set a new keyframe for the *color* parameter at the given *time*




.. method:: BezierCurve.setCompositingOperator(op)


    :param op: :attr:`MergingFunctionEnum<NatronEngine.Natron.MergingFunctionEnum>`


Set the compositing operator for this shape.



.. method:: BezierCurve.setCurveFinished(finished)


    :param finished: :class:`bool`


Set whether the curve should be finished or not. See :func:`isCurveFinished()<NatronEngine.BezierCurve.isCurveFinished>`.
It doesn't close an open Bezier (see :func:`isOpenBezier()<NatronEngine.BezierCurve.isOpenBezier>`), which is never
finished, and is rendered all the same. As on any shape, it resets the transform center: it removes the animation of
the *center* parameter and moves the center to the middle of the shape's bounding box at the current frame.



.. method:: BezierCurve.setFeatherDistance(dist, time)


    :param dist: :class:`float`
    :param time: :class:`int`



Set a new keyframe for the *feather distance* parameter at the given *time*


.. method:: BezierCurve.setFeatherFallOff(falloff, time)


    :param falloff: :class:`float`
    :param time: :class:`int`


Set a new keyframe for the *feather fall-off* parameter at the given *time*



.. method:: BezierCurve.setFeatherPointAtIndex(index, time, x, y, lx, ly, rx, ry)


    :param index: :class:`int`
    :param time: :class:`int`
    :param x: :class:`float`
    :param y: :class:`float`
    :param lx: :class:`float`
    :param ly: :class:`float`
    :param rx: :class:`float`
    :param ry: :class:`float`

Set the feather point at the given *index* at  the position (x,y) with the left Bezier point
at (lx,ly) and right Bezier point at (rx,ry).

The *time* parameter is given so that if auto-keying is enabled a new keyframe will be set.


.. method:: BezierCurve.setFeatherPointBroken(index, broken)

    :param index: :class:`int`
    :param broken: :class:`bool`

Breaks the tangents of the feather point at the given *index* (zero-based), or aligns them again
if *broken* is False, as :func:`setPointBroken<NatronEngine.BezierCurve.setPointBroken>` does for the
control point. The Viewer breaks the tangents of the control point and of its feather point together.

.. versionadded:: 2.6



.. method:: BezierCurve.setOpacity(opacity, time)


    :param opacity: :class:`float`
    :param time: :class:`int`


Set a new keyframe for the *opacity* parameter at the given *time*



.. method:: BezierCurve.setOverlayColor(r, g, b)


    :param r: :class:`float`
    :param g: :class:`float`
    :param b: :class:`float`



Set the overlay color of this shape


.. method:: BezierCurve.setPointAtIndex(index, time, x, y, lx, ly, rx, ry)


    :param index: :class:`int`
    :param time: :class:`int`
    :param x: :class:`float`
    :param y: :class:`float`
    :param lx: :class:`float`
    :param ly: :class:`float`
    :param rx: :class:`float`
    :param ry: :class:`float`


Set the point at the given *index* at  the position (x,y) with the left Bezier point
at (lx,ly) and right Bezier point at (rx,ry).

The *time* parameter is given so that if auto-keying is enabled a new keyframe will be set.
Unless the tangents of the point are broken (see :func:`setPointBroken<NatronEngine.BezierCurve.setPointBroken>`),
they are realigned with the point when they are read and rendered.



.. method:: BezierCurve.setPointBroken(index, broken)

    :param index: :class:`int`
    :param broken: :class:`bool`

Breaks the tangents of the control point at the given *index* (zero-based), or aligns them again
if *broken* is False. The tangents of a point that is not broken are realigned with the point when
they are read and rendered: e.g. a point at (50, 20) whose tangents
:func:`setPointAtIndex<NatronEngine.BezierCurve.setPointAtIndex>` set to (30, 35) and (75, 20)
keeps them only if they are broken. The broken state is not animated, and is saved with the project.

.. versionadded:: 2.6
