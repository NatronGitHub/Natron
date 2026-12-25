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
- def :meth:`getValueID<NatronEngine.ChoiceParam.getValueID>` ([dimension=0])
- def :meth:`getValueIDAtTime<NatronEngine.ChoiceParam.getValueIDAtTime>` (time[, dimension=0])
- def :meth:`restoreDefaultValue<NatronEngine.ChoiceParam.restoreDefaultValue>` ([dimension=0])
- def :meth:`set<NatronEngine.ChoiceParam.set>` (x)
- def :meth:`set<NatronEngine.ChoiceParam.set>` (x, frame)
- def :meth:`set<NatronEngine.ChoiceParam.set>` (label[, dimension=0])
- def :meth:`setDefaultValue<NatronEngine.ChoiceParam.setDefaultValue>` (value[, dimension=0])
- def :meth:`setDefaultValue<NatronEngine.ChoiceParam.setDefaultValue>` (label)
- def :meth:`setOptions<NatronEngine.ChoiceParam.setOptions>` (options)
- def :meth:`setValue<NatronEngine.ChoiceParam.setValue>` (value[, dimension=0])
- def :meth:`setValue<NatronEngine.ChoiceParam.setValue>` (option)
- def :meth:`setValueAtTime<NatronEngine.ChoiceParam.setValueAtTime>` (value, time[, dimension=0])
- def :meth:`setValueAtTime<NatronEngine.ChoiceParam.setValueAtTime>` (option, time[, dimension=0])

.. _choice.details:

Detailed Description
--------------------

A choice is represented as a drop-down (combobox) in the user interface:

.. figure:: choiceParam.png

You can add options to the menu using the :func:`addOption(option, help)<NatronEngine.ChoiceParam.addOption>` function.
You can also set them all at once using the :func:`setOptions(options)<NatronEngine.ChoiceParam.setOptions>` function.

The value held internally is a 0-based index corresponding to an entry of the menu.
the choice parameter behaves much like an :doc:`IntParam`.

Each option also has a string that identifies it, its ID, which :func:`getOption(index)<NatronEngine.ChoiceParam.getOption>`
returns, and which a project saves with the value and with each keyframe. When the project is loaded, and when the
options change, the value and each keyframe get the option of their ID, wherever it is in the menu now. An ID that is
not an option gets it when it appears, e.g. a layer of an input that is connected later; meanwhile the value or the
keyframe keeps its index, or gets the default if its index is not an option. The menus of OpenFX plug-ins whose
options have IDs and don't change do the same when the plug-in removed the option, with a warning when the index is
not an option; the :ref:`StrChoice parameters<choice.strchoice>` give the default to the value and to each keyframe
whose option the plug-in removed, with a warning. A keyframe gets its option back if the plug-in adds it; the value of
a StrChoice parameter forgets the removed option. The menus of
OpenFX plug-ins whose options have no IDs keep the saved index of the value and of each keyframe, whatever the text
of its option now. :func:`getValueID()<NatronEngine.ChoiceParam.getValueID>` returns the ID of the value.

.. _choice.strchoice:

The StrChoice parameters of OpenFX plug-ins (OFX 1.5) have an option ID as their value: a new version of the plug-in
may reorder its options, so the index of an option may change. Use the forms that take and return the option ID:
:func:`getValueID()<NatronEngine.ChoiceParam.getValueID>`,
:func:`getValueIDAtTime(time)<NatronEngine.ChoiceParam.getValueIDAtTime>`,
:func:`setValue(option)<NatronEngine.ChoiceParam.setValue>` and
:func:`setValueAtTime(option, time)<NatronEngine.ChoiceParam.setValueAtTime>`. The functions that return the index
(:func:`get()<NatronEngine.ChoiceParam.get>`, :func:`getValue()<NatronEngine.ChoiceParam.getValue>` and
:func:`getValueAtTime()<NatronEngine.ChoiceParam.getValueAtTime>`) still work, but are deprecated for StrChoice
parameters: they issue a :class:`FutureWarning`, which Python shows once for each line that calls them, in the main
script (the Script Editor, or a script run by NatronRenderer) as in other modules (PyPlugs, callbacks). An expression
that reads a StrChoice parameter gets the index, without a warning.
A StrChoice parameter animates if its plug-in lets it, with steps from one keyframe to the next.

.. _choice.views:

The view parameters of OpenFX plug-ins (the view chooser and view pair parameters of the Nuke OpenFX extension)
are choice parameters whose options are the views of the project, and whose value is the index of a view.
A view chooser has one dimension, a view pair two, one menu each: pass the *dimension* to the functions that take
one. The options follow the views of the project (Project Settings, Views): a chosen view keeps its index when it is
renamed (renamed and moved in one change, it takes the place of its new name), and gets its new index when other
views are added, removed or reordered; a chosen view that is removed is
replaced by the main view (the first one). The keyframes of an animated dimension follow their views in the same
way, and undoing the change of the views gives them their views back. A dimension driven by an expression or linked
to another parameter keeps its indices when the views change: an expression computes an index, not a view.
:func:`getValue()<NatronEngine.ChoiceParam.getValue>` returns the saved index, also when it is not a view of the
project (e.g. a default of 1 in a single-view project): the plug-in reads it, and the menu shows it, as the main
view, and it is a view again when the project has that many views.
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

.. deprecated:: 2.6
   For StrChoice parameters: use :func:`getValueIDAtTime(frame)<NatronEngine.ChoiceParam.getValueIDAtTime>` (see
   :ref:`StrChoice parameters<choice.strchoice>`).




.. method:: ChoiceParam.get()
    :noindex:


    :rtype: :class:`int`

Get the value of the parameter at the current timeline's time.

.. deprecated:: 2.6
   For StrChoice parameters: use :func:`getValueID()<NatronEngine.ChoiceParam.getValueID>` (see
   :ref:`StrChoice parameters<choice.strchoice>`).




.. method:: ChoiceParam.getDefaultValue([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`int`

Get the default value for this parameter, in the given *dimension* (see :ref:`view parameters<choice.views>`).

.. versionchanged:: 2.6
   The *dimension* argument.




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

.. deprecated:: 2.6
   For StrChoice parameters: use :func:`getValueID()<NatronEngine.ChoiceParam.getValueID>` (see
   :ref:`StrChoice parameters<choice.strchoice>`).

.. versionchanged:: 2.6
   The *dimension* argument.




.. method:: ChoiceParam.getValueAtTime(time[, dimension=0])


    :param time: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`int`

Same as :func:`get(frame)<NatronEngine.ChoiceParam.get>`, in the given *dimension* (see :ref:`view parameters<choice.views>`).

.. deprecated:: 2.6
   For StrChoice parameters: use :func:`getValueIDAtTime(time)<NatronEngine.ChoiceParam.getValueIDAtTime>` (see
   :ref:`StrChoice parameters<choice.strchoice>`).

.. versionchanged:: 2.6
   The *dimension* argument.



.. method:: ChoiceParam.getValueID([dimension=0])


    :param dimension: :class:`int`
    :rtype: :class:`str`

Returns the ID of the option of the value (:func:`getOption()<NatronEngine.ChoiceParam.getOption>` of
:func:`getValue()<NatronEngine.ChoiceParam.getValue>`), in the given *dimension*, or an empty string if the value is
not an option. For a StrChoice parameter, this is its value (see :ref:`StrChoice parameters<choice.strchoice>`).

.. versionadded:: 2.6



.. method:: ChoiceParam.getValueIDAtTime(time[, dimension=0])


    :param time: :class:`float`
    :param dimension: :class:`int`
    :rtype: :class:`str`

Same as :func:`getValueID()<NatronEngine.ChoiceParam.getValueID>`, at the given *time*.

.. versionadded:: 2.6




.. method:: ChoiceParam.restoreDefaultValue([dimension=0])


    :param dimension: :class:`int`

Removes all animation and expression set on this parameter, in the given *dimension*, and set the value
to be the default value.

.. versionchanged:: 2.6
   The *dimension* argument.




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
(:func:`getOption()<NatronEngine.ChoiceParam.getOption>`), *label* must be one of these strings, exactly, or differ by
letter case only from exactly one of them: this is how a Python project file restores the value. A label or a string
that is not an option leaves the value unchanged, except while a PyPlug or a Python project file creates its nodes: the
label of only one option then selects that option, as Natron 2.2 and older wrote it, before an option string that
differs from it by letter case only.
:func:`setValue(option)<NatronEngine.ChoiceParam.setValue>` also takes the label of an option.

For the :ref:`view parameters<choice.views>`, *label* is the name of a view, and *dimension* chooses the menu (1
for the second menu of a view pair).

.. versionchanged:: 2.6
   An option that doesn't exist yet is kept while a PyPlug or a Python project creates its nodes.
   StrChoice parameters match their option strings exactly, else by letter case if only one option string matches.
   The *dimension* argument.


.. method:: ChoiceParam.setDefaultValue(value[, dimension=0])


    :param value: :class:`int`
    :param dimension: :class:`int`


Set the default *value* for this parameter, in the given *dimension* (see :ref:`view parameters<choice.views>`).

.. versionchanged:: 2.6
   The *dimension* argument.

.. method:: ChoiceParam.setDefaultValue(label)
    :noindex:


    :param label: :class:`str`


Set the default value from the *label* for this parameter. The *label* must match an existing option.
Strings will be compared without case sensitivity. If not found, the default is unchanged and a warning is
shown in the Script Editor.
For StrChoice parameters, *label* must be an option string, as :func:`set(label)<NatronEngine.ChoiceParam.set>` matches it.



.. method:: ChoiceParam.setOptions(options)


    :param options: :class:`sequence`

Clears all existing entries in the menu and add all entries contained in *options*
to the menu. *options* is a sequence of ``(option, help)`` pairs of strings; each pair
may be a tuple, a list or any other sequence of 2 items, but not a string. A string,
or a pair of another length or type, raises :class:`TypeError`.



.. method:: ChoiceParam.setValue(value[, dimension=0])


    :param value: :class:`int`
    :param dimension: :class:`int`

Same as :func:`set<NatronEngine.ChoiceParam.set>`, in the given *dimension* (see :ref:`view parameters<choice.views>`).

.. versionchanged:: 2.6
   The *dimension* argument.



.. method:: ChoiceParam.setValue(option)
    :noindex:


    :param option: :class:`str`

Set the value to the given *option*. For a StrChoice parameter, *option* is an option ID (exactly, or else the only
one that differs from it by letter case only), or else the label of only one option, exactly, case included: the
recommended way to set a StrChoice parameter (see :ref:`StrChoice parameters<choice.strchoice>`). An option that the
parameter doesn't have, or a label that several options have, leaves the value unchanged, with a warning. For other
choice parameters, the same as :func:`set(label)<NatronEngine.ChoiceParam.set>`.

.. versionchanged:: 2.6
   StrChoice parameters take an option ID or a label.




.. method:: ChoiceParam.setValueAtTime(value, time[, dimension=0])


    :param value: :class:`int`
    :param time: :class:`int`
    :param dimension: :class:`int`

Same as :func:`set(x, frame)<NatronEngine.ChoiceParam.set>`, in the given *dimension*.

.. versionchanged:: 2.6
   The *dimension* argument.



.. method:: ChoiceParam.setValueAtTime(option, time[, dimension=0])
    :noindex:


    :param option: :class:`str`
    :param time: :class:`float`
    :param dimension: :class:`int`

Set a new keyframe with the given *option* at the given *time*, in the given *dimension*. The *option* is an option ID
or a label, as :func:`setValue(option)<NatronEngine.ChoiceParam.setValue>` takes it (for a StrChoice parameter, see
:ref:`StrChoice parameters<choice.strchoice>`, else as :func:`set(label)<NatronEngine.ChoiceParam.set>` compares it);
an option that the parameter doesn't have, or, for a StrChoice parameter, a label that several options have, sets no
keyframe, with a warning. While a PyPlug or a Python project file creates its nodes, an option that a
StrChoice parameter, or the menu of an OpenFX plug-in whose options have IDs and don't change, doesn't have gives a
keyframe on the default, with a warning, which gets the option if the plug-in adds it, as in an *.ntp* project whose
saved index is not an option (a script gives no index). A
Python project or a PyPlug that Natron 2.6 writes sets the keyframes of these parameters by option ID, with this
function: it needs Natron 2.6 or later. It writes a keyframe of a menu whose options have IDs and don't change, whose
option the menu doesn't have, by its index, as Natron 2.5 writes the keyframes of every menu.

.. versionadded:: 2.6
