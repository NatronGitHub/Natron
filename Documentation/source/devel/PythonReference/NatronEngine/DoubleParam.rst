.. currentmodule:: NatronEngine
.. _DoubleParam:

DoubleParam
***********

**Inherits** :doc:`AnimatedParam`

**Inherited by:** :doc:`Double2DParam`, :doc:`Double3DParam`

Synopsis
--------

A double param can contain one or multiple floating point values.
See :ref:`detailed<double.details>` description...

Functions
^^^^^^^^^

- def :meth:`get<NatronEngine.DoubleParam.get>` ()
- def :meth:`get<NatronEngine.DoubleParam.get>` (frame)
- def :meth:`getDefaultInterpolation<NatronEngine.DoubleParam.getDefaultInterpolation>` ()
- def :meth:`getDefaultValue<NatronEngine.DoubleParam.getDefaultValue>` ([dimension=0])
- def :meth:`getDefaultValueIsNormalized<NatronEngine.DoubleParam.getDefaultValueIsNormalized>` ([dimension=0])
- def :meth:`getDisplayMaximum<NatronEngine.DoubleParam.getDisplayMaximum>` (dimension)
- def :meth:`getDisplayMinimum<NatronEngine.DoubleParam.getDisplayMinimum>` (dimension)
- def :meth:`getMaximum<NatronEngine.DoubleParam.getMaximum>` ([dimension=0])
- def :meth:`getMinimum<NatronEngine.DoubleParam.getMinimum>` ([dimension=0])
- def :meth:`getValue<NatronEngine.DoubleParam.getValue>` ([dimension=0])
- def :meth:`getValueAtTime<NatronEngine.DoubleParam.getValueAtTime>` (time[, dimension=0])
- def :meth:`getValueIsNormalized<NatronEngine.DoubleParam.getValueIsNormalized>` ([dimension=0])
- def :meth:`restoreDefaultValue<NatronEngine.DoubleParam.restoreDefaultValue>` ([dimension=0])
- def :meth:`set<NatronEngine.DoubleParam.set>` (x)
- def :meth:`set<NatronEngine.DoubleParam.set>` (x, frame)
- def :meth:`setDefaultInterpolation<NatronEngine.DoubleParam.setDefaultInterpolation>` (interpolation)
- def :meth:`setDefaultValue<NatronEngine.DoubleParam.setDefaultValue>` (value[, dimension=0])
- def :meth:`setDefaultValueIsNormalized<NatronEngine.DoubleParam.setDefaultValueIsNormalized>` (axis[, dimension=0])
- def :meth:`setDisplayMaximum<NatronEngine.DoubleParam.setDisplayMaximum>` (maximum[, dimension=0])
- def :meth:`setDisplayMinimum<NatronEngine.DoubleParam.setDisplayMinimum>` (minimum[, dimension=0])
- def :meth:`setMaximum<NatronEngine.DoubleParam.setMaximum>` (maximum[, dimension=0])
- def :meth:`setMinimum<NatronEngine.DoubleParam.setMinimum>` (minimum[, dimension=0])
- def :meth:`setValue<NatronEngine.DoubleParam.setValue>` (value[, dimension=0])
- def :meth:`setValueAtTime<NatronEngine.DoubleParam.setValueAtTime>` (value, time[, dimension=0])
- def :meth:`setValueIsNormalized<NatronEngine.DoubleParam.setValueIsNormalized>` (state[, dimension=0])


.. _double.details:

Detailed Description
--------------------


A double param usually has 1 to 3 dimensions (see :doc:`Double2DParam` and :doc:`Double3DParam`).
A parameter of more dimensions, such as a rectangle (4 values) or the Extra Matrix of a Roto node
and of its shapes (9 values), is a :doc:`DoubleParam`: its values are read and set by dimension
(:meth:`getValue(dimension)<NatronEngine.DoubleParam.getValue>`, :meth:`setValue(value, dimension)<NatronEngine.DoubleParam.setValue>`).
Usually this is used to represent a single floating point value that may animate over time.

The user interface for them varies depending on the number of dimensions.

A 1-dimensional :doc:`DoubleParam`

.. figure:: doubleParam.png

A 2-dimensional :doc:`Double2DParam`

.. figure:: double2DParam.png

A 3-dimensional :doc:`Double3DParam`

.. figure:: double3DParam.png

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^



.. method:: DoubleParam.get(frame)


    :param frame: :class:`float`
    :rtype: :class:`float`

Returns the value of this parameter at the given *frame*. If the animation curve has an
animation (see :func:`getIsAnimated(dimension)<NatronEngine.AnimatedParam.getIsAnimated>` then the
value will be interpolated using the *interpolation* chosen by the user for the curve.




.. method:: DoubleParam.get()
    :noindex:


    :rtype: :class:`float`

Returns the value of this parameter at the given current timeline's time.



.. method:: DoubleParam.getDefaultInterpolation()


    :rtype: :class:`KeyframeTypeEnum<NatronEngine.Natron.KeyframeTypeEnum>`


Returns the interpolation of the keyframes added to this parameter from now on: the one that
:func:`setDefaultInterpolation()<NatronEngine.DoubleParam.setDefaultInterpolation>` set, or that the
OpenFX plug-in of the parameter chose (``kOfxParamInterpType``), else Natron's default, ``eKeyframeTypeSmooth``.

.. versionadded:: 2.6



.. method:: DoubleParam.getDefaultValue([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`float`

Returns the default value for this parameter. *dimension* is meaningless for the DoubleParam
class because it is 1-dimensional, but is useful for inherited classes :doc:`Double2DParam`
and :doc:`Double3DParam`




.. method:: DoubleParam.getDisplayMaximum(dimension)


    :param dimension: :class:`int`
    :rtype: :class:`float`

Returns the display maximum for this parameter at the given *dimension*.
The display maximum is the maximum value visible on the slider, internally the value
can exceed this range.




.. method:: DoubleParam.getDisplayMinimum(dimension)


    :param dimension: :class:`int`
    :rtype: :class:`float`


Returns the display minimum for this parameter at the given *dimension*.
The display minimum is the minimum value visible on the slider, internally the value
can exceed this range.



.. method:: DoubleParam.getMaximum([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`float`


Returns the maximum for this parameter at the given *dimension*.
The maximum value cannot be exceeded and any higher value will be clamped to this value.



.. method:: DoubleParam.getMinimum([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`float`



Returns the minimum for this parameter at the given *dimension*.
The minimum value cannot be exceeded and any lower value will be clamped to this value.


.. method:: DoubleParam.getValue([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`float`


Returns the value of this parameter at the given *dimension* at the current timeline's time.



.. method:: DoubleParam.getValueAtTime(time[, dimension=0])


    :param time: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`float`


Returns the value of this parameter at the given *dimension* at the given *time*.

If the animation curve has an
animation (see :func:`getIsAnimated(dimension)<NatronEngine.AnimatedParam.getIsAnimated>` then the
value will be interpolated using the *interpolation* chosen by the user for the curve.



.. method:: DoubleParam.getDefaultValueIsNormalized([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`ValueIsNormalizedEnum<NatronEngine.Natron.ValueIsNormalizedEnum>`


Returns the axis (width or height, see :attr:`ValueIsNormalizedEnum<NatronEngine.Natron.ValueIsNormalizedEnum>`) that the default value of the given *dimension* is
normalised against: the axis of the values if they are normalised (see
:func:`getValueIsNormalized<NatronEngine.DoubleParam.getValueIsNormalized>`), or
*eValueIsNormalizedNone* if the default values are not normalised or the dimension has no axis.
See :func:`setDefaultValueIsNormalized<NatronEngine.DoubleParam.setDefaultValueIsNormalized>`.

.. versionadded:: 2.6



.. method:: DoubleParam.getValueIsNormalized([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`ValueIsNormalizedEnum<NatronEngine.Natron.ValueIsNormalizedEnum>`


Returns the axis (width or height, see :attr:`ValueIsNormalizedEnum<NatronEngine.Natron.ValueIsNormalizedEnum>`) that the values of the given *dimension* are normalised
against, or *eValueIsNormalizedNone* if they are not normalised.
See :func:`setValueIsNormalized<NatronEngine.DoubleParam.setValueIsNormalized>`.

.. versionadded:: 2.6



.. method:: DoubleParam.restoreDefaultValue([dimension=0])


    :param dimension: :class:`int`


Removes the animation and the expression of the given *dimension* of this parameter, and sets
its value to the default value.

A *dimension* that the parameter doesn't have is ignored.

.. versionchanged:: 2.6
   A *dimension* out of range is ignored (it could crash Natron).




.. method:: DoubleParam.set(x, frame)


    :param x: :class:`float`
    :param frame: :class:`float`


Set a new keyframe on the parameter with the value *x* at the given *frame*.




.. method:: DoubleParam.set(x)
    :noindex:


    :param x: :class:`float`

Set the value of this parameter to be *x*.
If this parameter is animated (see :func:`getIsAnimated(dimension)<NatronEngine.AnimatedParam.getIsAnimated>`
then this function will automatically add a keyframe at the timeline's current time.




.. method:: DoubleParam.setDefaultInterpolation(interpolation)


    :param interpolation: :class:`KeyframeTypeEnum<NatronEngine.Natron.KeyframeTypeEnum>`


Sets the interpolation of the keyframes added to this parameter from now on, in every dimension,
whoever adds them: :func:`setValueAtTime()<NatronEngine.DoubleParam.setValueAtTime>`, the user, or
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



.. method:: DoubleParam.setDefaultValue(value[, dimension=0])


    :param value: :class:`float`
    :param dimension: :class:`int`

Set the default *value* for this parameter at the given *dimension*.

A *dimension* that the parameter doesn't have is ignored.

.. versionchanged:: 2.6
   A *dimension* out of range is ignored (it could crash Natron).





.. method:: DoubleParam.setDisplayMaximum(maximum[, dimension=0])


    :param maximum: :class:`float`
    :param dimension: :class:`int`

Set the display maximum of the parameter to be *maximum* for the given *dimension*.
See :func:`getDisplayMaximum<NatronEngine.DoubleParam.getDisplayMaximum>`




.. method:: DoubleParam.setDisplayMinimum(minimum[, dimension=0])


    :param minimum: :class:`float`
    :param dimension: :class:`int`


Set the display minimum of the parameter to be *minmum* for the given *dimension*.
See :func:`getDisplayMinimum<NatronEngine.DoubleParam.getDisplayMinimum>`



.. method:: DoubleParam.setMaximum(maximum[, dimension=0])


    :param maximum: :class:`float`
    :param dimension: :class:`int`

Set the maximum of the parameter to be *maximum* for the given *dimension*.
See :func:`getMaximum<NatronEngine.DoubleParam.getMaximum>`




.. method:: DoubleParam.setMinimum(minimum[, dimension=0])


    :param minimum: :class:`float`
    :param dimension: :class:`int`



Set the minimum of the parameter to be *minimum* for the given *dimension*.
See :func:`getMinimum<NatronEngine.DoubleParam.getMinimum>`


.. method:: DoubleParam.setValue(value[, dimension=0])


    :param value: :class:`float`
    :param dimension: :class:`int`

Same as :func:`set(value,dimension)<NatronEngine.DoubleParam.set>`




.. method:: DoubleParam.setValueAtTime(value, time[, dimension=0])


    :param value: :class:`float`
    :param time: :class:`float`
    :param dimension: :class:`int`

Same as :func:`set(value,time,dimension)<NatronEngine.DoubleParam.set>`



.. method:: DoubleParam.setDefaultValueIsNormalized(axis[, dimension=0])


    :param axis: :class:`ValueIsNormalizedEnum<NatronEngine.Natron.ValueIsNormalizedEnum>`
    :param dimension: :class:`int`

Sets the axis (width or height, see :attr:`ValueIsNormalizedEnum<NatronEngine.Natron.ValueIsNormalizedEnum>`) that the default value of the given *dimension* is
normalised against, so that :func:`restoreDefaultValue<NatronEngine.DoubleParam.restoreDefaultValue>`
gives the value of the default in pixels: the default of a parameter of one of the deprecated
OpenFX Normalised types (see :func:`setValueIsNormalized<NatronEngine.DoubleParam.setValueIsNormalized>`),
or a default given in normalised coordinates. A copy of such a parameter on a group (an alias,
or *Pick...*) has the normalisation of its default values, which the projects keep.
*eValueIsNormalizedNone* makes the default values of every dimension not normalised, unless
the given *dimension* has no axis already (:func:`getDefaultValueIsNormalized<NatronEngine.DoubleParam.getDefaultValueIsNormalized>`
returns *eValueIsNormalizedNone*): then it changes nothing, so that the states of a parameter can
be copied one dimension at a time.

It applies only to user parameters, as :meth:`setMaximum<NatronEngine.DoubleParam.setMaximum>`
does. A *dimension* that the parameter doesn't have is ignored.

.. versionadded:: 2.6



.. method:: DoubleParam.setValueIsNormalized(state[, dimension=0])


    :param state: :class:`ValueIsNormalizedEnum<NatronEngine.Natron.ValueIsNormalizedEnum>`
    :param dimension: :class:`int`

Sets the axis (width or height, see :attr:`ValueIsNormalizedEnum<NatronEngine.Natron.ValueIsNormalizedEnum>`) that the values of the given *dimension* are normalised
against, as for a parameter of one of the deprecated OpenFX types
*kOfxParamDoubleTypeNormalisedX*, *kOfxParamDoubleTypeNormalisedY*,
*kOfxParamDoubleTypeNormalisedXAbsolute*, *kOfxParamDoubleTypeNormalisedYAbsolute*,
*kOfxParamDoubleTypeNormalisedXY* and *kOfxParamDoubleTypeNormalisedXYAbsolute*: the values
are stored as they are, between 0 and 1, and the parameter shows them, and its overlay handle
moves them, in pixels. A copy of such a parameter on a group (an alias, or *Pick...*) is
normalised as the parameter, which the projects keep.

It applies only to user parameters, as :meth:`setMaximum<NatronEngine.DoubleParam.setMaximum>`
does: the call does nothing on a parameter of a plug-in, whose normalisation is set by the plug-in.
A *dimension* that the parameter doesn't have is ignored.

.. versionadded:: 2.6
