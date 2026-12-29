.. currentmodule:: NatronEngine
.. _Effect:

Effect
******

**Inherits**: :doc:`Group` , :doc:`UserParamHolder`

Synopsis
--------

This object represents a single node in Natron, that is: an instance of a plug-in.
See :ref:`Effectdetails`

Functions
^^^^^^^^^

- def :meth:`addUserPlane<NatronEngine.Effect.addUserPlane>` (planeName,channels)
- def :meth:`endChanges<NatronEngine.Effect.endChanges>` ()
- def :meth:`beginChanges<NatronEngine.Effect.beginChanges>` ()
- def :meth:`canConnectInput<NatronEngine.Effect.canConnectInput>` (inputNumber, node)
- def :meth:`connectInput<NatronEngine.Effect.connectInput>` (inputNumber, input)
- def :meth:`connectInputLater<NatronEngine.Effect.connectInputLater>` (inputNumber, input)
- def :meth:`connectInputWithReformat<NatronEngine.Effect.connectInputWithReformat>` (inputNumber, input)
- def :meth:`destroy<NatronEngine.Effect.destroy>` ([autoReconnect=true])
- def :meth:`destroyLater<NatronEngine.Effect.destroyLater>` ([autoReconnect=true])
- def :meth:`disconnectInput<NatronEngine.Effect.disconnectInput>` (inputNumber)
- def :meth:`disconnectInputLater<NatronEngine.Effect.disconnectInputLater>` (inputNumber)
- def :meth:`getAvailableLayers<NatronEngine.Effect.getAvailableLayers>` (inputNb)
- def :meth:`getAvailableLayers<NatronEngine.Effect.getAvailableLayers>` (inputNb, time[, view=0])
- def :meth:`getBitDepth<NatronEngine.Effect.getBitDepth>` ()
- def :meth:`getCloneOf<NatronEngine.Effect.getCloneOf>` ()
- def :meth:`getColor<NatronEngine.Effect.getColor>` ()
- def :meth:`getContainerGroup<NatronEngine.Effect.getContainerGroup>` ()
- def :meth:`getCurrentTime<NatronEngine.Effect.getCurrentTime>` ()
- def :meth:`getOutputFormat<NatronEngine.Effect.getOutputFormat>` ()
- def :meth:`getFrameRange<NatronEngine.Effect.getFrameRange>` ()
- def :meth:`getFrameRate<NatronEngine.Effect.getFrameRate>` ()
- def :meth:`getInput<NatronEngine.Effect.getInput>` (inputNumber)
- def :meth:`getInput<NatronEngine.Effect.getInput>` (inputName)
- def :meth:`getLabel<NatronEngine.Effect.getLabel>` ()
- def :meth:`getInputLabel<NatronEngine.Effect.getInputLabel>` (inputNumber)
- def :meth:`getMaxInputCount<NatronEngine.Effect.getMaxInputCount>` ()
- def :meth:`getOutputs<NatronEngine.Effect.getOutputs>` ()
- def :meth:`getParam<NatronEngine.Effect.getParam>` (name)
- def :meth:`getParams<NatronEngine.Effect.getParams>` ()
- def :meth:`getPluginID<NatronEngine.Effect.getPluginID>` ()
- def :meth:`getPluginMajorVersion<NatronEngine.Effect.getPluginMajorVersion>` ()
- def :meth:`getPosition<NatronEngine.Effect.getPosition>` ()
- def :meth:`getPremult<NatronEngine.Effect.getPremult>` ()
- def :meth:`getPixelAspectRatio<NatronEngine.Effect.getPixelAspectRatio>` ()
- def :meth:`getRegionOfDefinition<NatronEngine.Effect.getRegionOfDefinition>` (time,view)
- def :meth:`getRotoContext<NatronEngine.Effect.getRotoContext>` ()
- def :meth:`getTrackerContext<NatronEngine.Effect.getTrackerContext>` ()
- def :meth:`getScriptName<NatronEngine.Effect.getScriptName>` ()
- def :meth:`getSize<NatronEngine.Effect.getSize>` ()
- def :meth:`getUserPageParam<NatronEngine.Effect.getUserPageParam>` ()
- def :meth:`isNodeSelected<NatronEngine.Effect.isNodeSelected>` ()
- def :meth:`isReaderNode<NatronEngine.Effect.isReaderNode>` ()
- def :meth:`isWriterNode<NatronEngine.Effect.isWriterNode>` ()
- def :meth:`isOutputNode<NatronEngine.Effect.isOutputNode>` ()
- def :meth:`setCloneOf<NatronEngine.Effect.setCloneOf>` (original)
- def :meth:`setColor<NatronEngine.Effect.setColor>` (r, g, b)
- def :meth:`setLabel<NatronEngine.Effect.setLabel>` (name)
- def :meth:`setLabelLater<NatronEngine.Effect.setLabelLater>` (name)
- def :meth:`setPosition<NatronEngine.Effect.setPosition>` (x, y)
- def :meth:`setScriptName<NatronEngine.Effect.setScriptName>` (scriptName)
- def :meth:`setScriptNameLater<NatronEngine.Effect.setScriptNameLater>` (scriptName)
- def :meth:`setSize<NatronEngine.Effect.setSize>` (w, h)
- def :meth:`setSubGraphEditable<NatronEngine.Effect.setSubGraphEditable>` (editable)
- def :meth:`setPagesOrder<NatronEngine.Effect.setPagesOrder>` (pages)
- def :meth:`setConvertedPyPlugInfo<NatronEngine.Effect.setConvertedPyPlugInfo>` (pluginID, version[, label=""[, grouping=""[, description=""[, iconFilePath=""]]]])
- def :meth:`setSavedGroupPyPlug<NatronEngine.Effect.setSavedGroupPyPlug>` (pluginID, version, pythonModule)
- def :meth:`setCacheKeys<NatronEngine.Effect.setCacheKeys>` (cacheID, knobsAge, valuesDigest)
- def :meth:`upgradeToLatestVersion<NatronEngine.Effect.upgradeToLatestVersion>` ()

.. _Effectdetails:

Detailed Description
--------------------


The Effect object can be used to operate with a single node in Natron.
To create a new Effect, use the :func:`app.createNode(pluginID)<NatronEngine.App.createNode>` function.

Natron automatically declares a variable to Python when a new Effect is created.
This variable will have a script-name determined by Natron as explained in the
:ref:`autovar` section.

Once an Effect is instantiated, it declares all its :doc:`Param` and inputs.
See how to :ref:`manage <userParams>` user parameters below

To get a specific :doc:`Param` by script-name, call the
:func:`getParam(name) <NatronEngine.Effect.getParam>` function

Input effects are mapped against a zero-based index. To retrieve an input Effect
given an index, you can use the :func:`getInput(inputNumber) <NatronEngine.Effect.getInput>`
function. The nodes connected to the outputs of an Effect are given by
:func:`getOutputs() <NatronEngine.Effect.getOutputs>`.

To manage inputs, you can connect them and disconnect them with respect to their input
index with the :func:`connectInput(inputNumber,input)<NatronEngine.Effect.connectInput>` and
then :func:`disconnectInput(inputNumber)<NatronEngine.Effect.disconnectInput>` functions.

If you need to destroy permanently the Effect, just call :func:`destroy() <NatronEngine.Effect.destroy()>`.

.. _effectGraphEdits:

The functions that edit the graph must be called from the main thread, since the renders read the graph on other
threads: in a render callback (*beforeFrameRender*, *afterFrameRender*...) or a Python thread, they raise
:class:`RuntimeError` ("... must be called from the main thread"). They are
:func:`destroy()<NatronEngine.Effect.destroy>`, :func:`connectInput()<NatronEngine.Effect.connectInput>`,
:func:`disconnectInput()<NatronEngine.Effect.disconnectInput>`,
:func:`setScriptName()<NatronEngine.Effect.setScriptName>`, :func:`setLabel()<NatronEngine.Effect.setLabel>`,
:func:`setCloneOf()<NatronEngine.Effect.setCloneOf>`, :func:`setPosition()<NatronEngine.Effect.setPosition>`,
:func:`setSize()<NatronEngine.Effect.setSize>`, :func:`setColor()<NatronEngine.Effect.setColor>`,
:func:`setPagesOrder()<NatronEngine.Effect.setPagesOrder>`,
:func:`setSubGraphEditable()<NatronEngine.Effect.setSubGraphEditable>`,
:func:`addUserPlane()<NatronEngine.Effect.addUserPlane>`, the functions that create or remove
:doc:`user parameters<UserParamHolder>`, and :func:`App.createNode()<NatronEngine.App.createNode>`,
:func:`App.createReader()<NatronEngine.App.createReader>` and
:func:`App.createWriter()<NatronEngine.App.createWriter>`, and in the GUI
:func:`GuiApp.pasteNodes()<NatronGui.GuiApp.pasteNodes>`,
:func:`GuiApp.copySelectedNodes()<NatronGui.GuiApp.copySelectedNodes>` and the functions that change the selection
(:func:`GuiApp.selectNode()<NatronGui.GuiApp.selectNode>`, :func:`GuiApp.deselectNode()<NatronGui.GuiApp.deselectNode>`,
:func:`GuiApp.setSelection()<NatronGui.GuiApp.setSelection>`,
:func:`GuiApp.selectAllNodes()<NatronGui.GuiApp.selectAllNodes>` and
:func:`GuiApp.clearSelection()<NatronGui.GuiApp.clearSelection>`), the functions that edit the items of a
:ref:`Roto<roto.mainThread>` node or the tracks of a :doc:`Tracker`, and the functions that change the interpolation
or the derivatives of a keyframe, or the color of a curve:
:func:`AnimatedParam.setInterpolationAtTime()<NatronEngine.AnimatedParam.setInterpolationAtTime>`,
:func:`AnimatedParam.setDerivativesAtTime()<NatronEngine.AnimatedParam.setDerivativesAtTime>` and
:func:`ParametricParam.setCurveColor()<NatronEngine.ParametricParam.setCurveColor>`. Reading the graph, and setting
the values of parameters, at a time too (*setValueAtTime()*), work on any thread. Linking parameters, setting their
expressions (:func:`Param.slaveTo()<NatronEngine.Param.slaveTo>`,
:func:`Param.setAsAlias()<NatronEngine.Param.setAsAlias>`, *setExpression()*...) and changing the options of a choice
parameter are not refused off the main thread, but they change what the renders read: call them from the main thread.
From a render callback, use the functions that queue the edit to the main thread:
:func:`destroyLater()<NatronEngine.Effect.destroyLater>`,
:func:`connectInputLater()<NatronEngine.Effect.connectInputLater>`,
:func:`disconnectInputLater()<NatronEngine.Effect.disconnectInputLater>`,
:func:`setScriptNameLater()<NatronEngine.Effect.setScriptNameLater>` and
:func:`setLabelLater()<NatronEngine.Effect.setLabelLater>`. The main thread makes the queued edits in the order of
the calls, once it runs its events (see :func:`destroyLater()<NatronEngine.Effect.destroyLater>` for when) and the
callback that called them has returned. They raise :class:`RuntimeError` at once if the node, or the input of
*connectInputLater()*, was destroyed; otherwise they return nothing. A queued edit that fails, e.g. on a node that was
deleted meanwhile, prints its error (in the Script Editor in the GUI), and the next ones are still made; the edit of
a node that was freed meanwhile, e.g. with its Group, or of a project that closes, is dropped. On the main thread
outside a render callback, when no queued edit waits, each one is the function it queues: it makes the edit at once
and raises its errors; otherwise it is queued after the others. A queued edit is never part of an undo group
(:func:`App.beginUndoGroup()<NatronEngine.App.beginUndoGroup>`), even one that the main thread has open when it makes
the edit: a queued deletion destroys the node, as outside a group, and undoing the group does not undo the other
queued edits, also on a node whose other inputs the script changed in the group. A callback that a queued edit
runs (*onInputChanged*, or *beforeNodeRemoval* for a queued deletion) is not in that group either, but it can make
its own undo step with an undo group of its own, as when no undo group is open: a node that it destroys in that
group is kept so that undo can restore it. Its step comes after the one of the
script's group, when that group ends: undo reverts the callback's edits first, then the script's. Undoing both gives
back the state before the script's group, and redoing both the state after it, also for what both changed, in
either order (e.g. a parameter that both set, a node that one created and the other destroyed, also inside a
Group that one destroyed, or the connections of a destroyed node).

.. versionchanged:: 2.6
   These functions raise :class:`RuntimeError` off the main thread. Before, they edited the graph on the calling
   thread, under the renders.

A node deleted in the node graph, or destroyed in an undo group (:func:`App.beginUndoGroup()<NatronEngine.App.beginUndoGroup>`),
is kept so that undo can restore it. Until then, it refuses every change: each function of its Effect, of its
:doc:`parameters<Param>`, and of its Roto items and tracks raises :class:`RuntimeError` ("Node Blur1 was deleted").
Only :func:`getScriptName()<NatronEngine.Effect.getScriptName>`, :func:`getLabel()<NatronEngine.Effect.getLabel>` and
:func:`getPluginID()<NatronEngine.Effect.getPluginID>` still answer, with what the node was, as do the
*getScriptName()* and *getLabel()* functions of its parameters, Roto items and tracks, and
:func:`destroy()<NatronEngine.Effect.destroy>` does nothing. Connecting a deleted node as the input of another node
with :func:`connectInput()<NatronEngine.Effect.connectInput>` raises :class:`RuntimeError` as well, and so do
rendering it (:func:`App.render()<NatronEngine.App.render>`), selecting it, and using a deleted Group in a function
that takes a group; :func:`canConnectInput()<NatronEngine.Effect.canConnectInput>` returns False. The
*beforeNodeRemoval* callback, which gets the node about to be deleted, can use what is being removed (that node, or
the deleted Group being removed and every node inside it), but it can't connect, disconnect or rename them (*connectInput()* and *setScriptName()* return
False); any other deleted node raises there too. The other refusals (a connection that
would make a cycle, an input that doesn't accept the node) still return False. Undo restores the node with its inputs,
its outputs and the values of its parameters.

Each function that returns a node, such as :func:`App.getNode()<NatronEngine.Group.getNode>` or
:func:`getChildren()<NatronEngine.Group.getChildren>`, returns a new Effect object. Two Effect
objects that refer to the same node are equal (``==``) and have the same hash, so they can be
put in a set or used as dictionary keys::

    node = app.getNode("Blur1")
    assert node == app.getNode("Blur1")
    assert node in app.getChildren()

The hash doesn't change when the node is destroyed, and an Effect whose node was destroyed
is only equal to itself.

.. versionchanged:: 2.6
   Two Effect objects of the same node are equal. Up to Natron 2.5, ``==`` compared the Python objects,
   and was always *False* for two calls to :func:`getNode()<NatronEngine.Group.getNode>`: with these
   versions, compare the :func:`getScriptName()<NatronEngine.Effect.getScriptName>` of nodes of the same
   group instead.

For convenience some GUI functionalities have been made accessible via the Effect class
to control the GUI of the node (on the node graph):

    * Get/Set the node position with the :func:`setPosition(x,y)<NatronEngine.Effect.setPosition>` and :func:`getPosition()<NatronEngine.Effect.getPosition>` functions
    * Get/Set the node size with the :func:`setSize(width,height)<NatronEngine.Effect.setSize>` and :func:`getSize()<NatronEngine.Effect.getSize>` functions
    * Get/Set the node color with the :func:`setColor(r,g,b)<NatronEngine.Effect.setColor>` and :func:`getColor()<NatronEngine.Effect.getColor>` functions

.. _userParams:

Creating user parameters
^^^^^^^^^^^^^^^^^^^^^^^^

See :ref:`this section<userParams.details>`

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: Effect.addUserPlane(planeName,channels)

    :param planeName: :class:`str`
    :param channels: :class:`sequence`
    :rtype: :class:`bool`

    Adds a new plane to the node and selects it in the output layer menu of the node (its Channels
    selector), so that the node writes its result to this new custom plane. A node without an output
    layer menu, whose plug-in has layer menus with a *New* entry, also gets the plane: no menu is
    changed, and the plug-in may list the plane in those menus.
    The *planeName* will identify the plane uniquely and must not contain spaces or non
    python compliant characters.
    The *channels* are a sequence of channel names, e.g.::

        addUserPlane("MyLayer",["R", "G", "B", "A"])

    .. note::

        A plane cannot contain more than 4 channels and must at least have 1 channel.

    This function returns *True* if the layer was added successfully, *False* otherwise: the
    *planeName* is empty, the number of channels is not between 1 and 4, the node has no menu that
    can show a new layer, or it already has a layer named *planeName*.

.. method:: Effect.beginChanges()

    Starts a begin/end bracket, which delays the renders that a call to
    :func:`setValue<NatronEngine.IntParam.setValue>` on any parameter of the Effect would start, until
    :func:`endChanges()<NatronEngine.Effect.endChanges>` ends the outermost bracket.

    The bracket does not delay the callbacks: on the main thread, each change of a parameter calls the
    onParamChanged callback (and, for an OpenFX plug-in, its instance changed action) at once, during the
    setValue() call, so that a script that reads a parameter after setting another one sees what the callbacks did.
    On another thread, such as a render callback (beforeRender, beforeFrameRender, afterFrameRender) or a Python
    thread, the value is set at once, and the expressions that read it see the new value, but the callbacks run
    later, on the main thread, after the outermost bracket on that Effect has ended, whichever thread opened it: the
    parameters that they set are not updated yet when setValue() returns. During a render that the main thread waits
    for (NatronRenderer, :func:`app.render()<NatronEngine.App.render>`), the callbacks run while the render goes on,
    and all of them have run when the render returns, unless the script that started the render has a bracket open
    on that Effect: then they run when that script ends its bracket. A call that sets several dimensions
    of one parameter, such as :func:`Double2DParam.set(x, y)<NatronEngine.Double2DParam.set>` or
    :func:`ColorParam.set(r, g, b, a)<NatronEngine.ColorParam.set>`, is one change: the callback is called once,
    with all the new values.

    Similarly all input changes will not be evaluated until endChanges() is called.

    Typically to change several values at once we bracket the changes like this::

        node.beginChanges()
        param1.setValue(...)
        param2.setValue(...)
        param3.setValue(...)
        param4.setValue(...)
        node.endChanges()  # This triggers a new render

    A more complex call::

        node.beginChanges()
        node.connectInput(0,otherNode)
        node.connectInput(1,thirdNode)
        param1.setValue(...)
        node.endChanges() # This triggers a new render


.. method:: Effect.endChanges()

    Ends a begin/end bracket. If it is the outermost bracket and there were calls
    made to :func:`setValue<NatronEngine.IntParam.setValue>`, this function starts a single render for all
    of them.
    See :func:`beginChanges()<NatronEngine.Effect.beginChanges>`





.. method:: Effect.canConnectInput(inputNumber, node)


    :param inputNumber: :class:`int`
    :param node: :class:`Effect<NatronEngine.Effect>`
    :rtype: :class:`bool`


Returns whether the given *node* can be connected at the given *inputNumber* of this
Effect. This function could return False for one of the following reasons:

    * The Effect already has an input at the given *inputNumber*
    * The *node* is None
    * The given *inputNumber* is out of range
    * The *node* cannot have any node connected to it (such as a BackDrop or an Output)
    * This Effect or the given *node* is a child of another node (for trackers only)
    * Connecting *node* would create a cycle in the graph implying that it would create infinite recursions
    * This Effect does not support inputs with different pixel aspect ratios, and the pixel aspect ratio of *node*
      differs from the one of its other connected inputs (see
      :func:`connectInputWithReformat()<NatronEngine.Effect.connectInputWithReformat>`), except while a project or
      PyPlug script runs


.. method:: Effect.connectInput(inputNumber, input)


    :param inputNumber: :class:`int`
    :param input: :class:`Effect<NatronEngine.Effect>`
    :rtype: :class:`bool`

Connects *input* to the given *inputNumber* of this Effect.
This function calls internally :func:`canConnectInput()<NatronEngine.Effect.canConnectInput>`
to determine if a connection is possible.

If this Effect does not support inputs with different pixel aspect ratios (most plug-ins with several inputs, such
as Merge), and the pixel aspect ratio of *input* differs from the one of its other connected inputs, it raises
:class:`ValueError`, with a message that names both nodes and their pixel aspect ratios, and connects nothing: the
result would be wrong, since Natron does not resample the images itself. Insert a Reformat node that resamples
*input* with :func:`connectInputWithReformat()<NatronEngine.Effect.connectInputWithReformat>`, or catch the error.
It raises only if the connection is possible otherwise: for the other reasons of
:func:`canConnectInput()<NatronEngine.Effect.canConnectInput>` (an input that is already connected, a cycle...), it
returns False. While a project or PyPlug script runs (loading a Python project, creating a PyPlug), the inputs are
connected as they were saved, without this check: the pixel aspect ratios of the nodes are only known once the whole
graph is created, and a node whose inputs then differ shows a warning in the Node Graph.


.. method:: Effect.connectInputWithReformat(inputNumber, input)


    :param inputNumber: :class:`int`
    :param input: :class:`Effect<NatronEngine.Effect>`
    :rtype: :class:`Effect<NatronEngine.Effect>`

As :func:`connectInput()<NatronEngine.Effect.connectInput>`, but if this Effect does not support inputs with
different pixel aspect ratios and the pixel aspect ratio of *input* differs from the one of its other connected
inputs, it creates a Reformat node (openfx-misc's ``net.sf.openfx.Reformat``) that resamples *input* to that pixel
aspect ratio (the smallest one, if the other inputs already differ), keeping its displayed size and what lies outside
of its format, connects *input* to it and it to *inputNumber*, and returns it. *input* is resampled even if its pixel
aspect ratio is the smaller one, which loses some of its resolution. The image keeps its place, also when its format
doesn't start at (0, 0) (within half an output pixel), if the Reformat plug-in has the *Keep Origin* parameter
(``keepOrigin``), which this function turns on; with an older Reformat plug-in, an image whose format doesn't start at
(0, 0) is moved so that its format starts there. The Reformat is placed between the two nodes, and its
label says what it does (e.g. "Reformat1 (PAR 2 to 1)"). When no Reformat is needed, it connects *input* directly and
returns None.

It raises :class:`ValueError` if the connection is not possible (see
:func:`canConnectInput()<NatronEngine.Effect.canConnectInput>`; no node is created then), and
:class:`RuntimeError` if a Reformat is needed and the plug-in is not available. In an undo group
(:func:`App.beginUndoGroup()<NatronEngine.App.beginUndoGroup>`), undo removes the Reformat and the connection.
Example::

    reformat = merge.connectInputWithReformat(1, anamorphicRead)
    if reformat is not None:
        print("inserted " + reformat.getScriptName())

.. versionadded:: 2.6




.. method:: Effect.connectInputLater(inputNumber, input)

    :param inputNumber: :class:`int`
    :param input: :class:`Effect<NatronEngine.Effect>`

As :func:`connectInput()<NatronEngine.Effect.connectInput>`, from any thread, also in a render callback: the main
thread connects the input later (see :ref:`the functions that edit the graph<effectGraphEdits>`). It returns nothing;
an edit made at once raises :class:`RuntimeError` if it fails, and a queued edit that fails prints its error.

.. versionadded:: 2.6

.. method:: Effect.destroy([autoReconnect=true])


    :param autoReconnect: :class:`bool`

Removes this Effect from the current project definitively.
If *autoReconnect* is True then any nodes connected to this node will try to connect
their input to the input of this node instead.

The node is removed before this function returns: :func:`getNode()<NatronEngine.Group.getNode>`
no longer finds it, and its script name is free for a new node. The memory of the node may be
freed later, e.g. when it is destroyed from a node callback or while it is rendering. Once it
is freed (usually when *destroy()* returns, outside an undo group), every function of the
Effect raises :class:`RuntimeError` ("The node was destroyed"), *getScriptName()* included, and so do its
:doc:`parameters<Param>`; *destroy()* does nothing, and ``==`` and the hash still work.

In an undo group, the node is deleted but kept for undo: see above for what its functions do until then. Calling
*destroy()* on a deleted node does nothing.

Only the main thread can delete a node, since other threads may be rendering it: on another thread, such as in a
render callback (*beforeFrameRender*, *afterFrameRender*...) or in a Python thread, *destroy()* raises
:class:`RuntimeError`. Use :func:`destroyLater()<NatronEngine.Effect.destroyLater>` there.

.. versionchanged:: 2.6
   *destroy()* raises :class:`RuntimeError` off the main thread. Before, it deleted the node there, which could crash.



.. method:: Effect.destroyLater([autoReconnect=true])


    :param autoReconnect: :class:`bool`

Removes this Effect from the current project definitively, as :func:`destroy()<NatronEngine.Effect.destroy>`
does, from any thread. On the main thread, outside a render callback, it is *destroy()*, unless edits queued by
the functions that edit the graph later still wait (see :ref:`the functions that edit the graph<effectGraphEdits>`):
the deletion is then queued after them.

On another thread, such as in a render callback, in a render callback that runs on the main thread, or on the main
thread while a render callback of the node runs on another thread, it only schedules the deletion and returns at
once. From then on, no render of the node itself starts: for a Write node,
:func:`App.render()<NatronEngine.App.render>` raises :class:`RuntimeError`, and the render button and the render
queue don't start it; no preview of the node is made. Other renders, such as a Viewer or a Write node downstream,
still render through the node until it is deleted, and a render that is already running keeps the node until it
ends: in a script, the frames left in the :func:`App.render()<NatronEngine.App.render>` whose callback scheduled
the deletion still go through the node.

The main thread deletes the node, as *destroy()* does outside an undo group, once it runs its events and both the
callback that called *destroyLater()* and the render callbacks of the node have returned: the node is never deleted
under them. In the GUI, that is almost at once. In NatronRenderer, the main thread runs its events only while a
script waits in :func:`App.waitForRenders()<NatronEngine.App.waitForRenders>`
(:func:`App.render()<NatronEngine.App.render>` blocks it): a deletion still pending when the script ends is not done,
and the node is freed with the project when Natron quits, so a project saved before that still has the node. As with
*destroy()*, the node is freed once its own renders have stopped (in the GUI, a Write node that is still rendering
stops).

Until the node is deleted, it is still in the project and its functions work. Calling *destroyLater()* again, or
*destroy()*, does nothing then. A node that was freed meanwhile, e.g. with its project, is not deleted again.

For example, a Write node that deletes itself after its last frame::

    def afterFrameRender(frame, thisNode, app):
        if frame == 100:
            thisNode.destroyLater()

.. versionadded:: 2.6



.. method:: Effect.disconnectInput(inputNumber)


    :param inputNumber: :class:`int`

Removes any input Effect connected to the given *inputNumber* of this node.



.. method:: Effect.disconnectInputLater(inputNumber)

    :param inputNumber: :class:`int`

As :func:`disconnectInput()<NatronEngine.Effect.disconnectInput>`, from any thread, also in a render callback: the main
thread disconnects the input later (see :ref:`the functions that edit the graph<effectGraphEdits>`). It returns nothing;
if the edit fails then, its error is printed.

.. versionadded:: 2.6

.. method:: Effect.getAvailableLayers(inputNb)

    :param inputNb: :class:`int`
    :rtype: :class:`list` of :class:`ImageLayer<NatronEngine.ImageLayer>`

    Returns the layers available in the input *inputNb* of this node, or in its output if *inputNb*
    is -1, at the current frame of the timeline and in the first view. The color layer, if
    available, is first. The list also contains the layers created on this node with
    :func:`addUserPlane()<NatronEngine.Effect.addUserPlane>` and, in output, the layers that this
    node passes through from its inputs and the default layers of the project.

    For example, in a simple graph Read --> Blur, if the Read node has a layer available
    named "RenderLayer.combined" and Blur processes only the color layer (RGBA), then
    the list returned by ``Blur.getAvailableLayers(-1)`` contains both the color layer and
    "RenderLayer.combined".

.. method:: Effect.getAvailableLayers(inputNb, time[, view=0])
    :noindex:

    :param inputNb: :class:`int`
    :param time: :class:`float`
    :param view: :class:`int`
    :rtype: :class:`list` of :class:`ImageLayer<NatronEngine.ImageLayer>`

    Same as :func:`getAvailableLayers(inputNb)<NatronEngine.Effect.getAvailableLayers>`, at the given
    *time* and *view*. A negative *view* gives an empty list.

    .. versionadded:: 2.6
       Before, only the current frame of the timeline and the first view.

.. method:: Effect.getBitDepth()

    :rtype: :class:`ImageBitDepthEnum<NatronEngine.Natron.ImageBitDepthEnum>`

    Returns the bit-depth of the image in output of this node.

.. method:: Effect.getCloneOf()

    :rtype: :class:`Effect<NatronEngine.Effect>`

    Returns the node of which this node is a clone (see :func:`setCloneOf()<NatronEngine.Effect.setCloneOf>`),
    or None if it is not a clone.

    .. versionadded:: 2.6

.. method:: Effect.getColor()

    :rtype: :class:`tuple`

Returns the color of this node as it appears on the node graph as [R,G,B] 3-dimensional tuple.





.. method:: Effect.getCurrentTime()


    :rtype: :class:`int`


Returns the current time of timeline if this node is currently rendering, otherwise
it returns the current time at which the node is currently rendering for the caller
thread.

.. method:: Effect.getOutputFormat()

    :rtype: :class:`RectI<NatronEngine.RectI>`

    Returns the output format of this node in pixel units.


.. method:: Effect.getFrameRange()

    :rtype: :class:`tuple` of two :class:`float`

    Returns the frame range *(first, last)* of the sequence in output of this node, e.g. the
    frames of the sequence read by a Read node. A node that has no frame range of its own has the
    frame range of its inputs, and an infinite range (the minimum and maximum 32-bit integers)
    if it has no input. The frame range of this node is computed at each call.

    .. versionadded:: 2.6

.. method:: Effect.getFrameRate()

    :rtype: :class:`float`

    Returns the frame-rate of the sequence in output of this node.

.. method:: Effect.getContainerGroup()

    :rtype: :class:`Group<NatronEngine.Group>`

    Returns the group that contains this node: the group node (an :class:`Effect<NatronEngine.Effect>`)
    for a node inside a group or a PyPlug, or the :class:`App<NatronEngine.App>` for a node at the top level
    of the project. It can be passed as the *group* of :func:`App.createNode()<NatronEngine.App.createNode>`
    to create a node next to this one. The App is the object that Natron declared as *app1*,
    *app2*... for the project (see
    :func:`natron.getInstance()<NatronEngine.PyCoreApplication.getInstance>`): in the GUI, it is
    a :class:`GuiApp<NatronGui.GuiApp>`.

    .. versionadded:: 2.6

.. method:: Effect.getInput(inputNumber)


    :param inputNumber: :class:`int`
    :rtype: :class:`Effect<NatronEngine.Effect>`

    Returns the node connected at the given *inputNumber*.


.. method:: Effect.getInput(inputName)
    :noindex:


:param inputName: :class:`str`
:rtype: :class:`Effect<NatronEngine.Effect>`

    Same as :func:`getInput(inputNumber)<NatronEngine.Effect.getInput>` except that the parameter in input
    is the name of the input as displayed on the node-graph. This function is made available for convenience.



.. method:: Effect.getLabel()


    :rtype: :class:`str`

Returns the *label* of the node. See :ref:`this section<autoVar>` for a discussion
of the *label* vs the *script-name*.

.. method:: Effect.getInputLabel(inputNumber)


    :param inputNumber: :class:`int`
    :rtype: :class:`str`

Returns the label of the input at the given *inputNumber*.
It corresponds to the label displayed on the arrow of the input in the node graph.

.. method:: Effect.getMaxInputCount()


    :rtype: :class:`int`

Returns the number of inputs for the node. Graphically this corresponds to the number
of arrows in input.




.. method:: Effect.getParam(name)


    :param name: :class:`str`
    :rtype: :class:`Param<NatronEngine.Param>`


Returns a :doc:`parameter<Param>` by its script-name or None if
no such parameter exists. A parameter of an OpenFX plug-in that has a script name of its own is
found by that script name and by its name (see :ref:`paramScriptName`).
While a Python project, a PyPlug, a toolset or a script with a ``createInstance()`` function runs,
a name that no parameter has finds the only parameter whose name differs from it by letter case
only, and writes a warning in the error log (a plug-in may have renamed the parameter that way
since the script was saved). If several parameters have that name up to letter case, it returns
None. Elsewhere, the name must match exactly.



.. method:: Effect.getParams()


    :rtype: :class:`sequence`

Returns all the :class:`Param<NatronEngine.Param>` of this Effect as a sequence.




.. method:: Effect.getPluginID()


    :rtype: :class:`str`


Returns the ID of the plug-in that this node instantiate.


.. method:: Effect.getPluginMajorVersion()

    :rtype: :class:`int`

    Returns the major version of the plug-in of this node: the version that the node was created with, which a
    project keeps when it is saved and loaded again, even when a later major version of the plug-in is installed
    (a plug-in changes its major version when its renders or its parameters are no longer compatible with the
    previous one). For a Read or Write node, it is the version of the Read or Write node, not that of its decoder
    or encoder. :func:`natron.getPluginMajorVersions()<NatronEngine.PyCoreApplication.getPluginMajorVersions>`
    gives the installed major versions (it leaves out the deprecated ones, so it may lack this node's own version),
    and :func:`upgradeToLatestVersion()<NatronEngine.Effect.upgradeToLatestVersion>` upgrades the node to the
    latest one.

    .. versionadded:: 2.6


.. method:: Effect.upgradeToLatestVersion()

    :rtype: :class:`NodeUpgradeReport<NatronEngine.NodeUpgradeReport>`

    Replaces this node with a node of the latest installed major version of its plug-in, and returns what it did. The
    new node gets the script name, label, position, colour and inputs of this node (the inputs by their labels, else
    by their numbers), and the outputs of this node are connected to it. It gets the values, animation, expressions
    and links of the parameters that both versions have, with the same number of dimensions and the same type, or a
    type that their values convert to (integers and doubles, a checkbox and a menu of two options: see
    :meth:`NodeUpgradeReport.getParamsConverted()<NatronEngine.NodeUpgradeReport.getParamsConverted>`), and that this
    node didn't have at their defaults, and the user parameters of this node. A parameter that this node had at a
    default that the new version changed gets the old default, so that the new node renders as this node did (the
    report lists them); its other parameters have the defaults of the new version. The links and the expressions of
    the other nodes that read the parameters of this node read those of the new node. This node is then deleted: this
    Effect refers to a deleted node, and :func:`NodeUpgradeReport.getNode()<NatronEngine.NodeUpgradeReport.getNode>`
    returns the new one.

    A PyPlug node is upgraded to the latest installed version of the PyPlug: the script of that version makes the
    new node and the nodes inside it, with the values of that version. The new node gets the values, expressions
    and links of the user parameters of this node that it has, with the same type and number of dimensions, and
    those of the parameters that Natron makes for every node, such as Disable, except those that are as the old
    version made them: these keep what the new version makes, as a parameter left at its default gets the new
    default (the report lists those that changed). To tell them apart, Natron compares this node with a new node of
    its version, if that version is still installed (its script runs once more, on a node out of the project); if
    it isn't, or if that node can't be made (the report says so), a parameter at its default keeps the new version's
    default, a parameter that the script of the old version set to another value (an alias, for example) keeps its
    value, and an expression or a link that the script of the new version sets is kept, the old one being listed in
    the report. A link to a parameter of this node, or of a node inside it, links to the parameter of the same name
    of the new node, or of its node of the same name. The values set inside this node are not copied. Then, if the
    module of the new version defines ``upgradeInstance(app, group, fromVersion, old)`` (usually in its Ext file,
    whose functions the PyPlug imports), it is called with the new node as *group*, the major version of this node
    as *fromVersion*, and this node, which can still be read, as *old*, so that it can carry over a parameter that
    the new version renamed or changed (see :ref:`pyplugWriting-update`). While it runs, the new node has a
    temporary name, and *old* still has its name; the new node gets that name afterwards. It runs while the upgrade
    is being made, as ``createInstance()`` does: the data that depend on the inputs (regions of definition,
    metadata, layer menus) are computed, and the plug-ins are told of their inputs, once the upgrade is done.
    An error in it is in the report.

    Nothing changes if the node already has the latest major version, or if it can't be upgraded:
    a node inside a PyPlug or inside a node whose graph can't be edited
    (they are made by it), a Read or Write node (choose its decoder or encoder again in its Decoder or Encoder menu
    to get the latest version), a multi-instance tracker of Natron 2.0, or a node whose latest version isn't
    installed or can't be used on this computer. The report says why.

    It must be called from the main thread, and it can't be undone: it raises a :class:`RuntimeError` while an undo
    group is open (:func:`App.beginUndoGroup()<NatronEngine.App.beginUndoGroup>`).

    Example::

        report = app.Transform1.upgradeToLatestVersion()
        print(report.getDescription())
        transform = report.getNode()

    .. versionadded:: 2.6



.. method:: Effect.getOutputs()

    :rtype: :class:`list` of :class:`Effect<NatronEngine.Effect>`

    Returns the nodes connected to the output of this node, each one once (in the order of the
    connections), even if it is connected through several of its inputs. Use
    :func:`getInput(inputNumber)<NatronEngine.Effect.getInput>` on each of them to know through which
    inputs it is connected.

    .. versionadded:: 2.6

.. method:: Effect.getPosition()


    :rtype: :class:`tuple`

Returns the current position of the node on the node-graph. This is a 2
dimensional [X,Y] tuple. In background mode, [0,0] for a node that has none.

Without a GUI (NatronRenderer, ``Natron -b``), the node keeps the position, size and colour
that its project file or :meth:`setPosition()<NatronEngine.Effect.setPosition>`,
:meth:`setSize()<NatronEngine.Effect.setSize>` and :meth:`setColor()<NatronEngine.Effect.setColor>`
gave it, and saving the project saves them
(see :meth:`App.projectFileHasGuiData()<NatronEngine.App.projectFileHasGuiData>`). There,
:meth:`getColor()<NatronEngine.Effect.getColor>` is (0, 0, 0) for a node that has no colour; a
*.ntp* project saves it with its default colour.


.. method:: Effect.getPremult()

    :rtype: :class:`ImagePremultiplicationEnum<NatronEngine.Natron.ImagePremultiplicationEnum>`

    Returns the alpha premultiplication state of the image in output of this node.

.. method:: Effect.getPixelAspectRatio()

    :rtype: :class:`float`

    Returns the pixel aspect ratio of the image in output of this node.



.. method:: Effect.getRegionOfDefinition(time,view)

    :param time: :class:`float`
    :param view: :class:`int`
    :rtype: :class:`RectD<NatronEngine.RectD>`

Returns the bounding box of the image produced by this effect in canonical coordinates.
This is exactly the value displayed in the "Info" tab of the settings panel of the node
for the "Output".
This can be useful for example to set the position of a point parameter to the center
of the region of definition.

.. method:: Effect.getRotoContext()


    :rtype: :class:`Roto<NatronEngine.Roto>`

Returns the roto context for this node. Only the Roto and RotoPaint nodes have a roto context.
The roto context is in charge of maintaining all information relative to :doc:`Beziers<BezierCurve>`
and :doc:`Layers<Layer>`.
Most of the nodes don't have a roto context though and this function will return None.


.. method:: Effect.getTrackerContext()


    :rtype: :class:`Tracker<NatronEngine.Tracker>`

Returns the tracker context for this node. Currently only the Tracker node has a tracker context.
The tracker context is in charge of maintaining all information relative to :doc:`Tracks<Track>`.
Most of the nodes don't have a tracker context though and this function will return None.



.. method:: Effect.getScriptName()


    :rtype: :class:`str`


Returns the script-name of this Effect. See :ref:`this<autoVar>` section for more
information about the script-name.



.. method:: Effect.getSize()

    :rtype: :class:`tuple`

Returns the size of this node on the node-graph as a 2 dimensional [Width,Height] tuple.
In background mode, [0,0] for a node that has none.
See :meth:`getPosition()<NatronEngine.Effect.getPosition>` for background mode.





.. method:: Effect.getUserPageParam()


    :rtype: :class:`PageParam<NatronEngine.PageParam>`


Convenience function to return the user page parameter if this Effect has one.


.. method:: Effect.isNodeSelected()


    :rtype: :class:`bool`


    Returns true if this node is selected in its containing nodegraph.


.. method:: Effect.isReaderNode()

    :rtype: :class:`bool`


    Returns True if this node is a reader node



.. method:: Effect.isWriterNode()

    :rtype: :class:`bool`


    Returns True if this node is a writer node

.. method:: Effect.isOutputNode()

    :rtype: :class:`bool`


    Returns True if this node is an output node (which also means that it has no output)

.. method:: Effect.setCloneOf(original)

    :param original: :class:`Effect<NatronEngine.Effect>`
    :rtype: :class:`bool`

    Makes this node a clone of *original*, as *Clone Nodes* in the Node Graph: each parameter of
    this node is linked to the parameter of *original* with the same name, and follows it. A node
    that is already a clone is decloned first, which also removes the links of its parameters to
    other nodes, as *Declone* does.

    *original* must be a node of the same plug-in, which is not a clone, nor a Viewer, and whose
    user parameters this node has too, with the same types and dimensions; this node must have no
    clones of its own. With None, this node is no longer a clone (as *Declone*), and its parameters
    keep their values. Returns False, and changes nothing, if this node can't be a clone of
    *original*. An undo group (:func:`App.beginUndoGroup()<NatronEngine.App.beginUndoGroup>`) does
    not undo it.

    A project saved as Python keeps the clones of the nodes of the same group; a clone of a node in
    another group is saved with the links of its parameters only.

    .. versionadded:: 2.6

.. method:: Effect.setColor(r, g, b)


    :param r: :class:`float`
    :param g: :class:`float`
    :param b: :class:`float`

Set the color of the node as it appears on the node graph.
See :meth:`getPosition()<NatronEngine.Effect.getPosition>` for background mode.



.. method:: Effect.setLabel(name)


    :param name: :class:`str`

Set the label of the node as it appears in the user interface.
See :ref:`this<autoVar>` section for an explanation of the difference between the *label* and the
*script-name*.




.. method:: Effect.setLabelLater(name)

    :param name: :class:`str`

As :func:`setLabel()<NatronEngine.Effect.setLabel>`, from any thread, also in a render callback: the main
thread sets the label later (see :ref:`the functions that edit the graph<effectGraphEdits>`). It returns nothing;
if the edit fails then, its error is printed.

.. versionadded:: 2.6

.. method:: Effect.setPosition(x, y)


    :param x: :class:`float`
    :param y: :class:`float`


Set the position of the node as it appears on the node graph.
See :meth:`getPosition()<NatronEngine.Effect.getPosition>` for background mode.



.. method:: Effect.setScriptName(scriptName)


    :param scriptName: :class:`str`
    :rtype: :class:`bool`

Set the script-name of the node as used internally by Natron.
See :ref:`this<autoVar>` section for an explanation of the difference between the *label* and the
*script-name*.

.. warning::

    Using this function will remove any previous variable declared using the
    old script-name and will create a new variable with the new script name if valid.

If your script was using for instance a node named::

    app1.Blur1

and you renamed it BlurOne, it should now be available to Python this way::

    app1.BlurOne

but using app1.Blur1 would report the following error::

    Traceback (most recent call last):
    File "<stdin>", line 1, in <module>
    NameError: name 'Blur1' is not defined





.. method:: Effect.setScriptNameLater(scriptName)

    :param scriptName: :class:`str`

As :func:`setScriptName()<NatronEngine.Effect.setScriptName>`, from any thread, also in a render callback: the main
thread renames the node later (see :ref:`the functions that edit the graph<effectGraphEdits>`). It returns nothing;
an edit made at once raises :class:`RuntimeError` if it fails, and a queued edit that fails prints its error.

.. versionadded:: 2.6

.. method:: Effect.setSize(w, h)


    :param w: :class:`float`
    :param h: :class:`float`

Set the size of the node as it appears on the node graph.
See :meth:`getPosition()<NatronEngine.Effect.getPosition>` for background mode.

.. method:: Effect.setSubGraphEditable(editable)

    :param editable: :class:`bool`

Can be called to disable editing of the group via Natron's graphical user interface.
This is handy to prevent users from accidentally breaking the sub-graph.
This can always be reverted by editing the python script associated.
The user will still be able to see the internal node graph but will not be able to
unlock it.


.. method:: Effect.setPagesOrder(pages)

    :param pages: :class:`sequence`

Given the string list *pages* try to find the corresponding pages by their-script name
and order them in the given order.


.. method:: Effect.setConvertedPyPlugInfo(pluginID, version[, label=""[, grouping=""[, description=""[, iconFilePath=""]]]])

    :param pluginID: :class:`str`
    :param version: :class:`int`
    :param label: :class:`str`
    :param grouping: :class:`str`
    :param description: :class:`str`
    :param iconFilePath: :class:`str`

For a Group that was converted from a PyPlug (its *Convert to Group* button): the ID, version, label,
grouping (e.g. "Other/My Tools"), description and icon of that PyPlug, which *Export as PyPlug*
proposes. A project saved as a Python script calls it for such a Group, as a ``.ntp`` project
keeps them, and so does a PyPlug written by *Export as PyPlug* for such a Group inside it. The Group
stays a Group. Raises a ValueError if this node is not a Group, or is a PyPlug that was not
converted to a Group.

.. versionadded:: 2.6


.. method:: Effect.setSavedGroupPyPlug(pluginID, version, pythonModule)

    :param pluginID: :class:`str`
    :param version: :class:`int`
    :param pythonModule: :class:`str`

Makes this Group the PyPlug *pluginID* of version *version*, whose script is *pythonModule* (its
file name, which is looked for in the PyPlug search paths, or its path), with the nodes that the
Group has: a script of that file name that is another PyPlug (of another ID) is not used. The
scripts that Natron writes give the file name only, e.g. ``Glow.py``, unless the PyPlug's script
is not found from it: they then give the path that the node has, as a ``.ntp`` project saves it
(e.g. a project from another computer, where the PyPlug is not installed). It is meant for the scripts
that Natron writes: a project saved as a Python script, and a PyPlug written by *Export as PyPlug*,
create each PyPlug node as a Group, create its nodes, then call this function, so that the node
keeps its version whichever version of the PyPlug is installed, as a ``.ntp`` project keeps it. The
label, grouping, description and icon of the node are those of the installed PyPlug of that ID, if
there is one.

Raises a ValueError if this node is not a Group, if it is already a PyPlug, if *pluginID* or
*pythonModule* is empty, or if *version* is negative. Raises a RuntimeError if the node was
deleted or belongs to no application, or, as the other functions that edit the graph, if it is
called from another thread than the main thread.

.. versionadded:: 2.6


.. method:: Effect.setCacheKeys(cacheID, knobsAge, valuesDigest)

    :param cacheID: :class:`str`
    :param knobsAge: :class:`int`
    :param valuesDigest: :class:`int`

Gives the node the keys of its images in the caches that a project saved: its cache ID (a prefix
made from the creation time and the cache ID tag of the project, then the script name that the node
first had, by its path, e.g. ``18c3e5f02a1-9f3b2c1d/Group1.Blur1``) and the age of its
parameters (a number that changes when a parameter changes, from 0 to 2\ :sup:`64`-1), with the
digest of the values, the expressions and the links that the node had then (a number from 0 to
2\ :sup:`64`-1, which only Natron computes). The images that the node rendered in an earlier session, which the disk and viewer
caches keep, are found again when the node and the nodes upstream have the saved keys and the
project has its saved creation time and cache ID tag
(:meth:`App.setProjectCreationTime()<NatronEngine.App.setProjectCreationTime>`). The node gets
the age only if it has the values of the digest: a node whose values differ, e.g. in a script
edited by hand, keeps its own age, and doesn't get the images of the other values. The node keeps
its cache ID if another node of this process has *cacheID*, e.g. when the same project is opened
twice, or if *cacheID* doesn't start with the cache-ID prefix of the project, made from its
creation time and its cache ID tag: a cache ID of another project, or one saved by Natron 2.5.

A project saved as a Python script calls it for each node once all the nodes are made and set, as
a *.ntp* file restores the keys. When a project script calls it while the project loads, the load
gives the nodes these keys at its end, all the cache IDs at once (a node made as ``Group1`` and
renamed doesn't keep another node from getting the saved ``Group1``), after the decoders of the
Reads and the encoders of the Writes have read their files, which may change their parameters.
A node that reads a parameter of a node that gets a new age, by an expression or a link, gets a
new age too, as a change of that parameter gives it in a session, and so do the nodes that read
its parameters, and so on. Called at another time, e.g. by a script that runs the ``createProject()`` function of a saved
project into the current one, it gives the keys to that node only, at once: a node whose saved cache ID
another node still has keeps its own. A parameter change after that gives the node a new age, as
in any project. Raises a RuntimeError if the node was deleted or if it is called from another
thread than the main thread.

.. versionadded:: 2.6
