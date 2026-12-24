.. _autovar:

Python Auto-declared variables
==============================

A lot of Python variables are pre-declared by Natron upon the creation of specific objects.
This applies currently to the following objects:

    *    :doc:`PythonReference/NatronEngine/Effect`
    *    :doc:`PythonReference/NatronEngine/Param`
    *    :doc:`PythonReference/NatronEngine/Layer`
    *    :doc:`PythonReference/NatronEngine/BezierCurve`
    *    :doc:`PythonReference/NatronEngine/App`
    *    :doc:`PythonReference/NatronEngine/Track`
    *    :doc:`PythonReference/NatronEngine/PyCoreApplication`
    *    :doc:`PythonReference/NatronGui/PyTabWidget`
    *    :doc:`PythonReference/NatronGui/PyViewer`
    *    :doc:`PythonReference/NatronGui/PyPanel`

The idea is that it is simpler to access a simple variable like this::

    node = app1.Blur1

rather than call a bunch of functions such as::

    node = app1.getNode("app1.Blur1")

To achieve this, auto-declared objects must be named with a correct syntax in
a python script.
For instance, the following variable would not work in Python::

    >>> my variable = 2
    File "<stdin>", line 1
    my variable = 2
              ^
    SyntaxError: invalid syntax

But the following would work::

    >>> myVariable = 2

To overcome this issue, all auto-declared variables in Natron have 2 names:

    1. A script-name: The name that will be used to auto-declare the variable to Python.
    This name cannot be changed and is set once by Natron the first time the object is
    created. This name contains only alpha-numeric characters and does not start
    with a digit.

    2. A label: The label is what is displayed on the graphical user interface. For example
    the node label is visible in the node graph. This label can contain any character
    without any restriction.

Basically there can only ever be one instance of an object with a *script-name* (so it is
identified uniquely) but several instances of this object could have the same *label*.

Generally when calling a function which takes an object name in parameter, you pass it always
the script-name of the object.
See for example :func:`getParam(name)<NatronEngine.Effect.getParam>`.

.. _nodeScriptName:

Knowing the script-name of a node:
----------------------------------

The script-name of a node is visible in the graphical-user interface in the tool-tip of
the widget to edit the *label* of the node:

.. figure:: nodeScriptName.png
    :width: 200px
    :align: center


For children nodes (like tracks) you can access their script-name from the table of the Tracker
node:

.. figure:: trackScriptName.png
    :width: 300px
    :align: center

In command-line mode or via the *Script Editor*, you can also get the script-name of the node
with the :func:`getScriptName()<NatronEngine.Effect.getScriptName>` function of the :doc:`PythonReference/NatronEngine/Effect` class.


.. _paramScriptName:

Knowing the script-name of a parameter:
---------------------------------------

In the settings panel of a node, the script-name of a parameter is visible in *bold* in the
tooltip displayed when hovering a parameter with the mouse:

.. figure:: paramScriptName.png
    :width: 200px
    :align: center

In command-line mode or via the *Script Editor* you can also get the script-name of the parameter
with the :func:`getScriptName()<NatronEngine.Param.getScriptName>` function of the :doc:`PythonReference/NatronEngine/Param` class.

An OpenFX plug-in may give a parameter a script name that differs from the name of the parameter
(the ``kOfxParamPropScriptName`` property, "the name of a parameter in [host] scripts"). Natron then
uses that script name in Python: it is the attribute of the node, the name that
:func:`getParam()<NatronEngine.Effect.getParam>` finds and that
:func:`getScriptName()<NatronEngine.Param.getScriptName>` returns, and it is shown in the tooltip.
The name of the parameter still works everywhere (attribute, ``getParam()`` and expressions), and
projects save the parameter under its name; so do the expressions that Natron writes for links and
the scripts of exported PyPlugs, which keep working if the plug-in changes its script name.
Creating a user parameter with that script name returns the plug-in's parameter. If the script name
is not a valid Python identifier (a Python keyword included), is the name or the script name of
another parameter (such as a user parameter of an older project), or is an attribute of
:doc:`PythonReference/NatronEngine/Effect` (such as ``getParam``), Natron uses the name of the
parameter and writes a warning to the error log.


.. _rotoScriptName:

Knowing the script-name of an item of a Roto node:
--------------------------------------------------

In the settings panel of a roto node, the script-name of an item is visible
in the tooltip when hovering the mouse on the label of the item

.. figure:: rotoScriptName.png
    :width: 300px
    :align: center

In command-line mode or via the *Script Editor* you can also get the script-name of an item
with the :func:`getScriptName()<NatronEngine.ItemBase.getScriptName>` function of the :doc:`PythonReference/NatronEngine/ItemBase` class.

.. _trackerScriptName:

Knowing the script-name of a track in a Tracker node:
-----------------------------------------------------

In the settings panel of a tracker node, the script-name of an item is visible
in the tooltip when hovering the mouse on the label column.

.. figure:: trackerScriptName.png
    :width: 300px
    :align: center

In command-line mode or via the *Script Editor* you can also get the script-name of an item
with the :func:`getScriptName()<NatronEngine.Track.getScriptName>` function of the :doc:`PythonReference/NatronEngine/Track` class.

The script-name of a user parameter, of an item of a Roto node, of a track or of a Python panel
may be a Python keyword, such as ``if`` or ``None``. Its attribute exists, but
``app1.Tracker1.tracker.if`` is not valid Python: read it with ``getattr()``, as in
``getattr(app1.Tracker1.tracker, "if")``, or ``getattr(app1.pane1, "if")`` for a Python panel in the
pane ``pane1``, or with the function that finds it by name, as in
``app1.Tracker1.tracker.getTrackByName("if")`` or ``app1.getUserPanel("if")``.



Knowing the script-name of a tab-widget:
----------------------------------------

The script-name of a pane can be seen on the graphical user interface by hovering
the mouse over the "Manage layout" button (in the top left hand corner of a pane).

.. figure:: paneScriptName.png
    :width: 300px
    :align: center



Knowing the script-name of a viewer:
-------------------------------------

The script-name of a viewer is the :ref:`script-name<nodeScriptName>` of the node associated to it, e.g.::

    app1.pane1.Viewer1


Knowing the script-name of a PyPanel:
-------------------------------------

The script-name of a :ref:`PyPanel<pypanel>` can be retrieved with the :func:`getPanelScriptName()<NatronGui.PyPanel.getPanelScriptName>`
function of the class.
