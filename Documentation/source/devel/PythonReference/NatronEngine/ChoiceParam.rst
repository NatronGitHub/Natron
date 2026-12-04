.. currentmodule:: NatronEngine
.. _ChoiceParam:

ChoiceParam
***********

**Inherits** : :doc:`AnimatedParam`

Synopsis
--------

A choice parameter holds an integer value which corresponds to a choice.
See :ref:`detailed description<choice.details>` below.

Functions
^^^^^^^^^

- def :meth:`addOption<NatronEngine.ChoiceParam.addOption>` (option, help)
- def :meth:`get<NatronEngine.ChoiceParam.get>` ()
- def :meth:`get<NatronEngine.ChoiceParam.get>` (frame)
- def :meth:`getDefaultValue<NatronEngine.ChoiceParam.getDefaultValue>` ([dimension=0])
- def :meth:`getOption<NatronEngine.ChoiceParam.getOption>` (index)
- def :meth:`getNumOptions<NatronEngine.ChoiceParam.getNumOptions>` ()
- def :meth:`getOptions<NatronEngine.ChoiceParam.getOptions>` ()
- def :meth:`getValue<NatronEngine.ChoiceParam.getValue>` ([dimension=0])
- def :meth:`getValueAtTime<NatronEngine.ChoiceParam.getValueAtTime>` (time[, dimension=0])
- def :meth:`restoreDefaultValue<NatronEngine.ChoiceParam.restoreDefaultValue>` ([dimension=0])
- def :meth:`set<NatronEngine.ChoiceParam.set>` (x)
- def :meth:`set<NatronEngine.ChoiceParam.set>` (x, frame)
- def :meth:`set<NatronEngine.ChoiceParam.set>` (label[, dimension=0])
- def :meth:`setDefaultValue<NatronEngine.ChoiceParam.setDefaultValue>` (value[, dimension=0])
- def :meth:`setDefaultValue<NatronEngine.ChoiceParam.setDefaultValue>` (label)
- def :meth:`setOptions<NatronEngine.ChoiceParam.setOptions>` (options)
- def :meth:`setValue<NatronEngine.ChoiceParam.setValue>` (value[, dimension=0])
- def :meth:`setValueAtTime<NatronEngine.ChoiceParam.setValueAtTime>` (value, time[, dimension=0])

.. _choice.details:

Detailed Description
--------------------

A choice is represented as a drop-down (combobox) in the user interface:

.. figure:: choiceParam.png

You can add options to the menu using the :func:`addOption(option, help)<NatronEngine.ChoiceParam.addOption>` function.
You can also set them all at once using the :func:`setOptions(options)<NatronEngine.ChoiceParam.setOptions>` function.

The value held internally is a 0-based index corresponding to an entry of the menu.
the choice parameter behaves much like an :doc:`IntParam`.

.. _choice.views:

The view parameters of OpenFX plug-ins (the view chooser and view pair parameters of the Nuke OpenFX extension)
are choice parameters whose options are the views of the project, and whose value is the index of a view.
A view chooser has one dimension, a view pair two, one menu each: pass the *dimension* to the functions that take
one. The options follow the views of the project (Project Settings, Views): a chosen view keeps its index when it is
renamed, and gets its new index when other views are added, removed or reordered; a chosen view that is removed is
replaced by the main view (the first one). A dimension that is animated, driven by an expression or linked to another
parameter keeps its indices when the views change. :func:`getValue()<NatronEngine.ChoiceParam.getValue>` returns the
saved index, also when it is not a view of the project (e.g. a default of 1 in a single-view project): the plug-in
reads it, and the menu shows it, as the main view, and it is a view again when the project has that many views.
A project saves the name and the index of the chosen view in each dimension, and loads them back as it loads an
ordinary menu: the view of that name, wherever it is in the project's views, and the saved index if the project has
no view of that name. This also applies when a node is pasted into a project with other views, and to a view
parameter exposed on a group or a PyPlug. A project saved before the names were saved gets the saved index, with one
exception: in an *.ntp* project, a view parameter exposed on a group finds the views that it was saved with by name.

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^


.. method:: ChoiceParam.addOption(option, help)


    :param option: :class:`str`
    :param help: :class:`str`

Adds a new *option* to the menu. If *help* is not empty, it will be displayed when the user
hovers the entry with the mouse.



.. method:: ChoiceParam.get(frame)


    :param frame: :class:`float`
    :rtype: :class:`int`

Get the value of the parameter at the given *frame*.




.. method:: ChoiceParam.get()
    :noindex:


    :rtype: :class:`int`

Get the value of the parameter at the current timeline's time.




.. method:: ChoiceParam.getDefaultValue([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`int`

Get the default value for this parameter, in the given *dimension* (see :ref:`view parameters<choice.views>`).




.. method:: ChoiceParam.getOption(index)


    :param index: :class:`int`
    :rtype: :class:`str`

Get the menu entry at the given *index*.



.. method:: ChoiceParam.getNumOptions()

    :rtype: :class:`int`

Returns the number of menu entries.

.. method:: ChoiceParam.getOptions()

    :rtype: :class:`sequence`

Returns a sequence of string with all menu entries from top to bottom.

.. method:: ChoiceParam.getValue([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`int`

Same as :func:`get()<NatronEngine.ChoiceParam.get>`, in the given *dimension* (see :ref:`view parameters<choice.views>`).




.. method:: ChoiceParam.getValueAtTime(time[, dimension=0])


    :param time: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`int`

Same as :func:`get(frame)<NatronEngine.ChoiceParam.get>`, in the given *dimension* (see :ref:`view parameters<choice.views>`).




.. method:: ChoiceParam.restoreDefaultValue([dimension=0])


    :param dimension: :class:`int`

Removes all animation and expression set on this parameter, in the given *dimension*, and set the value
to be the default value.




.. method:: ChoiceParam.set(x)


    :param x: :class:`int`

Set the value of this parameter to be *x*. If this parameter is animated (see :func:`getIsAnimated(dimension)<NatronEngine.AnimatedParam.getIsAnimated>`
then this function will automatically add a keyframe at the timeline's current time.




.. method:: ChoiceParam.set(x, frame)
    :noindex:


    :param x: :class:`int`
    :param frame: :class:`float`

Set a new keyframe on the parameter with the value *x* at the given *frame*.



.. method:: ChoiceParam.set(label[, dimension=0])
    :noindex:


    :param label: :class:`str`
    :param dimension: :class:`int`

Set the value of this parameter given a *label*. The *label* must match an existing option.
Strings will be compared without case sensitivity. If not found, nothing happens, except while a
PyPlug or a Python project file creates its nodes: the option is then selected when it appears, e.g.
a layer of an input that is connected later, as when an *.ntp* project is loaded.

For the StrChoice parameters of OpenFX plug-ins (OFX 1.5), whose options are identified by a string
(:func:`getOption()<NatronEngine.ChoiceParam.getOption>`), *label* must be that string exactly,
case included; a label or a string that is not an option leaves the value unchanged.

For the :ref:`view parameters<choice.views>`, *label* is the name of a view, and *dimension* chooses the menu (1
for the second menu of a view pair).

.. versionchanged:: 2.6
   An option that doesn't exist yet is kept while a PyPlug or a Python project creates its nodes.
   StrChoice parameters match their option strings exactly.
   The *dimension* argument.


.. method:: ChoiceParam.setDefaultValue(value[, dimension=0])


    :param value: :class:`int`
    :param dimension: :class:`int`


Set the default *value* for this parameter, in the given *dimension* (see :ref:`view parameters<choice.views>`).

.. method:: ChoiceParam.setDefaultValue(label)
    :noindex:


    :param label: :class:`str`


Set the default value from the *label* for this parameter. The *label* must match an existing option.
Strings will be compared without case sensitivity. If not found, the default is unchanged and a warning is
shown in the Script Editor.
For StrChoice parameters, *label* must be an option string exactly (see :func:`set(label)<NatronEngine.ChoiceParam.set>`).



.. method:: ChoiceParam.setOptions(options)


    :param options: class::`sequence`

Clears all existing entries in the menu and add all entries contained in *options*
to the menu. *options* is a sequence of ``(option, help)`` pairs of strings; each pair
may be a tuple, a list or any other sequence of 2 items, but not a string. A string,
or a pair of another length or type, raises :class:`TypeError`.



.. method:: ChoiceParam.setValue(value[, dimension=0])


    :param value: :class:`int`
    :param dimension: :class:`int`

Same as :func:`set<NatronEngine.ChoiceParam.setValue>`, in the given *dimension* (see :ref:`view parameters<choice.views>`).




.. method:: ChoiceParam.setValueAtTime(value, time[, dimension=0])


    :param value: :class:`int`
    :param time: :class:`int`
    :param dimension: :class:`int`

Same as :func:`set(time)<NatronEngine.ChoiceParam.set`





