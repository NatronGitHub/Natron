.. currentmodule:: NatronEngine
.. _App:

App
***

**Inherits** :doc:`Group`

**Inherited by:** :doc:`../NatronGui/GuiApp`

Synopsis
--------

The App object represents one instance of a project.
See :ref:`detailed<app.details>` description...

Functions
^^^^^^^^^

- def :meth:`addProjectLayer<NatronEngine.App.addProjectLayer>` (layer)
- def :meth:`addFormat<NatronEngine.App.addFormat>` (formatSpec)
- def :meth:`beginUndoGroup<NatronEngine.App.beginUndoGroup>` (text)
- def :meth:`canRedo<NatronEngine.App.canRedo>` ()
- def :meth:`canUndo<NatronEngine.App.canUndo>` ()
- def :meth:`createNode<NatronEngine.App.createNode>` (pluginID[, majorVersion=-1[, group=None] [, properties=None]])
- def :meth:`createReader<NatronEngine.App.createReader>` (filename[, group=None] [, properties=None])
- def :meth:`createWriter<NatronEngine.App.createWriter>` (filename[, group=None] [, properties=None])
- def :meth:`endUndoGroup<NatronEngine.App.endUndoGroup>` ()
- def :meth:`getAppID<NatronEngine.App.getAppID>` ()
- def :meth:`getProjectParam<NatronEngine.App.getProjectParam>` (name)
- def :meth:`getUndoHistory<NatronEngine.App.getUndoHistory>` ()
- def :meth:`getUndoIndex<NatronEngine.App.getUndoIndex>` ()
- def :meth:`getViewNames<NatronEngine.App.getViewNames>` ()
- def :meth:`redo<NatronEngine.App.redo>` ()
- def :meth:`render<NatronEngine.App.render>` (effect,firstFrame,lastFrame[,frameStep[,renderScale]])
- def :meth:`render<NatronEngine.App.render>` (tasks)
- def :meth:`saveProjectCopy<NatronEngine.App.saveProjectCopy>` (filename[, format=NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatNone])
- def :meth:`saveTempProject<NatronEngine.App.saveTempProject>` (filename[, format=NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatNone])
- def :meth:`saveProject<NatronEngine.App.saveProject>` (filename[, format=NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatNone])
- def :meth:`saveProjectAs<NatronEngine.App.saveProjectAs>` (filename[, format=NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatNone])
- def :meth:`saveProjectAsPython<NatronEngine.App.saveProjectAsPython>` (filename)
- def :meth:`getProjectFormat<NatronEngine.App.getProjectFormat>` ()
- def :meth:`setProjectFormat<NatronEngine.App.setProjectFormat>` (format)
- def :meth:`getProjectCreationTime<NatronEngine.App.getProjectCreationTime>` ()
- def :meth:`setProjectCreationTime<NatronEngine.App.setProjectCreationTime>` (msecsSinceEpoch[, cacheIDTag=0])
- def :meth:`setProjectSettingsDigest<NatronEngine.App.setProjectSettingsDigest>` (settingsDigest)
- def :meth:`projectFileHasGuiData<NatronEngine.App.projectFileHasGuiData>` ()
- def :meth:`projectLoadedWithErrors<NatronEngine.App.projectLoadedWithErrors>` ()
- def :meth:`loadProject<NatronEngine.App.loadProject>` (filename[, missingPlugins])
- def :meth:`resetProject<NatronEngine.App.resetProject>` ()
- def :meth:`closeProject<NatronEngine.App.closeProject>` ()
- def :meth:`newProject<NatronEngine.App.newProject>` ()
- def :meth:`timelineGetLeftBound<NatronEngine.App.timelineGetLeftBound>` ()
- def :meth:`timelineGetRightBound<NatronEngine.App.timelineGetRightBound>` ()
- def :meth:`timelineGetTime<NatronEngine.App.timelineGetTime>` ()
- def :meth:`timelineSetTime<NatronEngine.App.timelineSetTime>` (frame)
- def :meth:`undo<NatronEngine.App.undo>` ()
- def :meth:`undoGroup<NatronEngine.App.undoGroup>` (text)
- def :meth:`upgradeAllNodes<NatronEngine.App.upgradeAllNodes>` ([group=None])
- def :meth:`waitForRenders<NatronEngine.App.waitForRenders>` ([timeout=-1.0])
- def :meth:`writeToScriptEditor<NatronEngine.App.writeToScriptEditor>` (message)

.. _app.details:

Detailed Description
--------------------

An App object is created automatically every times a new project is opened. For each
instance of Natron opened, there's a new instance of App.
You never create an App object by yourself, instead you can access them with variables
that Natron pre-declared for you: The first instance will be named app1, the second app2,etc...
See :ref:`this section<autoVar>` for an explanation of auto-declared variables.

When in background mode, (interpreter or render mode) there will always ever be a single
App instance, so Natron will make the following assignment before running any other script::

    app = app1

So you don't have to bother on which instance you're in.

Natron declares the variables of the nodes of the project (``app1.Blur1``), which the
expressions read, as attributes of the object bound as *app1* (and *app* in background
mode), *app2*...: never bind these variables to anything else, use another name.
:func:`natron.getInstance(index)<NatronEngine.PyCoreApplication.getInstance>` returns that
same object (a :class:`GuiApp<NatronGui.GuiApp>` in the GUI), so ``app = natron.getInstance(0)``
changes nothing.

For :doc:`Group` Python plug-ins exported
from Natron, they have a function with the following signature::

    def createInstance(app,group):

So you don't have to bother again on which App instance your script is run.
You should only ever need to refer to the *app1*, *app2*... variables when using the
Script Editor.

Finally, you can always access the App object of any instance by calling the following function
when your script is for command line (background mode)::

    natron.getInstance(index)

Or the following function when you want to use GUI functionalities::

    natron.getGuiInstance(index)

.. warning::

    Note that in both cases, *index* is a 0-based number. So to retrieve *app1* you would
    need to call the function with *index = 0*.

Creating nodes
^^^^^^^^^^^^^^

The App object is responsible for creating new nodes. To create a node, you need to specify
which plug-in you want to instantiate and optionally specify which major version should your
node instantiate if the plug-in has multiple versions.
For instance we could create a new Reader node this way::

    reader = app.createNode("fr.inria.openfx.ReadOIIO")

You can also specify the group into which the node should be created, None being the project's
top level::

    group = app.createNode("fr.inria.built-in.Group")
    reader = app.createNode("fr.inria.openfx.ReadOIIO", -1, group)

For convenience, small wrapper functions have been made to directly create a Reader or Writer
given a filename::

    reader = app.createReader("/Users/me/Pictures/mySequence###.exr")
    writer = app.createWriter("/Users/me/Pictures/myVideo.mov")

In case 2 plug-ins can decode/encode the same format, e.g. ReadPSD and ReadOIIO can both
read .psd files, internally Natron picks the "best" OpenFX plug-in to decode/encode the image sequence/video
according to the settings in the Preferences of Natron.
If however you need a specific decoder/encoder to decode/encode the file format, you can use
the :func:`getSettings()<NatronEngine.App.createNode>` function with the exact plug-in ID.

In Natron you can call the  following function to get a sequence with all plug-in IDs currently loaded::

    natron.getPluginIDs()

It includes the plug-ins that this host doesn't offer for new nodes, e.g. a plug-in that can only render with a GPU
API for which no device was found: :func:`createNode()<NatronEngine.App.createNode>` refuses those, prints the reason
and returns None.

You can also get a sub-set of those plug-ins with the :func:`getPluginIDs(filter)<NatronEngine.PyCoreApplication.getPluginIDs>`
which returns only plug-in IDs containing the given filter (compared without case sensitivity).



Accessing the settings of Natron
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

To modify the parameters in the *Preferences* of Natron, you can call the
:func:`natron.getSettings()<NatronEngine.PyCoreApplication.getSettings>` function to get an object
containing all the :doc:`parameters<Param>` of the preferences.

Accessing the project settings
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

You can get a specific :doc:`parameter<Param>` of the project settings with the
:func:`getProjectParam(name)<NatronEngine.App.getProjectParam>` function.



Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: App.addProjectLayer(layer)

    :param layer: :class:`ImageLayer<NatronEngine.ImageLayer>`

Appends a new project-wide layer. It will be available to all layer menus of all nodes.
Each layer menu must be refreshed individually with either a right click on the menu or
by changing nodes connections to get access to the new layer. Layer names are unique:
even if you add duplicates to the layers list, only the first one in the list with that name
will be available in the menus.

.. method:: App.addFormat(formatSpec)

    :param formatSpec: :class:`str`

Attempts to add a new format to the project's formats list. The *formatSpec* parameter
must follow this spec: First the name of the format (it may contain spaces); followed by a
space and then the size of the format, in the form *width*x*height*; followed by a space and
then the pixel aspect ratio of the format (optional, 1 by default). For instance::

    HD 1920x1080 1

An invalid *formatSpec* adds no format, and a message in the *Script Editor* (the standard output
in background mode) says what is wrong, e.g. no size, a width or height that is not a positive
integer, a pixel aspect ratio that is not a positive number, or extra text. A format
with the same size and pixel aspect ratio as an existing one is not added again. See
:ref:`projectSettings` for an example.

.. method:: App.createNode(pluginID[, majorVersion=-1[, group=None] [, properties=None]])


    :param pluginID: :class:`str`
    :param majorVersion: :class:`int`
    :param group: :class:`Group<NatronEngine.Group>`
    :param properties: :class:`dict`
    :rtype: :class:`Effect<NatronEngine.Effect>`

Creates a new node instantiating the plug-in specified with the given *pluginID* at the given
*majorVersion*. If *majorVersion* is -1, the highest version of the plug-in will be instantiated.
The optional *group* parameter can be used to specify into which :doc:`group<Group>` the node
should be created, *None* meaning the project's top level.

Without a GUI (NatronRenderer, ``Natron -b``), there are no Viewer nodes: the creation of a Viewer
(``fr.inria.built-in.Viewer``) returns *None*, and the group keeps the Viewer, which a save of the
project writes; :meth:`Group.setViewerWithoutGui()<NatronEngine.Group.setViewerWithoutGui>` sets its
inputs and position.

It must be called from the main thread, as :func:`createReader()<NatronEngine.App.createReader>` and
:func:`createWriter()<NatronEngine.App.createWriter>`: in a render callback or a Python thread, they raise
:class:`RuntimeError` (see :doc:`Effect` for the other graph edits).

.. versionchanged:: 2.6
   Raises :class:`RuntimeError` off the main thread. Before, it created the node on the calling thread.

In Natron you can call the  following function to get a sequence with all plug-in IDs currently loaded::

    natron.getPluginIDs()

It includes the plug-ins that this host doesn't offer for new nodes, e.g. a plug-in that can only render with a GPU
API for which no device was found: :func:`createNode()<NatronEngine.App.createNode>` refuses those, prints the reason
and returns None.

The optional parameter *properties* is a dictionary containing properties that may modify
the creation of the node, such as hiding the node GUI, disabling auto-connection in the
NodeGraph, etc. (see :ref:`creatingNode-properties` for an introduction).

The properties are values of type Bool, Int, Float or String and are mapped against a unique
*key* identifying them.

Most properties have a default value and don't need to be specified, except the pluginID property.

Below is a list of all the properties available that are recognized by Natron. If you specify
an unknown property, Natron prints an error and ignores it; the node is still created.

All properties type have been wrapped to Natron types (see :doc:`NodeCreationProperty`):

- A boolean property is represented by the **BoolNodeCreationProperty** class
- An int property is represented by the **IntNodeCreationProperty** class
- A float property is represented by the **FloatNodeCreationProperty** class
- A string property is represented by the **StringNodeCreationProperty** class

Here is an example on how to pass properties to the createNode function::

    app.createNode("net.sf.cimg.CImgBlur", -1, app, dict([ ("CreateNodeArgsPropSettingsOpened", NatronEngine.BoolNodeCreationProperty(True)), ("CreateNodeArgsPropNodeInitialParamValues", NatronEngine.StringNodeCreationProperty("size")) ,("CreateNodeArgsPropParamValue_size",NatronEngine.FloatNodeCreationProperty([2.3,5.1])) ]))



- *Name*: **CreateNodeArgsPropPluginID**

  *Dimension*: 1

  *Type*: string

  *Default*: None

  *Description*: Indicates the ID of the plug-in to create. This property is mandatory.
  It is set automatically by passing the pluginID to the createNode function

- *Name*: **CreateNodeArgsPropPluginVersion**

  *Dimension*: 2

  *Type*: int

  *Default*: -1,-1

  *Description*: Indicates the version of the plug-in to create.
  With the value (-1,-1) Natron will load the highest possible version available for that plug-in.

- *Name*: **CreateNodeArgsPropNodeInitialPosition**

  *Dimension*: 2

  *Type*: float

  *Default*: None

  *Description*: Indicates the initial position of the node in the nodegraph.
  By default Natron will position the node according to the state of the interface (current selection, position of the viewport, etc...)
  Only used in GUI mode: in background mode, use :func:`Effect.setPosition()<NatronEngine.Effect.setPosition>`.

- *Name*: **CreateNodeArgsPropNodeInitialName**

  *Dimension*: 1

  *Type*: string

  *Default*: None

  *Description*: Indicates the initial *script-name* of the node
  By default Natron will name the node according to the plug-in label and will add a digit
  afterwards dependending on the current number of instances of that plug-in.
  If another node of the group has that name, the node gets that name without its
  ``_<number>`` suffix if it is free, else with the smallest free suffix from ``_2``
  (``Blur1`` becomes ``Blur1_2``, ``Blur1_2`` becomes ``Blur1``).

- *Name*: **CreateNodeArgsPropNodeInitialParamValues**

  *Dimension*: N

  *Type*: string

  *Default*: None

  *Description*: Contains a sequence of parameter script-names for which a default value
  is specified by a property. Each default value must be specified by a property whose name is
  in the form *CreateNodeArgsPropParamValue_PARAMETERNAME*  where *PARAMETERNAME* must be replaced by the
  *script-name* of the parameter.  The property must have the same type as the data-type of
  the parameter (e.g. int for IntParam, float for FloatParam, bool for BooleanParam, String for StringParam).


- *Name*: **CreateNodeArgsPropOutOfProject**

  *Dimension*: 1

  *Type*: bool

  *Default*: False

  *Description*: When True the node will not be part of the project. The node can be used for internal used, e.g. in a Python script but will
  not appear to the user. It will also not be saved in the project.
  The nodes that a script makes inside such a node (a Group or a PyPlug) are out of the project too: they have no
  user interface, the *afterNodeCreated* and *beforeNodeRemoval* callbacks of the project and of the Group don't run
  for them, and they are not saved. When the node is also made with *CreateNodeArgsPropSilent* and the script of its
  PyPlug fails, the error is printed and written to the error log instead of being shown in a dialog.


- *Name*: **CreateNodeArgsPropNoNodeGUI**

  *Dimension*: 1

  *Type*: bool

  *Default*: False

  *Description*:  * If True, the node will not have any GUI created. The property CreateNodeArgsPropOutOfProject set to True implies this.


- *Name*: **CreateNodeArgsPropSettingsOpened**

  *Dimension*: 1

  *Type*: bool

  *Default*: False

  *Description*:  * If True, the node settings panel is opened when the node is created.
  If the property CreateNodeArgsPropNoNodeGUI is set to true or CreateNodeArgsPropOutOfProject
  is set to true, this property has no effect.


- *Name*: **CreateNodeArgsPropAutoConnect**

  *Dimension*: 1

  *Type*: bool

  *Default*: False

  *Description*:  * If True, Natron will try to automatically connect the node to others depending on the user selection.
  If the property CreateNodeArgsPropNoNodeGUI is set to true or CreateNodeArgsPropOutOfProject
  is set to true, this property has no effet.


- *Name*: **CreateNodeArgsPropAddUndoRedoCommand**

  *Dimension*: 1

  *Type*: bool

  *Default*: False

  *Description*:  Natron will push a undo/redo command to the stack when creating this node.
  If the property CreateNodeArgsPropNoNodeGUI is set to true or CreateNodeArgsPropOutOfProject
  is set to true, this property has no effect.


- *Name*: **CreateNodeArgsPropSilent**

  *Dimension*: 1

  *Type*: bool

  *Default*: True

  *Description*:  When set to True, Natron will not show any information, error, warning, question or file dialog when creating the node.

- *Name*: **CreateNodeArgsPropMultiInstanceParentName**

  *Dimension*: 1

  *Type*: string

  *Default*: ""

  *Description*:  The script-name of a multi-instance node (the Tracker of Natron 2.0 and earlier), in the same group: the
  new node is one of its instances (a track). Python project files use it (see :meth:`saveProjectAsPython<NatronEngine.App.saveProjectAsPython>`).



.. method:: App.createReader(filename[, group=None] [, properties=None])


    :param filename: :class:`str`
    :param group: :class:`Group<NatronEngine.Group>`
    :rtype: :class:`Effect<NatronEngine.Effect>`

Creates a reader to decode the given *filename*.
The optional *group* parameter can be used to specify into which :doc:`group<Group>` the node
should be created, *None* meaning the project's top level.

In case 2 plug-ins can decode the same format, e.g. ReadPSD and ReadOIIO can both
read .psd files, internally Natron picks the "best" OpenFX plug-in to decode the image sequence/video
according to the settings in the Preferences of Natron.
If however you need a specific decoder to decode the file format, use
:func:`createNode()<NatronEngine.App.createNode>` with the exact plug-in ID of the decoder.

If *filename* uses the ``[Project]`` path while the project has never been saved (``[Project]``
has no value), no node is created and :class:`ValueError` is raised: save the project first.


.. method:: App.createWriter(filename[, group=None] [, properties=None])


    :param filename: :class:`str`
    :param group: :class:`Group<NatronEngine.Group>`
    :rtype: :class:`Effect<NatronEngine.Effect>`

Creates a writer to encode the given *filename*.
The optional *group* parameter can be used to specify into which :doc:`group<Group>` the node
should be created, *None* meaning the project's top level.

In case 2 plug-ins can encode the same format, e.g. WritePFM and WriteOIIO can both
write .pfm files, internally Natron picks the "best" OpenFX plug-in to encode the image sequence/video
according to the settings in the Preferences of Natron.
If however you need a specific encoder to encode the file format, use
:func:`createNode()<NatronEngine.App.createNode>` with the exact plug-in ID of the encoder.

If *filename* uses the ``[Project]`` path while the project has never been saved (``[Project]``
has no value), no node is created and :class:`ValueError` is raised: save the project first.

.. method:: App.getAppID()


    :rtype: :class:`int`

Returns the **zero-based** ID of the App instance.
*app1* would have the AppID 0, *app2* would have the AppID 1, and so on...




.. method:: App.getProjectParam(name)


    :param name: :class:`str`
    :rtype: :class:`Param<NatronEngine.Param>`

Returns a project :doc:`Param` given its *name* (script-name). See :ref:`this section<autoVar>` for
an explanation of *script-name* vs. *label*.


.. method:: App.getViewNames()

    :rtype: :class:`Sequence`

Returns a sequence with the name of all the views in the project as setup by the user
in the "Views" tab of the Project Settings.

.. method:: App.render(effect,firstFrame,lastFrame[,frameStep[,renderScale]])


    :param effect: :class:`Effect<NatronEngine.Effect>`

    :param firstFrame: :class:`int`

    :param lastFrame: :class:`int`

    :param frameStep: :class:`int`

    :param renderScale: :class:`float`


Starts rendering the given *effect* on the frame-range defined by [*firstFrame*,*lastFrame*].
The *frameStep* parameter indicates how many frames the timeline should step after rendering
each frame. The value must be greater or equal to 1.
The *frameStep* parameter is optional and defaults to 1. (In a task of the list form below, a
missing *frameStep* defaults to the **Frame Increment** parameter of the Write node.)

For instance::

    render(effect,1,10,2)

Would render the frames 1,3,5,7,9

The *renderScale* parameter renders and writes the frames at a render scale, as the proxy mode of the
viewer does: the images are the size of the full-size images times *renderScale*, which can be 1 (the
default: full-size images), 0.5, 0.25, 0.125, 0.0625 or 0.03125. Another value raises
:class:`ValueError`. ``render(effect,1,10,1,0.5)``, or ``render(effect,1,10,renderScale=0.5)``,
renders the frames 1 to 10 at half size. At a render scale other than 1, the frames are written to
the *Proxy File* of the Write node (its ``proxy`` parameter), never to its *File*, so that a reduced
render never overwrites the full-size images::

    effect.getParam("proxy").set("/FastDisk/half###.exr")
    effect.getParam("proxyScale").set(0.5)
    render(effect,1,10,1,0.5)

The writer must support rendering at a render scale and have a *Proxy File* and a *Proxy Scale*; its
*Proxy File* must be set, with the extension of its *File* but another file, and its *Proxy Scale*
(``proxyScale``, the render scale that the *Proxy File* is for, between 0 and 1, excluded, 0.5 by
default) must be the render scale: otherwise the render fails (see :ref:`cl-exit-status`).
:func:`render()<NatronEngine.App.render>` never sets the *Proxy Scale*: the script sets it, as
above. The Write plug-ins that come with Natron (WriteOIIO, WritePNG, WriteFFmpeg...) write the
images at the render scale, to their *Proxy File*; a movie is written at the scale of the whole
render. The :option:`--render-scale` and :option:`--proxy-file` options of NatronRenderer do the
same for the renders of the command line.

.. versionchanged:: 2.6
    The *renderScale* parameter. An *effect* that is not a Write or DiskCache node is refused, in this form and
    in the list form below; before, this form rendered the frames of another node and wrote nothing, and both
    forms accepted a Viewer or the Output node of a group.

This is a blocking function only in background mode.
A blocking render means that this function returns only when the render finishes (from failure or success).

The *effect* must be a Write node or a DiskCache node: for another node, a Viewer or the Output node of
a group included, this function prints "Invalid write node" and renders nothing.


.. method:: App.render(tasks)
    :noindex:


    :param tasks: :class:`list`

This function takes a list of tuples (or of other sequences, such as lists) of the form
*(effect,firstFrame,lastFrame[,frameStep[,renderScale]])*.
The *frameStep* is optional in the tuple and if not set will default to the value of the
**Frame Increment** parameter in the Write node. The *renderScale* is optional too, 1 by default (see
above); an invalid one raises :class:`ValueError`, and then no task is rendered.
A task whose first item is not an :class:`Effect<NatronEngine.Effect>`, or whose frames or render scale are not
numbers, raises :class:`TypeError`.
A task whose *effect* is not a Write or DiskCache node prints "Invalid write node", and then no task is
rendered.

This is an overloaded function. Same as :func:`render(effect,firstFrame,lastFrame,frameStep)<NatronEngine.App.render>`
but all *tasks* will be rendered concurrently.

This function is called when rendering a script in background mode with
multiple writers.

This is a blocking call only in background mode.



.. method:: App.timelineGetLeftBound()


    :rtype: :class:`int`

Returns the *left bound* of the timeline, that is, the first member of the project's frame-range parameter.
To change it, set the project's frame-range parameter: ``app.getProjectParam("frameRange").set(first, last)``.




.. method:: App.timelineGetRightBound()


    :rtype: :class:`int`


Returns the *right bound* of the timeline, that is, the second member of the project's frame-range parameter.
To change it, set the project's frame-range parameter: ``app.getProjectParam("frameRange").set(first, last)``.



.. method:: App.upgradeAllNodes([group=None])

    :param group: :class:`Group<NatronEngine.Group>`
    :rtype: :class:`list` of :class:`NodeUpgradeReport<NatronEngine.NodeUpgradeReport>`

    Upgrades each node of *group* (the project if it is None), and of the Groups inside it, whose plug-in has a
    later major version installed, as :func:`Effect.upgradeToLatestVersion()<NatronEngine.Effect.upgradeToLatestVersion>`
    does, and returns one report per such node, in the order of the nodes: the nodes that can't be upgraded (a
    Read or Write node whose decoder or encoder has a later version, a multi-instance tracker of Natron 2.0) are
    reported too, with the reason. PyPlugs are upgraded to the latest installed version of the PyPlug. The nodes
    inside a PyPlug, which the PyPlug makes, are neither upgraded nor listed. The list is empty if every node has the
    latest version. NatronRenderer's ``--upgrade-nodes`` option does the same on a project and saves it (see
    :ref:`natronExec`).

    It must be called from the main thread, and it can't be undone: it raises a :class:`RuntimeError` while an undo
    group is open (:func:`App.beginUndoGroup()<NatronEngine.App.beginUndoGroup>`).

    Example::

        for report in app.upgradeAllNodes():
            print(report.getDescription())

    .. versionadded:: 2.6


.. method:: App.timelineGetTime()


    :rtype: :class:`int`

Get the timeline's current time.
In Natron there's only a single internal timeline and all Viewers are synchronised on that
timeline. If the user seeks a specific frames, then all Viewers will render that frame.


.. method:: App.timelineSetTime(frame)

    :param frame: :class:`int`

Moves the current time of the timeline to *frame*, as a seek in the timeline does: in the GUI,
the Viewers render that frame. This also works in background mode, e.g. before reading
parameter values or evaluating expressions at the current time.
The frame may be outside the timeline bounds (see :meth:`timelineGetLeftBound<NatronEngine.App.timelineGetLeftBound>`).

Example::

    app.timelineSetTime(10)
    print(app.timelineGetTime())  # 10
    print(app.Blur1.size.get())   # the value at frame 10

.. versionadded:: 2.6



.. method:: App.writeToScriptEditor(message)

    :param message: :class:`str`

Writes the given *message* to the Script Editor panel of Natron. This can be useful to
inform the user of various information, warnings or errors.

The *message* is shown as written, as the output of :func:`print()` is: its line breaks and spaces
are kept, and text that looks like HTML, such as ``"<b>Done</b>"``, is not interpreted. Without a user
interface (NatronRenderer), the *message* is written to the standard output.

.. versionchanged:: 2.6
   The *message* is shown as written. Before, a message that Qt took for rich text (one whose first
   ``<`` opened an HTML tag) was shown as HTML.


.. method:: App.saveProject(filename[, format=NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatNone])

    :param filename: :class:`str`
    :param format: :class:`ProjectFileFormatEnum<NatronEngine.Natron.ProjectFileFormatEnum>`
    :rtype: :class:`bool`

    Saves the current project under the current project name. If the project has
    never been saved so far, this function e saves the project to the file indicated by the *filename*
    parameter. In GUI mode, if *filename* is empty, it asks the user where to save the project in GUI
    mode.

    *format* is the format of the file, see :meth:`getProjectFormat<NatronEngine.App.getProjectFormat>`. With
    *eProjectFileFormatNone* (the default), the file name gives it: a *.py* file is saved as a Python
    project (see :ref:`pythonProjects`); a *.ntp* file in the format of the project if it is text or
    binary, else in the format of the "Save projects as binary by default" preference (binary by
    default, also in NatronRenderer and natron-python); another name in the format of the project, or
    the preference for a project that was never saved. Any other *format* is used as it is (the
    extension is not changed). The format of the file becomes the format of the project.
    In GUI mode, when *filename* is empty and the project was never saved, the save dialog is shown:
    *format* is the default of its "File format" choice, and the user's choice is used.

    A Python project (see :ref:`pythonProjects`) is saved only from the main thread: from another
    thread (a render callback, a Python thread), nothing is saved and it returns *False*. The other
    formats are saved from any thread; in GUI mode, from another thread, the save dialog is not shown:
    a project that was never saved is saved only with a *filename*, else it returns *False*.

    This function returns *True* if it saved successfully, *False* otherwise.

    .. versionchanged:: 2.6
       The *format* parameter. Projects are saved in the binary format by default. In GUI mode, from
       another thread, a project that was never saved is not saved without a *filename*.

.. method:: App.saveProjectAs(filename[, format=NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatNone])

    :param filename: :class:`str`
    :param format: :class:`ProjectFileFormatEnum<NatronEngine.Natron.ProjectFileFormatEnum>`
    :rtype: :class:`bool`

    Save the project under the given *filename*.
    In GUI mode, if *filename* is empty, it prompts the user where to save the project.

    *format* is the format of the file, as in :meth:`saveProject<NatronEngine.App.saveProject>` (with
    *eProjectFileFormatNone*, the file name gives it: ``app.saveProjectAs("comp.py")`` saves a Python
    project): it becomes the format of the project. In GUI mode, a name that doesn't end in *.ntp* gets
    that extension, unless the file is saved as a Python project.
    To write a file that a text tool can read, use
    *NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText*. Natron 2.5 and earlier cannot
    open the projects saved by Natron 2.6, in any format.
    A Python project is saved only from the main thread, as in :meth:`saveProject<NatronEngine.App.saveProject>`.

    This function returns *True* if it saved successfully, *False* otherwise.

    .. versionchanged:: 2.6
       The *format* parameter. Projects are saved in the binary format by default.


.. method:: App.saveProjectAsPython(filename)

    :param filename: :class:`str`
    :rtype: :class:`bool`

    Saves a copy of the project to *filename* as a Python script: it doesn't change the project (its
    name, format and modified state), as :meth:`saveProjectCopy<NatronEngine.App.saveProjectCopy>`.
    *filename* must have the *.py* extension, the only one with which a Python project is loaded: with
    another one, nothing is saved and it returns *False*.
    Project variables in *filename*, such as ``[Project]``, are expanded, as in
    :meth:`saveProject<NatronEngine.App.saveProject>`.
    It is saved only from the main thread, as in :meth:`saveProject<NatronEngine.App.saveProject>`.
    It returns *True* if it saved successfully, *False* otherwise.

    The format, how to open such a file, and what it doesn't save are described in :ref:`pythonProjects`.

    .. versionadded:: 2.6

.. method:: App.saveTempProject(filename[, format=NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatNone])

    :param filename: :class:`str`
    :param format: :class:`ProjectFileFormatEnum<NatronEngine.Natron.ProjectFileFormatEnum>`
    :rtype: :class:`bool`

    Same as :meth:`saveProjectCopy<NatronEngine.App.saveProjectCopy>`, kept for compatibility: a copy
    as a Python project is saved only from the main thread.

    .. versionchanged:: 2.6
       The *format* parameter. Project variables in *filename*, such as ``[Project]``, are expanded.

.. method:: App.saveProjectCopy(filename[, format=NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatNone])

    :param filename: :class:`str`
    :param format: :class:`ProjectFileFormatEnum<NatronEngine.Natron.ProjectFileFormatEnum>`
    :rtype: :class:`bool`

    Saves a copy of the project to the given *filename* without updating project properties
    such as the project path, last save time etc...
    *format* is the format of the copy: with *eProjectFileFormatNone*, the file name gives it, as in
    :meth:`saveProject<NatronEngine.App.saveProject>`. It doesn't change the format of the project.
    Project variables in *filename*, such as ``[Project]``, are expanded, as in
    :meth:`saveProject<NatronEngine.App.saveProject>`.
    The file paths in the copy go through the ``[Project]`` of the copy, the folder it is saved in,
    which is the ``[Project]`` it has when it is opened: a file of the project that is not in that
    folder is saved by its full path, so that the copy finds the same files as the project.
    A copy as a Python project is saved only from the main thread, as in
    :meth:`saveProject<NatronEngine.App.saveProject>`.
    This function returns *True* if it saved successfully, *False* otherwise.

    .. versionadded:: 2.6

.. method:: App.getProjectFormat()

    :rtype: :class:`ProjectFileFormatEnum<NatronEngine.Natron.ProjectFileFormatEnum>`

    Returns the format of the project file: the format of the file it was loaded from, or of the
    file it was last saved to. *eProjectFileFormatNone* for a project that was never saved.
    A project restored from an auto-save (auto-saves are always binary) has the format of the
    project that was auto-saved.

    Text and binary project files have the *.ntp* extension, Python ones *.py*; the format is
    detected when a project is loaded:

    - *eProjectFileFormatText*: XML text, human-readable and diffable.
    - *eProjectFileFormatBinary*: a portable binary format (the same file loads on every operating
      system and processor), faster to load and save, and smaller. Needs Natron 2.6 or later.
    - *eProjectFileFormatPython*: a *.py* script that rebuilds the project, see
      :meth:`saveProjectAsPython<NatronEngine.App.saveProjectAsPython>`. Needs Natron 2.6 or later.
      A save in this format to a name without the *.py* extension fails, and a file of another
      extension whose content is a Python project is not loaded.

    .. versionadded:: 2.6

.. method:: App.setProjectFormat(format)

    :param format: :class:`ProjectFileFormatEnum<NatronEngine.Natron.ProjectFileFormatEnum>`

    Sets the format of the next saves of the project (see :meth:`getProjectFormat<NatronEngine.App.getProjectFormat>`).

    .. versionadded:: 2.6

.. method:: App.getProjectCreationTime()

    :rtype: :class:`int`

    Returns the time the project was created (a new project, when Natron starts or after
    :meth:`resetProject<NatronEngine.App.resetProject>`), in milliseconds since
    1970-01-01T00:00:00 UTC, which its saves keep. The keys of the cached images of the nodes
    include it, so that two projects with the same nodes don't share images.

    .. versionadded:: 2.6

.. method:: App.setProjectCreationTime(msecsSinceEpoch[, cacheIDTag=0])

    :param msecsSinceEpoch: :class:`int`
    :param cacheIDTag: :class:`int`

    Sets the creation time of the project, in milliseconds since 1970-01-01T00:00:00 UTC (see
    :meth:`getProjectCreationTime<NatronEngine.App.getProjectCreationTime>`), and its cache ID tag,
    a number from 0 to 2\ :sup:`32`-1 that the Natron process which created the project drew at
    random, so that two projects created in the same millisecond by two processes don't share images
    (0 when it is not given, as in a *.ntp* file saved by Natron 2.5). The keys of the cached images
    of the nodes include both. A project saved as a Python script sets the saved ones with its other
    settings, before it makes its nodes, as a *.ntp* file restores them, and ends with the keys of
    the nodes (:meth:`Effect.setCacheKeys()<NatronEngine.Effect.setCacheKeys>`): reopening the
    project then reuses the images that its nodes left in the disk and viewer caches. The cache IDs
    of the nodes start with a prefix made from the creation time and the tag: a node made before it
    is set keeps a cache ID with the old prefix, which the next load of the project replaces (a
    Python project load replaces it at its end). Raises a RuntimeError if it is called from another
    thread than the main thread.

    .. versionadded:: 2.6

.. method:: App.setProjectSettingsDigest(settingsDigest)

    :param settingsDigest: :class:`int`

    Sets the digest of the values of the project settings that the expressions of the nodes read
    (such as the frame range), as the project was saved. The keys of the cached images of a node
    don't include the project settings: a node that reads a setting that is not the saved one gets
    a new parameters age, and new images, as a change of that setting gives it. A project saved as
    a Python script calls it after the keys of its nodes
    (:meth:`Effect.setCacheKeys()<NatronEngine.Effect.setCacheKeys>`), when a node reads a project
    setting; a project written by hand doesn't need it. Raises a RuntimeError if it is called from
    another thread than the main thread.

    .. versionadded:: 2.6

.. method:: App.projectFileHasGuiData()

    :rtype: :class:`bool`

    Returns whether the project file this project was loaded from has GUI data: node positions,
    colours and sizes, Viewer nodes, viewer settings, the window layout... A project saved by the
    Natron GUI has them. In a Python project (see :ref:`pythonProjects`), the GUI data are the
    calls that set the position, size or colour of a node, and the Viewer nodes. *False* for a new
    project. It describes the file that was loaded: saving the project doesn't change it.

    NatronRenderer and ``Natron -b`` have no Viewer nodes, viewer settings or window layout, but
    they keep those of a *.ntp* file, with the positions, sizes and colours of the nodes (also those
    set by :meth:`Effect.setPosition()<NatronEngine.Effect.setPosition>`,
    :meth:`Effect.setSize()<NatronEngine.Effect.setSize>` and
    :meth:`Effect.setColor()<NatronEngine.Effect.setColor>`), and save them back. A Python project
    saved by them has the positions, sizes and colours, and the Viewer nodes of a *.ntp* file that
    they loaded, and those of a Python project, which they keep without creating them (see
    :meth:`Group.setViewerWithoutGui()<NatronEngine.Group.setViewerWithoutGui>`; the Python format
    never has viewer settings or a window layout). The window layout of a project saved by Natron
    1.x is not saved back. The nodes inside a PyPlug instance are placed by the PyPlug: their
    positions are not GUI data. Since they read the GUI data, they can't load a project whose GUI
    data are damaged, or were saved by a more recent version of Natron, as with the GUI.

    .. versionadded:: 2.6

.. method:: App.projectLoadedWithErrors()

    :rtype: :class:`bool`

    Returns whether something in the project file was not loaded, so that saving the project would
    lose it: a node that can't be created, e.g. because its plug-in is missing (also inside a
    Group) and the load deleted it (a placeholder node loses nothing), a connection to an input that the node doesn't have, a link to a master node that
    doesn't exist, a PyPlug that can't be found or imported (its node is loaded as a Group with
    the nodes saved in the project, and would be saved as a plain Group), or an error that stopped
    the load. The error log lists them.
    :meth:`loadProject<NatronEngine.App.loadProject>` returns the project in that case too, except
    after an error that stopped the load.
    Warnings where nothing is lost, such as a node created with another major version of its
    plug-in, don't make it *True*, even when they open the error log.
    *False* for a new project. It describes the file that was loaded: saving the project doesn't
    change it. It is already set when the ``afterProjectLoad`` callback runs.

    .. versionadded:: 2.6


.. method:: App.loadProject(filename[, missingPlugins])

    :param filename: :class:`str`
    :param missingPlugins: :attr:`Natron.MissingPluginsActionEnum<NatronEngine.Natron.MissingPluginsActionEnum>`
    :rtype: :class:`App<NatronEngine.App>`

    Loads the project indicated by *filename*: a *.ntp* file, or a project saved as a Python script
    (see :ref:`pythonProjects`).
    In GUI mode, this will open a new window only if the current window has modifications.
    In background mode this will close the current project of this :class:`App<NatronEngine.App>`
    and open the project indicated by *filename* in it.
    This function returns the :class:`App<NatronEngine.App>` object upon success, *None* otherwise:
    the object that Natron declared as *app1*, *app2*... for the project (a
    :class:`GuiApp<NatronGui.GuiApp>` in the GUI), as
    :func:`natron.getInstance()<NatronEngine.PyCoreApplication.getInstance>` returns.

    *missingPlugins* says what to do with the nodes of a *.ntp* project whose plug-in is missing
    or unsupported on this machine: fail (the load fails, and the error lists them), delete them,
    or replace each one with a placeholder node (see
    :attr:`Natron.MissingPluginsActionEnum<NatronEngine.Natron.MissingPluginsActionEnum>`).
    Without it, the :option:`--missing-plugins` option of the command line says; if it wasn't
    given, the load fails in background mode, and Natron asks with a dialog in GUI mode.

    It must be called from the main thread: in a render callback or a Python thread, it raises
    :class:`RuntimeError`.

    .. versionchanged:: 2.6
       The *missingPlugins* argument. Before, such a project was loaded without these nodes.
       Raises :class:`RuntimeError` off the main thread. Before, it ran on the calling thread.


.. method:: App.resetProject()

    :rtype: :class:`bool`

    Attempts to close the current project, without wiping the window.
    In GUI mode, the user is first prompted to save their changes and can abort the
    reset, in which case this function will return *False*.
    In background mode this function always succeeds, hence always returns *True*.
    The timeline goes back to the first frame of the new project. A project loaded afterwards
    starts at the frame it was saved at.

    It must be called from the main thread: in a render callback or a Python thread, it raises
    :class:`RuntimeError`.

    .. versionchanged:: 2.6
       The timeline goes back to the first frame. Before, it stayed at the frame of the closed project.
       Raises :class:`RuntimeError` off the main thread. Before, it ran on the calling thread.

.. method:: App.closeProject()

    :rtype: :class:`bool`

    Same as :func:`resetProject()<NatronEngine.App.resetProject>` except that the
    window will close in GUI mode.
    Also, if this is the last :class:`App<NatronEngine.App>` alive, Natron will close.
    In GUI mode, the window closes once the script returns to the event loop: in the meantime,
    the project is being closed, and :func:`createNode()<NatronEngine.App.createNode>` returns
    *None*, and :func:`natron.getNumInstances()<NatronEngine.PyCoreApplication.getNumInstances>`
    still counts it. A script should not use this :class:`App<NatronEngine.App>` after this call:
    in the meantime, :func:`closeProject()<NatronEngine.App.closeProject>` returns *True* and
    :func:`resetProject()<NatronEngine.App.resetProject>` returns *False*, without asking again
    to save the changes.

    It must be called from the main thread: in a render callback or a Python thread, it raises
    :class:`RuntimeError`.

    .. versionchanged:: 2.6
       Raises :class:`RuntimeError` off the main thread. Before, it ran on the calling thread.

.. method:: App.newProject()

    :rtype: :class:`App<NatronEngine.App>`

    Creates a new :class:`App<NatronEngine.App>`. In GUI mode, this will open a new window.
    Upon success, the :class:`App<NatronEngine.App>` object is returned, otherwise *None*
    is returned: the object that Natron declared as *app2*, *app3*... for the new project (a
    :class:`GuiApp<NatronGui.GuiApp>` in the GUI), as
    :func:`natron.getInstance()<NatronEngine.PyCoreApplication.getInstance>` returns.

    It must be called from the main thread: in a render callback or a Python thread, it raises
    :class:`RuntimeError`.

    .. versionchanged:: 2.6
       Raises :class:`RuntimeError` off the main thread. Before, it ran on the calling thread.

.. method:: App.undo()

    Undoes the last command of the undo stack of the node graph: node creations, deletions,
    connections and moves, and the undo groups (see below), whatever widget has the focus. *Edit >
    Undo* undoes the last command of the panel or graph used last instead, which may be a parameter
    change in a settings panel. Does nothing if there is nothing to undo, and in background mode,
    where there is no undo stack. Raises :class:`RuntimeError` when not called from the main thread
    (e.g. from a render callback); so do the other undo functions.

    Edits made from Python (e.g. :meth:`Param.setValue()<NatronEngine.IntParam.setValue>` or
    :meth:`createNode()<NatronEngine.App.createNode>`) are only undoable inside an undo group (see
    :meth:`undoGroup()<NatronEngine.App.undoGroup>`).

    .. versionadded:: 2.6

.. method:: App.redo()

    Redoes the last undone command of the node graph's undo stack (see
    :meth:`undo()<NatronEngine.App.undo>`). Does nothing if there is nothing to redo, and in background
    mode.

    .. versionadded:: 2.6

.. method:: App.canUndo()

    :rtype: :class:`bool`

    Returns whether :meth:`undo()<NatronEngine.App.undo>` would undo something. Always *False* in
    background mode.

    .. versionadded:: 2.6

.. method:: App.canRedo()

    :rtype: :class:`bool`

    Returns whether :meth:`redo()<NatronEngine.App.redo>` would redo something. Always *False* in
    background mode.

    .. versionadded:: 2.6

.. method:: App.getUndoHistory()

    :rtype: :class:`sequence`

    Returns the texts of the commands of the node graph's undo stack, oldest first, as in the undo history
    (e.g. ``['Delete node', 'Paste node']``). Commands at an index greater than or equal to
    :meth:`getUndoIndex()<NatronEngine.App.getUndoIndex>` were undone and can be redone. Returns an empty
    list in background mode.

    .. versionadded:: 2.6

.. method:: App.getUndoIndex()

    :rtype: :class:`int`

    Returns the number of commands of :meth:`getUndoHistory()<NatronEngine.App.getUndoHistory>` that are
    done: :meth:`undo()<NatronEngine.App.undo>` undoes the command just before this index, and
    :meth:`redo()<NatronEngine.App.redo>` redoes the one at this index. Returns 0 in background mode.

    .. versionadded:: 2.6

.. method:: App.waitForRenders([timeout=-1.0])

    :param timeout: :class:`float`
    :rtype: :class:`bool`

    Waits until no render runs or is queued, in any project: the viewers, the Write nodes and the node
    previews. In the user interface, the events (except the user input) are processed while waiting,
    until the results of the renders are displayed: there it waits until no render has run for 200
    ms, so a call takes at least 200 ms. Returns *True*, or *False* if *timeout* seconds elapsed first
    (no limit if *timeout* is negative). Must be called from the main thread (e.g. a script, a callback or a
    PyPanel), not from a render callback.

    For example, a button callback that changes a parameter, then reads the result of the render::

        transform.getParam("translate").set(100, 50)
        app.getViewer("Viewer1").renderCurrentFrame()
        if app.waitForRenders(30):
            print(app.getViewer("Viewer1").getPixel(960, 540))

    .. versionadded:: 2.6

.. method:: App.undoGroup(text)

    :param text: :class:`str`
    :rtype: :class:`UndoGroup<NatronEngine.UndoGroup>`

    Makes the edits of a block of Python code one undo step named *text*, used as::

        with app.undoGroup("Bake"):
            blur = app.createNode("net.sf.cimg.CImgBlur")
            blur.connectInput(0, app.Read1)
            blur.getParam("size").setValue(10, 0)
            app.Viewer1.connectInput(0, blur)

    *Edit > Undo* (or :meth:`undo()<NatronEngine.App.undo>`) then removes the Blur node and restores the
    connection of the viewer in one step. Outside an undo group, the edits made from Python are not
    undoable, as before. This is how a PyPlug button callback or a tool makes its edits one undo step.

    The group records the parameter changes (values, keyframes, expressions, links and aliases, defaults
    restored),
    the nodes created (:meth:`createNode()<NatronEngine.App.createNode>`,
    :meth:`createReader()<NatronEngine.App.createReader>`, :meth:`createWriter()<NatronEngine.App.createWriter>`),
    deleted (:meth:`Effect.destroy()<NatronEngine.Effect.destroy>`) and connected or disconnected
    (:meth:`Effect.connectInput()<NatronEngine.Effect.connectInput>`,
    :meth:`Effect.disconnectInput()<NatronEngine.Effect.disconnectInput>`). A node deleted in a group is
    kept until the undo step is discarded, so that undo can restore it.

    Groups nest: only the outermost one makes an undo step. The group ends when the block ends, also when
    it raises an exception (the edits made until then are the undo step). The undo step is on the undo
    stack of the node graph. A group that a callback makes during the user's edit in a node graph (the
    *onInputChanged* callback of a node that the user connects, for example) is part of that edit's undo
    step, on the undo stack of that graph (a Group's graph has its own): one undo undoes the edit, then the
    group. A group made during an edit in a settings panel, the Curve Editor or the Dope Sheet is a step of
    its own on the stack of the node graph, while the edit is on the stack of its panel. In background mode
    (NatronRenderer), where there is no undo stack, it does nothing.

    Undoing restores, for each parameter, its values, keyframes, expressions and links as they were
    before the group, unless the parameter was changed after the group (e.g. in its settings panel, whose
    undo stack is another one): it then keeps its value. Likewise for the connections: undoing restores
    the inputs that the group connected or disconnected, unless one was changed after the group, and
    keeps the other inputs of the node as they are. Redo does the same the other way round.

    Not recorded: the changes that a plug-in makes by itself in reaction to an edit (e.g. a Read node's
    format after its file name changes), which happen again or not when the edit is undone or redone;
    the label, position and colour of the nodes (:meth:`Effect.setLabel()<NatronEngine.Effect.setLabel>`,
    ``setPosition()``, ``setColor()``); the edits that
    :meth:`Effect.destroyLater()<NatronEngine.Effect.destroyLater>` and the other *Later()* functions of
    :class:`Effect<NatronEngine.Effect>` queue to the main thread, and those of the callbacks that these
    edits run, which can make their own undo step in a group of their own (see
    :class:`Effect<NatronEngine.Effect>`). A *Later()* function that the script calls in its
    group is queued, and so not recorded, when other queued edits wait or, for *destroyLater()*, while a
    render callback of the node runs; the script cannot tell beforehand, so in a group it calls the
    function that the *Later()* one stands for (:meth:`Effect.destroy()<NatronEngine.Effect.destroy>`,
    :meth:`Effect.connectInput()<NatronEngine.Effect.connectInput>`...). A node deleted in a group keeps
    its script name taken, so a node created afterwards with the same name gets another one, as after a
    deletion in the node graph.

    A group that a script leaves open (a :meth:`beginUndoGroup()<NatronEngine.App.beginUndoGroup>`
    without :meth:`endUndoGroup()<NatronEngine.App.endUndoGroup>`) is ended, with a warning, when the
    Script Editor script or the GUI test that started it ends, or the queued edit whose callback began it,
    and dropped when the project is closed. :meth:`undo()<NatronEngine.App.undo>` and
    :meth:`redo()<NatronEngine.App.redo>` raise :class:`RuntimeError` while a group is open, also in a
    callback that a queued edit runs while the script's group is open, and the undo group functions raise
    it when not called from the main thread.

    .. versionadded:: 2.6

.. method:: App.beginUndoGroup(text)

    :param text: :class:`str`

    Starts an undo group, as entering ``with app.undoGroup(text):`` does: prefer the ``with`` statement,
    which also ends the group on an exception. Every call must be followed by a call to
    :meth:`endUndoGroup()<NatronEngine.App.endUndoGroup>`.

    .. versionadded:: 2.6

.. method:: App.endUndoGroup()

    Ends the undo group started by the last :meth:`beginUndoGroup()<NatronEngine.App.beginUndoGroup>`.
    Raises :class:`RuntimeError` if no group is open.

    .. versionadded:: 2.6
