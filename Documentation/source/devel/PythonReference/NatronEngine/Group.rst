.. currentmodule:: NatronEngine
.. _Group:

Group
*****


**Inherited by:** :doc:`Effect`, :doc:`App`, :doc:`../NatronGui/GuiApp`

Synopsis
--------

Base class for :doc:`Effect` and :doc:`App`.
See :ref:`detailed<group.details>` description below.

Functions
^^^^^^^^^

- def :meth:`getChildren<NatronEngine.Group.getChildren>` ()
- def :meth:`getNode<NatronEngine.Group.getNode>` (fullyQualifiedName)
- def :meth:`setViewerWithoutGui<NatronEngine.Group.setViewerWithoutGui>` (name, inputs[, x, y])

.. _group.details:

Detailed Description
--------------------

 This is an abstract class, it is derived by 2 different classes:

    * :doc:`App` which represents an instance of Natron, or more specifically the current project.
    * :doc:`Effect` which represents a node in the node graph.

The :func:`getNode(fullyQualifiedName)<NatronEngine.Group.getNode>` can be used to retrieve
a node in the project, although all nodes already have an :ref:`auto-declared<autoVar>` variable by Natron.



Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^


.. method:: Group.getChildren()


    :rtype: :class:`sequence`

Returns a sequence with all nodes in the group. Note that this function is not recursive
and you'd have to call **getChildren()** on all sub-groups to retrieve their children, etc...




.. method:: Group.getNode(fullyQualifiedName)


    :param fullySpecifiedName: :class:`str`
    :rtype: :class:`Effect<NatronEngine.Effect>`


Retrieves a node in the group with its *fully qualified name*.
The fully qualified name of a node is the *script-name* of the node prefixed by all the
group hierarchy into which it is, e.g.::

    Blur1 # the node is a top level node


    Group1.Group2.Blur1 # the node is inside Group2 which is inside Group1

Basically you should never call this function because Natron already pre-declares a variable
for each node upon its creation.
If you were to create a new node named "Blur1" , you could the access it in the Script Editor the following way::

    app1.Blur1



.. method:: Group.setViewerWithoutGui(name, inputs[, x, y])


    :param name: :class:`str`
    :param inputs: :class:`dict`
    :param x: :class:`float`
    :param y: :class:`float`
    :rtype: :class:`bool`

Without a GUI (NatronRenderer, ``Natron -b``), there are no Viewer nodes:
:meth:`App.createNode()<NatronEngine.App.createNode>` of a Viewer returns *None*, and the group
keeps the Viewer, which a save of the project writes, as those of a *.ntp* file. The Viewer is named
by the ``CreateNodeArgsPropNodeInitialName`` property of the creation (or *Viewer1*, *Viewer2*... by
default); if another node or kept Viewer of the group has that name, it gets another one, as a node
does (see :meth:`App.createNode()<NatronEngine.App.createNode>`), and a warning names it.

This function sets the inputs of the kept Viewer named *name*, and its position if *x* and *y* are
given. *inputs* is a dictionary of the script-names of nodes of this group, by input index (from 0
to 9), e.g. ``{0: "Blur1"}``; it replaces the inputs that the Viewer had. The Viewer then follows
its input nodes, as a connected Viewer does: when one is renamed, the Viewer saved with the project
uses the new name, and when one is deleted, that input is no longer saved. The names are looked up
when the function is called, so set the inputs after creating their nodes: a name that is not a node
of the group, or an empty one, is ignored, as with a GUI, where a Viewer can't be connected to a node
that doesn't exist.

Returns *False* if the group keeps no Viewer of that name, as with a GUI, where the Viewers are
nodes. Raises *ValueError* if an input index is not from 0 to 9.

A project saved as Python (see :ref:`pythonProjects`) creates its Viewers this way, then sets their
positions and inputs on the Viewer node, or with this function when the Viewer is *None*::

    groupViewer1 = app.createNode("fr.inria.built-in.Viewer", 1, group, {"CreateNodeArgsPropNodeInitialName": NatronEngine.StringNodeCreationProperty("Viewer1")})
    ...
    if groupViewer1 is not None:
        groupViewer1.setPosition(100, 450)
        groupViewer1.connectInput(0, groupBlur1)
    else:
        group.setViewerWithoutGui("Viewer1", {0: "Blur1"}, 100, 450)

A script that creates a Viewer without naming it, and sets its position and inputs only when the
Viewer is not *None* (as the Python projects of the 2.6 development builds before this function
did), gets a kept Viewer named *Viewer1*, *Viewer2*..., without inputs or position.

.. versionadded:: 2.6




