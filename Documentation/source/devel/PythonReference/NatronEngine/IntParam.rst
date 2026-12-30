.. currentmodule:: NatronEngine
.. _IntParam:

IntParam
********

*Inherits* :doc:`AnimatedParam`

**Inherited by:** :doc:`Int2DParam`, :doc:`Int3DParam`

Synopsis
--------

An IntParam can contain one or multiple int values.
See :ref:`detailed<int.details>` description...

Functions
^^^^^^^^^

- def :meth:`get<NatronEngine.IntParam.get>` ()
- def :meth:`get<NatronEngine.IntParam.get>` (frame)
- def :meth:`getDefaultInterpolation<NatronEngine.IntParam.getDefaultInterpolation>` ()
- def :meth:`getDefaultValue<NatronEngine.IntParam.getDefaultValue>` ([dimension=0])
- def :meth:`getDisplayMaximum<NatronEngine.IntParam.getDisplayMaximum>` (dimension)
- def :meth:`getDisplayMinimum<NatronEngine.IntParam.getDisplayMinimum>` (dimension)
- def :meth:`getMaximum<NatronEngine.IntParam.getMaximum>` ([dimension=0])
- def :meth:`getMinimum<NatronEngine.IntParam.getMinimum>` ([dimension=0])
- def :meth:`getValue<NatronEngine.IntParam.getValue>` ([dimension=0])
- def :meth:`getValueAtTime<NatronEngine.IntParam.getValueAtTime>` (time[, dimension=0])
- def :meth:`restoreDefaultValue<NatronEngine.IntParam.restoreDefaultValue>` ([dimension=0])
- def :meth:`set<NatronEngine.IntParam.set>` (x)
- def :meth:`set<NatronEngine.IntParam.set>` (x, frame)
- def :meth:`setDefaultInterpolation<NatronEngine.IntParam.setDefaultInterpolation>` (interpolation)
- def :meth:`setDefaultValue<NatronEngine.IntParam.setDefaultValue>` (value[, dimension=0])
- def :meth:`setDisplayMaximum<NatronEngine.IntParam.setDisplayMaximum>` (maximum[, dimension=0])
- def :meth:`setDisplayMinimum<NatronEngine.IntParam.setDisplayMinimum>` (minimum[, dimension=0])
- def :meth:`setMaximum<NatronEngine.IntParam.setMaximum>` (maximum[, dimension=0])
- def :meth:`setMinimum<NatronEngine.IntParam.setMinimum>` (minimum[, dimension=0])
- def :meth:`setValue<NatronEngine.IntParam.setValue>` (value[, dimension=0])
- def :meth:`setValueAtTime<NatronEngine.IntParam.setValueAtTime>` (value, time[, dimension=0])

.. _int.details:

Detailed Description
--------------------


An int param usually has 1 to 3 dimensions (see :doc:`Int2DParam` and :doc:`Int3DParam`).
A parameter of more dimensions, such as a rectangle (4 values), is an :doc:`IntParam`: its values
are read and set by dimension (:meth:`getValue(dimension)<NatronEngine.IntParam.getValue>`,
:meth:`setValue(value, dimension)<NatronEngine.IntParam.setValue>`).
Usually this is used to represent a single integer value that may animate over time.

The user interface for them varies depending on the number of dimensions.
*Screenshots are the same than for the :doc`DoubleParam` because the user interface is the same*

A 1-dimensional :doc:`IntParam`

.. figure:: doubleParam.png

A 2-dimensional :doc:`Int2DParam`

.. figure:: double2DParam.png

A 3-dimensional :doc:`Int3DParam`

.. figure:: double3DParam.png

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^



.. method:: IntParam.get(frame)


    :param frame: :class:`float`
    :rtype: :class:`int`


Returns the value of this parameter at the given *frame*. If the animation curve has an
animation (see :func:`getIsAnimated(dimension)<NatronEngine.AnimatedParam.getIsAnimated>` then the
value will be interpolated using the *interpolation* chosen by the user for the curve.



.. method:: IntParam.get()
    :noindex:


    :rtype: :class:`int`


Returns the value of this parameter at the given current timeline's time.




.. method:: IntParam.getDefaultInterpolation()


    :rtype: :class:`KeyframeTypeEnum<NatronEngine.Natron.KeyframeTypeEnum>`


Returns the interpolation of the keyframes added to this parameter from now on: the one that
:func:`setDefaultInterpolation()<NatronEngine.IntParam.setDefaultInterpolation>` set, or that the
OpenFX plug-in of the parameter chose (``kOfxParamInterpType``), else Natron's default, ``eKeyframeTypeConstant``.

.. versionadded:: 2.6



.. method:: IntParam.getDefaultValue([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`int`


Returns the default value for this parameter. *dimension* is meaningless for the IntParam
class because it is 1-dimensional, but is useful for inherited classes :doc:`Int2DParam`
and :doc:`Int3DParam`



.. method:: IntParam.getDisplayMaximum(dimension)


    :param dimension: :class:`int`
    :rtype: :class:`int`


Returns the display maximum for this parameter at the given *dimension*.
The display maximum is the maximum value visible on the slider, internally the value
can exceed this range.



.. method:: IntParam.getDisplayMinimum(dimension)


    :param dimension: :class:`int`
    :rtype: :class:`int`

Returns the display minimum for this parameter at the given *dimension*.
The display minimum is the minimum value visible on the slider, internally the value
can exceed this range.





.. method:: IntParam.getMaximum([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`int`

Returns the maximum for this parameter at the given *dimension*.
The maximum value cannot be exceeded and any higher value will be clamped to this value.





.. method:: IntParam.getMinimum([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`int`


Returns the minimum for this parameter at the given *dimension*.
The minimum value cannot be exceeded and any lower value will be clamped to this value.




.. method:: IntParam.getValue([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`int`


Returns the value of this parameter at the given *dimension* at the current timeline's time.




.. method:: IntParam.getValueAtTime(time[, dimension=0])


    :param time: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`int`


Returns the value of this parameter at the given *dimension* at the given *time*.

If the animation curve has an
animation (see :func:`getIsAnimated(dimension)<NatronEngine.AnimatedParam.getIsAnimated>` then the
value will be interpolated using the *interpolation* chosen by the user for the curve.




.. method:: IntParam.restoreDefaultValue([dimension=0])


    :param dimension: :class:`int`


Removes the animation and the expression of the given *dimension* of this parameter, and sets
its value to the default value.

A *dimension* that the parameter doesn't have is ignored.

.. versionchanged:: 2.6
   A *dimension* out of range is ignored (it could crash Natron).




.. method:: IntParam.set(x, frame)


    :param x: :class:`int`
    :param frame: :class:`float`

Set a new keyframe on the parameter with the value *x* at the given *frame*.





.. method:: IntParam.set(x)
    :noindex:


    :param x: :class:`int`


Set the value of this parameter to be *x*.
If this parameter is animated (see :func:`getIsAnimated(dimension)<NatronEngine.AnimatedParam.getIsAnimated>`
then this function will automatically add a keyframe at the timeline's current time.




.. method:: IntParam.setDefaultInterpolation(interpolation)


    :param interpolation: :class:`KeyframeTypeEnum<NatronEngine.Natron.KeyframeTypeEnum>`


Sets the interpolation of the keyframes added to this parameter from now on, in every dimension,
whoever adds them: :func:`setValueAtTime()<NatronEngine.IntParam.setValueAtTime>`, the user, or
the plug-in. It is one of ``eKeyframeTypeConstant``, ``eKeyframeTypeLinear``,
``eKeyframeTypeSmooth``, ``eKeyframeTypeCatmullRom``, ``eKeyframeTypeCubic`` and
``eKeyframeTypeHorizontal``; another value raises :class:`ValueError`. The existing keyframes keep
their interpolation (see
:func:`setInterpolationAtTime()<NatronEngine.AnimatedParam.setInterpolationAtTime>`).

A user parameter saves it with the project. A project doesn't save it on a parameter of a plug-in:
there, it lasts until the node is created again, and the plug-in then sets its own. A Group
exported as a PyPlug sets it again on its parameters and on those of its nodes (see
:ref:`pyplugWriting-ext`).

.. versionadded:: 2.6



.. method:: IntParam.setDefaultValue(value[, dimension=0])


    :param value: :class:`int`
    :param dimension: :class:`int`

Set the default *value* for this parameter at the given *dimension*.

A *dimension* that the parameter doesn't have is ignored.

.. versionchanged:: 2.6
   A *dimension* out of range is ignored (it could crash Natron).





.. method:: IntParam.setDisplayMaximum(maximum[, dimension=0])


    :param maximum: :class:`int`
    :param dimension: :class:`int`


Set the display maximum of the parameter to be *maximum* for the given *dimension*.
See :func:`getDisplayMaximum<NatronEngine.IntParam.getDisplayMaximum>`




.. method:: IntParam.setDisplayMinimum(minimum[, dimension=0])


    :param minimum: :class:`int`
    :param dimension: :class:`int`



Set the display minimum of the parameter to be *minmum* for the given *dimension*.
See :func:`getDisplayMinimum<NatronEngine.IntParam.getDisplayMinimum>`




.. method:: IntParam.setMaximum(maximum[, dimension=0])


    :param maximum: :class:`int`
    :param dimension: :class:`int`

Set the maximum of the parameter to be *maximum* for the given *dimension*.
See :func:`getMaximum<NatronEngine.IntParam.getMaximum>`






.. method:: IntParam.setMinimum(minimum[, dimension=0])


    :param minimum: :class:`int`
    :param dimension: :class:`int`


Set the minimum of the parameter to be *minimum* for the given *dimension*.
See :func:`getMinimum<NatronEngine.IntParam.getMinimum>`





.. method:: IntParam.setValue(value[, dimension=0])


    :param value: :class:`int`
    :param dimension: :class:`int`



Same as :func:`set(value,dimension)<NatronEngine.IntParam.set>`




.. method:: IntParam.setValueAtTime(value, time[, dimension=0])


    :param value: :class:`int`
    :param time: :class:`float`
    :param dimension: :class:`int`


Same as :func:`set(value,time,dimension)<NatronEngine.IntParam.set>`





