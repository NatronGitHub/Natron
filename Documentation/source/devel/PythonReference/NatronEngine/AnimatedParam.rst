.. currentmodule:: NatronEngine
.. _AnimatedParam:

AnimatedParam
*************

**Inherits** :doc:`Param`

**Inherited by:** :doc:`StringParamBase`, :doc:`PathParam`, :doc:`OutputFileParam`, :doc:`FileParam`, :doc:`StringParam`, :doc:`BooleanParam`, :doc:`ChoiceParam`, :doc:`ColorParam`, :doc:`DoubleParam`, :doc:`Double2DParam`, :doc:`Double3DParam`, :doc:`IntParam`, :doc:`Int2DParam`, :doc:`Int3DParam`

Synopsis
--------

This is the base class for all parameters which have the property :func:`canAnimate<NatronEngine.Param.getCanAnimate>` set to True.
See the :ref:`detailed description<details>` below

Functions
^^^^^^^^^

- def :meth:`deleteValueAtTime<NatronEngine.AnimatedParam.deleteValueAtTime>` (time[, dimension=0])
- def :meth:`getCurrentTime<NatronEngine.AnimatedParam.getCurrentTime>` ()
- def :meth:`getDerivativeAtTime<NatronEngine.AnimatedParam.getDerivativeAtTime>` (time[, dimension=0])
- def :meth:`getExpression<NatronEngine.AnimatedParam.getExpression>` (dimension)
- def :meth:`getIntegrateFromTimeToTime<NatronEngine.AnimatedParam.getIntegrateFromTimeToTime>` (time1, time2[, dimension=0])
- def :meth:`getInterpolationAtTime<NatronEngine.AnimatedParam.getInterpolationAtTime>` (time[, dimension=0])
- def :meth:`getIsAnimated<NatronEngine.AnimatedParam.getIsAnimated>` ([dimension=0])
- def :meth:`getKeyIndex<NatronEngine.AnimatedParam.getKeyIndex>` (time[, dimension=0])
- def :meth:`getKeyTime<NatronEngine.AnimatedParam.getKeyTime>` (index, dimension)
- def :meth:`getNumKeys<NatronEngine.AnimatedParam.getNumKeys>` ([dimension=0])
- def :meth:`removeAnimation<NatronEngine.AnimatedParam.removeAnimation>` ([dimension=0])
- def :meth:`setExpression<NatronEngine.AnimatedParam.setExpression>` (expr, hasRetVariable[, dimension=0])
- def :meth:`setDerivativesAtTime<NatronEngine.AnimatedParam.setDerivativesAtTime>` (time, left, right[, dimension=0])
- def :meth:`setInterpolationAtTime<NatronEngine.AnimatedParam.setInterpolationAtTime>` (time, interpolation[, dimension=0])

.. _details:

Detailed Description
--------------------

Animating parameters have values that may change throughout the time. To enable animation
the parameter should have at least 1 keyframe. Keyframes can be added in the derived class
(since function signature is type specific) with the *setValueAtTime* function.
Once 2 keyframes are active on the parameter, the value of the parameter will be interpolated
automatically by Natron for a given time.
You can control keyframes by adding,removing, changing their values and their :class:`KeyFrameTypeEnum<NatronEngine.Natron.KeyframeTypeEnum>` type.

Note that by default new keyframes are always with a **Smooth** interpolation.

Moreover parameters can have Python expressions set on them to control their value. In that case, the expression takes
precedence over any animation that the parameter may have, meaning that the value of the parameter would be computed
using the expression provided.

A *dimension* that the parameter doesn't have changes nothing (see :doc:`Param`). A
:doc:`StringParamBase` is constant: its derivative and its integral are 0.

.. versionchanged:: 2.6
   A *dimension* out of range, and the derivative or the integral of a string parameter, could crash Natron.


Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^



.. method:: AnimatedParam.deleteValueAtTime(time[, dimension=0])


    :param time: :class:`float`
    :param dimension: :class:`int`

Removes a keyframe at the given *time* and *dimension* for this parameter, if such
keyframe exists.




.. method:: AnimatedParam.getCurrentTime()


    :rtype: :class:`int`

Convenience function: returns the current time on the timeline




.. method:: AnimatedParam.getDerivativeAtTime(time[, dimension=0])


    :param time: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`float`

Returns the derivative of the parameter at the given *time* and for the given
*dimension*. The derivative is computed on the animation curve of the parameter.
This function is irrelevant for parameters that have an expression.




.. method:: AnimatedParam.getExpression(dimension)


    :param dimension: :class:`int`
    :rtype: :class:`str`

Returns the Python expression set on the parameter at the given dimension.
When no expression is set, this function returns an empty string.



.. method:: AnimatedParam.getIntegrateFromTimeToTime(time1, time2[, dimension=0])


    :param time1: :class:`float`
    :param time2: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`float`

Integrates the value of the parameter over the range [*time1* - *time2*].
This is done using the animation curve of the parameter of the given *dimension*.
Note that if this parameter has an expression, the return value is irrelevant.



.. method:: AnimatedParam.getInterpolationAtTime(time[, dimension=0])

    :param time: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`KeyframeTypeEnum<NatronEngine.Natron.KeyframeTypeEnum>`

Returns the interpolation of the keyframe at the given *time* on the animation curve of the
given *dimension*, as set by :func:`setInterpolationAtTime()<NatronEngine.AnimatedParam.setInterpolationAtTime>`.
If there is no keyframe at that *time*, or the *dimension* does not exist, this method returns
``NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeNone``.

.. versionadded:: 2.6


Example::

    if app1.Blur2.size.getInterpolationAtTime(56) == NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeConstant:
        print("constant")


.. method:: AnimatedParam.getIsAnimated([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`bool`

Returns whether the given *dimension* has an animation or not.
This returns true if the underlying animation curve has 1 or more keyframes.




.. method:: AnimatedParam.getKeyIndex(time[, dimension=0])


    :param time: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`int`

Returns the index of the keyframe at the given *time* for the animation curve
at the given *dimension*, or -1 if no such keyframe could be found.




.. method:: AnimatedParam.getKeyTime(index, dimension)


    :param index: :class:`int`
    :param dimension: :class:`int`
    :rtype: :class:`tuple`

Returns a tuple [bool,float] where the first member is True if a keyframe exists at
the given *index* for the animation curve at the given *dimension*.
The second *float* member is the keyframe exact time.





.. method:: AnimatedParam.getNumKeys([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`int`

Returns the number of keyframes for the animation curve at the given *dimension*.




.. method:: AnimatedParam.removeAnimation([dimension=0])


    :param dimension: :class:`int`

Removes all animation for the animation curve at the given *dimension*.
Note that this will not remove any expression set.




.. method:: AnimatedParam.setExpression(expr, hasRetVariable[, dimension=0])


    :param expr: :class:`str`
    :param hasRetVariable: :class:`bool`
    :param dimension: :class:`int`
    :rtype: :class:`bool`

Set the Python expression *expr* on the parameter at the given *dimension*
If *hasRetVariable* is True, then *expr* is assumed to have a variable *ret* declared.
Otherwise, Natron will declare the *ret* variable itself.

Returns True on success. If the expression is invalid (a syntax error, an unknown name,
or an exception when it is evaluated at the current frame), it is not set, and the previous
expression of that *dimension* is removed: the method prints the error (in the Script Editor
of the GUI, on the standard output of NatronRenderer) and returns False. Check the returned value.
While a project or a PyPlug loads (the script of a project saved as Python, of a PyPlug or of a
toolset), an invalid expression is kept all the same, as a project in the ``.ntp`` format keeps it,
and the method still returns False: the parameter shows it as invalid, and an expression that only
fails at the current frame is evaluated at the other frames.
The parameters of Roto shapes and paint strokes take expressions too, which read the shape as **thisItem**; on a
parameter of a Roto or RotoPaint node, the expression goes to the selected shapes, and with no shape selected it is
refused (see :ref:`the expressions of Roto shapes<rotoItemExpressions>`).

.. method:: AnimatedParam.setDerivativesAtTime(time, left, right[, dimension=0])

    :param time: :class:`float`
    :param left: :class:`float`
    :param right: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`bool`

Sets the derivatives (the slopes of the tangents, in value units per frame) of the animation
curve of the given *dimension* on each side of the keyframe at *time*: *left* before it, *right*
after it. The keyframe becomes free (*eKeyframeTypeFree*), as when its tangents are moved in the
Curve Editor: Natron no longer computes its derivatives when the curve changes.
If the parameter is not animated or has no keyframe at *time*, if *dimension* doesn't exist, or if the parameter isn't a
floating-point one (:doc:`DoubleParam`, :doc:`ColorParam`...: the curves of the other parameters are
constant between keyframes), this method returns False.
It must be called from the main thread: in a render callback or a Python thread, it raises
:class:`RuntimeError` (see :ref:`here<effectGraphEdits>`).

.. versionadded:: 2.6

.. method:: AnimatedParam.setInterpolationAtTime(time, interpolation[, dimension=0])

    :param time: :class:`float`
    :param interpolation: :class:`KeyFrameTypeEnum<NatronEngine.KeyFrameTypeEnum>`
    :param dimension: :class:`int`
    :rtype: :class:`bool`


Set the interpolation of the animation curve of the given dimension at the given keyframe.
If no such keyframe could be found, this method returns False.
Upon success, this method returns True.
It must be called from the main thread: in a render callback or a Python thread, it raises
:class:`RuntimeError` (see :ref:`here<effectGraphEdits>`).

.. versionchanged:: 2.6
   Raises :class:`RuntimeError` off the main thread. Before, it ran on the calling thread.

Example::

    app1.Blur2.size.setInterpolationAtTime(56,NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeConstant,0)
