.. _creatingNode:

Creating and controlling nodes
===============================


Creating a new node:
--------------------

To create a :doc:`node<PythonReference/NatronEngine/Effect>` in Natron, you would do so
using the :doc:`app instance<PythonReference/NatronEngine/App>` via the function
:func:`createNode(pluginId,majorVersion,group)<NatronEngine.App.createNode>` like this::

    app1.createNode("fr.inria.built-in.Read")

In this line we specify that we want the first opened project to create a node instantiating
the plug-in *Read*.
Note that if we were in background mode we could just write the following which would be equivalent::

    app.createNode("fr.inria.built-in.Read")

Since in command-line there is only a single project opened, Natron does the following assignment::

    app = app1

If we were to create the node into a specific group, we would do so like this::

    group = app.createNode("fr.inria.built-in.Group")

    reader = app.createNode("fr.inria.built-in.Read", -1, group)

Note that when passed the number -1, it specifies that we want to load the highest version
of the plug-in found. This version parameter can be useful to load for example a specific
version of a plug-in.

The *pluginID* passed to this function is a **unique** ID for each plug-in. If 2 plug-ins
were to have the same ID, then Natron will create separate entries for each version.

Readers and writers are wrapped: the ID of a bundled reader or writer, such as
``fr.inria.openfx.ReadOIIO`` or ``fr.inria.openfx.WriteOIIO``, creates a built-in *Read* or
*Write* node (``Read1``, ``Write1``) that uses that plug-in as its decoder or encoder, so its
:func:`getPluginID()<NatronEngine.Effect.getPluginID>` returns ``fr.inria.built-in.Read`` or
``fr.inria.built-in.Write``. :func:`createReader(filename)<NatronEngine.App.createReader>` and
:func:`createWriter(filename)<NatronEngine.App.createWriter>` create these nodes with their file,
and pick the decoder or encoder from its extension.

You can query all plug-ins available in Natron this way::

    allPlugins = NatronEngine.natron.getPluginIDs()

You can also filter out plug-ins that contain only a given *filter* name::

    # Returns only plugin IDs containing ".inria" in it

    filteredPlugins = NatronEngine.natron.getPluginIDs(".inria.")

In the user interface, the plug-in ID can be found when pressing the **?** button located in the
top right-hand corner of the settings panel:

.. figure:: helpButton.png
    :width: 300px
    :align: center

.. figure:: pluginID.png
    :width: 400px
    :align: center

Connecting a node to other nodes:
-----------------------------------

To connect a node to the input of another node you can use the :func:`connectInput(inputNumber,input)<NatronEngine.Effect.connectInput>` function.

The *inputNumber* is a 0-based index specifying the input on which the function should connect the given *input* :doc:`Effect<PythonReference/NatronEngine/Effect>`.

You can query the input name at a specific index with the following function::

    print(node.getInputLabel(i))

Here is a small example where we would create 3 nodes and connect them together::

    # Create a write node
    writer = app.createNode("fr.inria.built-in.Write")

    # Create a blur
    blur = app.createNode("net.sf.cimg.CImgBlur")

    # Create a read node
    reader = app.createNode("fr.inria.built-in.Read")

    # Connect the write node to the blur
    writer.connectInput(0,blur)

    # Connect the blur to the read node
    blur.connectInput(0,reader)

Note that the following script would do the same since nodes are :ref:`auto-declared variables<autoVar>`
::

    node = app.createNode("fr.inria.built-in.Write")
    print(node.getScriptName()) # prints Write1

    # The write node is now available via its script name app.Write1

    node = app.createNode("net.sf.cimg.CImgBlur")
    print(node.getScriptName()) # prints Blur1

    # The blur node is now available via its script name app.Blur1

    node = app.createNode("fr.inria.built-in.Read")
    print(node.getScriptName()) # prints Read1

    # The read node is now available via its script name app.Read1

    app.Write1.connectInput(0,app.Blur1)
    app.Blur1.connectInput(0,app.Read1)


Note that not all connections are possible, and sometimes it may fail for some reasons explained
in the documentation of the :func:`connectInput(inputNumber,input)<NatronEngine.Effect.connectInput>` function.

You should then check for errors this way::

    app.Write1.disconnectInput(0)  # connected by the examples above
    if not app.Write1.connectInput(0,app.Blur1):
        raise RuntimeError("Cannot connect Blur1 to Write1")

You can check beforehand whether a subsequent *connectInput* call would succeed or not
by calling the :func:`canConnectInput(inputNumber,input)<NatronEngine.Effect.canConnectInput>` function, which
checks whether it is okay to do the connection or not. You can then safely write the following instructions::

    app.Write1.disconnectInput(0)  # connected by the examples above
    if app.Write1.canConnectInput(0,app.Blur1):
        app.Write1.connectInput(0,app.Blur1)
    else:
        raise RuntimeError("Cannot connect Blur1 to Write1")

Note that internally *connectInput* calls *canConnectInput* to validate whether the connection is possible.

To disconnect an existing connection, you can use the :func:`disconnectInput(inputNumber)<NatronEngine.Effect.disconnectInput>` function.

.. _creatingNode-properties:

Node creation properties
------------------------

The last argument of :func:`createNode(pluginID, majorVersion, group, properties)<NatronEngine.App.createNode>`
(and of :func:`createReader()<NatronEngine.App.createReader>` and
:func:`createWriter()<NatronEngine.App.createWriter>`) is a dictionary of *creation properties*,
which change how the node is created. Each value is a
:doc:`NodeCreationProperty<PythonReference/NatronEngine/NodeCreationProperty>` of the type that
the property expects (``BoolNodeCreationProperty``, ``IntNodeCreationProperty``,
``FloatNodeCreationProperty`` or ``StringNodeCreationProperty``). For example, to create a Blur
node named ``Soften`` whose *Size* starts at 4 instead of its default value::

    props = {
        "CreateNodeArgsPropNodeInitialName": NatronEngine.StringNodeCreationProperty("Soften"),
        "CreateNodeArgsPropNodeInitialParamValues": NatronEngine.StringNodeCreationProperty(["size"]),
        "CreateNodeArgsPropParamValue_size": NatronEngine.FloatNodeCreationProperty([4.0, 4.0]),
    }
    blur = app.createNode("net.sf.cimg.CImgBlur", -1, app, props)
    print(blur.getScriptName(), blur.getParam("size").getValue(0))   # Soften 4.0

``CreateNodeArgsPropNodeInitialParamValues`` lists the parameters whose initial value is given,
and each of them has a ``CreateNodeArgsPropParamValue_<script name>`` property with one value per
dimension.

Other properties keep the node out of the project (``CreateNodeArgsPropOutOfProject``: the node
gets a script name and is returned by ``getChildren()``, but it is not shown in the node graph and
not saved, which is useful for a temporary node that a script uses internally; the nodes that a
script makes inside such a Group or PyPlug are out of the project too), or act on the
user interface only, e.g. ``CreateNodeArgsPropSettingsOpened`` (open the settings panel) and
``CreateNodeArgsPropNodeInitialPosition`` (the position in the node graph). In background mode,
set the position with :func:`setPosition()<NatronEngine.Effect.setPosition>` instead. A property
name that Natron doesn't know is printed as an error and ignored, and the node is still created.
The list of all the properties, with their types and default values, is in the description of
:func:`App.createNode()<NatronEngine.App.createNode>`.
