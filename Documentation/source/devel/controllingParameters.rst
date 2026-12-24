.. _controlParams:

Controlling parameters
=======================


Accessing a node's parameters:
------------------------------

As for nodes, :doc:`parameters<PythonReference/NatronEngine/Param>` are :ref:`auto-declared<autoVar>` objects.
You can access an existing parameter of a node by its *script-name*::

    app.Blur1.size

Note that you can also access a parameter with the :func:`getParam(scriptName)<NatronEngine.Effect.getParam>` function::

    param = app.Blur1.getParam("size")

but you should not ever need it because Natron pre-declared all variables for you.

The *script-name* of a parameter is visible in the user interface when hovering the parameter
in the settings panel with the mouse. This is the name in **bold**:

.. figure:: paramScriptName.png
    :width: 200px
    :align: center

Parameters type:
----------------

Each parameter has a type to represent internally different data-types, here is a list of
all existing parameters:

    * :doc:`IntParam<PythonReference/NatronEngine/IntParam>` to store 1-dimensional integers

    * :doc:`Int2DParam<PythonReference/NatronEngine/Int2DParam>` to store 2-dimensional integers

    * :doc:`Int3DParam<PythonReference/NatronEngine/Int3DParam>` to store 3-dimensional integers

    * :doc:`DoubleParam<PythonReference/NatronEngine/DoubleParam>` to store 1-dimensional floating point

    * :doc:`Double2DParam<PythonReference/NatronEngine/Double2DParam>` to store 2-dimensional floating point

    * :doc:`Double3DParam<PythonReference/NatronEngine/Double3DParam>` to store 3-dimensional floating point

    * :doc:`BooleanParam<PythonReference/NatronEngine/BooleanParam>` to store 1-dimensional boolean (checkbox)

    * :doc:`ButtonParam<PythonReference/NatronEngine/ButtonParam>` to add a push-button

    * :doc:`ChoiceParam<PythonReference/NatronEngine/ChoiceParam>` a 1-dimensional drop-down (combobox)

    * :doc:`ColorParam<PythonReference/NatronEngine/ColorParam>` to store an RGB or RGBA color

    * :doc:`StringParam<PythonReference/NatronEngine/StringParam>` to store a 1-dimensional string

    * :doc:`FileParam<PythonReference/NatronEngine/FileParam>` to specify an input-file

    * :doc:`OutputFileParam<PythonReference/NatronEngine/OutputFileParam>` to specify an output-file param

    * :doc:`PathParam<PythonReference/NatronEngine/PathParam>` to specify a path to a single or multiple directories

    * :doc:`ParametricParam<PythonReference/NatronEngine/ParametricParam>` to store N-dimensional parametric curves

    * :doc:`GroupParam<PythonReference/NatronEngine/GroupParam>` to graphically gather parameters under a group

    * :doc:`PageParam<PythonReference/NatronEngine/PageParam>` to store parameters into a page

    * SeparatorParam to draw a horizontal separator line between parameters


Retrieving a parameter's value:
--------------------------------


Since each underlying type is different for parameters, each sub-class has its own version
of the functions.

To get the value of the parameter at the timeline's current time, call the :func:`get()<NatronEngine.DoubleParam.get>` or
:func:`getValue()<NatronEngine.DoubleParam.getValue>` function.

If the parameter is animated and you want to retrieve its value at a specific time on the timeline,
you would use the :func:`get(frame)<NatronEngine.DoubleParam.get>` or :func:`getValueAtTime(frame,dimension)<NatronEngine.DoubleParam.getValueAtTime>` function.

Note that when animated and the given *frame* time is not a time at which a keyframe exists,
Natron will interpolate the value of the parameter between surrounding keyframes with the
interpolation filter selected (by default it is *smooth*).


Modifying a parameter's value:
------------------------------


You would set the parameter value by calling the :func:`set(value)<NatronEngine.DoubleParam.set>` or :func:`setValue(value)<NatronEngine.DoubleParam.setValue>` function.
If the parameter is animated (= has 1 or more keyframe) then calling this function would
create (or modify) a keyframe at the timeline's current time.

To add a new keyframe the :func:`set(value,frame)<NatronEngine.DoubleParam.set>` or :func:`setValueAtTime(value,frame,dimension)<NatronEngine.DoubleParam.setValueAtTime>` function can be used.

To remove a keyframe you can use the :func:`deleteValueAtTime(frame,dimension)<NatronEngine.AnimatedParam.deleteValueAtTime>` function.
If you want to remove all the animation on the parameter at a given *dimension*, use the
:func:`removeAnimation(dimension)<NatronEngine.AnimatedParam.removeAnimation>` function.

.. warning::

    Note that the dimension is a 0-based index referring to the dimension on which to operate.
    For instance a :doc:`Double2DParam<PythonReference/NatronEngine/Double2DParam>` has 2 dimensions *x* and *y*.
    To set a value on **x** you would use *dimension = 0*, to set a value on **y** you would use *dimension = 1*.


Controlling other properties of parameters:
-------------------------------------------

See the documentation for the :doc:`Param<PythonReference/NatronEngine/Param>` class for a detailed
explanation of other properties and how they affect the parameter.

Creating new parameters:
------------------------

In Natron, the user has the possibility to add new parameters, called *User parameters*.
They are pretty much the same than the parameters defined by the underlying OpenFX plug-in itself.

In the Python API, to create a new *user parameter*, you would need to call one of the
``createXParam(name,label,...)`` functions, such as
:func:`createDoubleParam(name,label)<NatronEngine.UserParamHolder.createDoubleParam>`, that the
:doc:`PythonReference/NatronEngine/Effect` class inherits from :doc:`PythonReference/NatronEngine/UserParamHolder`.

These parameters can have their default values and properties changed as explained in the
documentation page of the :doc:`PythonReference/NatronEngine/Param` class.

To remove a user created parameter you would need to call the :func:`removeParam(param)<NatronEngine.UserParamHolder.removeParam>` function
of the :doc:`PythonReference/NatronEngine/Effect` class.

.. warning::

    Only **user parameters** can be removed. Removing parameters defined by the OpenFX plug-in
    will not work.
