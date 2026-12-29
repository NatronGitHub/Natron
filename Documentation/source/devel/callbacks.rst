.. _callbacks:

Using Callbacks
===============

*Callbacks* are functions that are executed after or before a certain event in Natron.
They are Python-defined methods that you declare yourself and then register to Natron
in a different manner for each callback.

This document describes the signature that your different callbacks must have in order
to work for each event. Natron checks the **names** of the arguments, not only their number:
``def cb(thisParam, thisNode, thisGroup, app, userEdited)`` works as a param changed callback,
but ``def cb(p, n, g, a, u)`` is rejected, and an error is printed in the Script Editor.

.. warning::

    Note that callbacks will be called in background and GUI modes, hence you should
    wrap all GUI code by the following condition::

        if not NatronEngine.natron.isBackground():
            #...do gui stuff

.. _callbacksTable:

Summary of the callbacks
------------------------

The callbacks are string parameters that hold the name of a Python function. The table
lists, for each callback, the script name of that parameter, where it is set, and the exact
signature of the function. The sections below describe each callback.

Write the name of the function, or a dotted name such as ``myModule.myCallback``. Natron
calls only such a name when the text comes from a file saved by Natron 2.6 or later (a
project, an auto-save, a copy of nodes or a preset), or when it is set while a Python project
or a PyPlug exported by Natron 2.6 or later runs (the PyPlug's script, the
``createInstanceExt`` function of its extension module, and the callbacks that run
meanwhile): any other text is not run, and the Script Editor reports that it is not a
function name. Natron 2.5 evaluated the text, so that an expression that gives a function,
such as ``handlers['cb']``, also worked. The files of Natron 2.5 and older, the PyPlugs
written by hand, and the texts set in the settings panel or by other Python scripts still
work that way, also in a duplicated node, until the node is saved by Natron 2.6 or later and
loaded again (in a project, an auto-save, a copy of the node pasted with Ctrl+V, or a
preset): give the function a name to keep it working.

.. list-table::
   :header-rows: 1
   :widths: 22 33 45

   * - Callback (script name)
     - Where to set it
     - Signature
   * - ``onParamChanged``
     - *Node* tab of any node
     - ``callback(thisParam, thisNode, thisGroup, app, userEdited)``
   * - ``onInputChanged``
     - *Node* tab of any node
     - ``callback(inputIndex, thisNode, thisGroup, app)``
   * - ``afterNodeCreated``
     - *Python* tab of the Project Settings; *Node* tab of a Group or PyPlug; default for new
       projects: ``defOnNodeCreated`` in the Preferences
     - ``callback(thisNode, app, userEdited)``
   * - ``beforeNodeRemoval``
     - Same as afterNodeCreated; default: ``defOnNodeDelete``
     - ``callback(thisNode, app)``
   * - ``beforeRender``
     - *Node* tab of a Write node
     - ``callback(thisNode, app)``
   * - ``beforeFrameRender``
     - *Node* tab of a Write node
     - ``callback(frame, thisNode, app)``
   * - ``afterFrameRender``
     - *Node* tab of a Write node
     - ``callback(frame, thisNode, app)``
   * - ``afterRender``
     - *Node* tab of a Write node
     - ``callback(aborted, thisNode, app)``
   * - ``afterProjectLoad``
     - *Python* tab of the Project Settings; default: ``defOnProjectLoaded``
     - ``callback(app)``
   * - ``beforeProjectSave``
     - *Python* tab of the Project Settings; default: ``defOnProjectSave``
     - ``callback(filename, app, autoSave)``, returns the file name to save to
   * - ``beforeProjectClose``
     - *Python* tab of the Project Settings; default: ``defOnProjectClose``
     - ``callback(app)``
   * - ``afterProjectCreated``
     - *Python* tab of the Preferences
     - ``callback(app)``
   * - param changed of a panel or dialog
     - ``setParamChangedCallback()`` of a :ref:`PyPanel<pypanel>` or :ref:`PyModalDialog<pyModalDialog>`
     - ``callback(paramName, app, userEdited)``

From Python, set a callback parameter like any string parameter, e.g.
``app.Blur1.onParamChanged.set("myCallback")``, ``app.afterProjectLoad.set("myCallback")`` or
``NatronEngine.natron.getSettings().getParam("afterProjectCreated").set("myCallback")``.

An exception raised in a render callback (*beforeRender*, *beforeFrameRender*, *afterFrameRender* or
*afterRender*), or a wrong signature of one of them, makes the render fail (NatronRenderer then exits
with status 1). The frames that *afterRender* follows are already written, and stay. Errors in the
other callbacks are printed in the Script Editor (see :ref:`debuggingPython`).

Callback persistence
--------------------

If you want your callback to persist 2 runs of Natron; it is necessary that you define it
in a script that is loaded by Natron, that is, either the **init.py** script (or **initGui.py** if you want it only available in GUI mode)
or the script of a Python group plug-in (or its extension script, see :ref:`here<pyplugWriting-ext>`).
See :ref:`this section<startupScripts>` for more infos.

Here is the list of the different callbacks:

The param changed callback
--------------------------

This function is called every times the value of a :ref:`parameter<Param>` changes.
This callback is available for all objects that can hold parameters,namely:

- :ref:`Effect<Effect>`
- :ref:`PyPanel<pypanel>`
- :ref:`PyModalDialog<pyModalDialog>`


The signature of the callback used on the :ref:`Effect<Effect>` is::

    callback(thisParam, thisNode, thisGroup, app, userEdited)

- **thisParam** : This is a :ref:`Param<Param>` pointing to the parameter which just had its value changed.
- **thisNode** : This is a :ref:`Effect<Effect>` pointing to the effect holding **thisParam**
- **thisGroup** : This is a :ref:`Effect<Effect>` pointing to the group  holding **thisNode** or **app** otherwise if the node is in the main node-graph.
- **app** : This variable will be set so it points to the correct :ref:`application instance<App>`.
- **userEdited** : This indicates whether or not the parameter change is due to user interaction (i.e: because the user changed
  the value by theirself) or due to another parameter changing the value of the parameter
  via a derivative of the :func:`setValue(value)<NatronEngine.DoubleParam.setValue>` function.

The callback is called for every parameter of the node, including the buttons, and also for the
changes made by scripts and by the callback itself: test
``thisParam.getScriptName()`` first, and ``userEdited`` if only the user's changes matter. A
callback that sets the value of the parameter that triggered it is called again. It is not called
when only the current frame changes, even if the parameter is animated. For a group or a PyPlug,
the callback set on the group is called for the parameters of the group, not for those of the
nodes inside it (see :ref:`pyplugWriting-ext` for an example).

When a project loads, the callback is not called for the values that it loads, except on the nodes
that the script of a PyPlug makes: their values differ from those that their plug-in was created
with, and the callback of such a node is called once the project is loaded for each parameter of
its plug-in whose value differs, with ``userEdited`` false.

For the *parameter changed callback* of :ref:`PyPanel<pypanel>` and :ref:`PyModalDialog<pyModalDialog>`, the signature of the callback function is::

    callback(paramName, app, userEdited)

- **paramName** indicating the :ref:`script-name<autoVar>` of the parameter which just had its value changed.
- **app** : This variable will be set so it points to the correct :ref:`application instance<App>`.
- **userEdited** : This indicates whether or not the parameter change is due to user interaction (i.e: because the user changed the value by theirself) or due to another parameter changing the value of the parameter via a derivative of the :func:`setValue(value)<NatronEngine.DoubleParam.setValue>` function.

.. note::

    The difference between the callbacks on  :ref:`PyPanel<pypanel>` and :ref:`PyModalDialog<pyModalDialog>` and
    :ref:`Effect<Effect>` is due to technical reasons: mainly because the parameters of the
    :ref:`PyPanel<pypanel>` class and :ref:`PyModalDialog<pyModalDialog>` are not declared
    as attributes of the object.


.. mermaid::
   :alt: When the user edits a parameter, or a script calls setValue, the parameter notifies
         its node (EffectInstance::onKnobValueChanged_public). For an OpenFX plug-in, Natron
         first sends the kOfxActionInstanceChanged action to the plug-in. Then, unless the change
         only comes from a time change, Natron reads the name of the node's onParamChanged
         function, checks the names of its arguments, and calls it with thisParam, thisNode,
         thisGroup, app and userEdited. Errors are printed in the Script Editor.
   :caption: How a parameter change reaches the onParamChanged callback.

   sequenceDiagram
       actor User
       participant Param as Parameter (knob)
       participant Node as Node (EffectInstance)
       participant Plugin as OpenFX plug-in
       participant Py as Python callback
       User->>Param: edit in the settings panel,<br/>or Param.setValue() from a script
       Param->>Node: onKnobValueChanged_public()
       Node->>Plugin: kOfxActionInstanceChanged<br/>(OpenFX nodes only)
       Note over Node: stop here if the change<br/>is only a time change
       Node->>Node: check the argument names<br/>of the onParamChanged function
       Node->>Py: cb(thisParam, thisNode, thisGroup, app, userEdited)
       Py-->>Node: errors are printed in the Script Editor

A param changed callback runs in the main thread, also for a value set on another thread, such as a
render callback or a Python thread: the value is set at once, and the callback runs later, on the main
thread, after the outermost :meth:`beginChanges()<NatronEngine.Effect.beginChanges>` bracket on that node
has ended, whichever thread opened it, so the parameters that it sets are not updated yet when the setValue()
call on the other thread returns. During a render that the main thread waits for (NatronRenderer,
:meth:`app.render()<NatronEngine.App.render>`), it runs while the render goes on, and all of them have run
when the render returns, unless the script that started the render has a bracket open on that node: then they
run when that script ends its bracket. Since it runs in the main thread, it can wait for a render that it started and
read its result: see :ref:`pyplugWriting-renderReadBack` for
:meth:`app.waitForRenders()<NatronEngine.App.waitForRenders>` and the viewer functions. The
*afterFrameRender* callback runs in a render thread: these functions raise :class:`RuntimeError` there
(see :ref:`callbacks-threads`).
A callback that edits the graph (e.g. a button that creates nodes) can make its edits one undo step with
``with app.undoGroup("text"):``, see :meth:`app.undoGroup()<NatronEngine.App.undoGroup>`.

Registering the param changed callback
----------------------------------------

To register the param changed callback of an :ref:`Effect<Effect>`, you can do so in
the settings panel of the node, in the "Node" tab, by entering the name of your Python function:

.. figure:: settingsPanelParamChangedCB.png
    :width: 400px
    :align: center

You can also set the callback directly from the script: The callback is just another :ref:`parameter<Param>`
of the node, on which you can call :func:`setValue(value)<NatronEngine.StringParamBase.setValue>` to set the name of the callback

::

    def myBlurCallback(thisParam, thisNode, thisGroup, app, userEdited):
        ...

    app.Blur1.onParamChanged.set("myBlurCallback")

.. note::

    If the callback is defined in a separate python file, such as the python script of a
    python group plug-in, then do not forget the module prefix, e.g.::

        app.MyPlugin1.Blur1.onParamChanged.set("MyPlugin.myBlurCallback")

Example
^^^^^^^^
::

    # This simple callback just prints a string when the "size" parameter of the Blur
    # node changes
    def myBlurCallback(thisParam, thisNode, thisGroup, app, userEdited):
        if thisParam == thisNode.size:
            print("The size of the blur just changed!")

    app.Blur1.onParamChanged.set("myBlurCallback")



Using the param changed callback for  :ref:`PyModalDialog<pyModalDialog>` and  :ref:`PyPanel<pypanel>`
--------------------------------------------------------------------------------------------------------------------


To register the callback to the object, use the :func:`setParamChangedCallback(pythonFunctionName)<NatronGui.PyPanel.setParamChangedCallback>` function.

The following example is taken from the initGui.py script provided as example in :ref:`this section<sourcecodeEx>`.

Example
^^^^^^^^

.. literalinclude:: initGui.py
    :language: python
    :pyobject: myPlayerParamChangedCallback

.. literalinclude:: initGui.py
    :language: python
    :pyobject: createMyPlayer

The After input changed callback
----------------------------------

Similarly to the param changed callback, this function is called whenever an input connection of
the node is changed.  The signature is::

    callback(inputIndex, thisNode, thisGroup, app)

.. note::

    This function will be called even when loading a project

- **inputIndex** : This is the input which just got connected/disconnected.
  You can fetch the input at the given index with the :func:`getInput(index)<NatronEngine.Effect.getInput>` function of the :ref:`Effect<Effect>` class.

- **thisNode** : This is a :ref:`Effect<Effect>` holding the input which just changed

- **thisGroup** : This is a :ref:`Effect<Effect>` pointing to the group  holding **thisNode** or **app** otherwise if the node is in the main node-graph.

- **app** : points to the correct :ref:`application instance<App>`.

Registering the input changed callback
----------------------------------------

To register the input changed callback of an :ref:`Effect<Effect>`, you can do so in
the settings panel of the node, in the "Node" tab, by entering the name of your Python function:

.. figure:: inputChangedPanel.png
    :width: 400px
    :align: center

You can also set the callback directly from the script: The callback is just another :ref:`parameter<Param>`
of the node, on which you can call :func:`setValue(value)<NatronEngine.StringParamBase.setValue>` to set the name of the callback

::

    def inputChangedCallback(inputIndex, thisNode, thisGroup, app):
        ...

    app.Merge1.onInputChanged.set("inputChangedCallback")


Example
^^^^^^^^
::

    # This simple callback just prints the input node name if connected or "None" otherwise
    # node changes
    def inputChangedCallback(inputIndex, thisNode, thisGroup, app):
        inp = thisNode.getInput(inputIndex)
        if not inp is None:
            print("Input ",inputIndex," is ",inp.getScriptName())
        else:
            print("Input ",inputIndex," is None")

    app.Merge1.onInputChanged.set("inputChangedCallback")


The After project created callback
-------------------------------------

This function is called whenever a new project is created, that is either when launching Natron
without loading a project, or when clicking "Create a new project" or "Close project".

.. note::

    Note that this function is never called when a project is loaded either via an auto-save
    or from user interaction. If a project opened in a new window fails to load, it is called on
    the empty project left in that window.

The signature is::

    callback(app)

- **app** : points to the correct :ref:`application instance<App>` being created.

You can set the callback via the *afterProjectCreated* parameter of the settings of Natron.

.. figure:: preferencesCallback.png
    :width: 400px
    :align: center

This is a good place to create custom panels and/or setup the node-graph with node presets.

Example, taken from the initGui.py script provided as example in :ref:`this section<sourcecodeEx>`:

::

    def onProjectCreated(app):
        # Always create the icon viewer on project creation
        createIconViewer(app)


    NatronEngine.natron.getSettings().getParam("afterProjectCreated").set("onProjectCreated")



The After project loaded callback
-------------------------------------

This function is very similar to the After project created callback but is a per-project callback,
called only when a project is loaded from an auto-save or from user interaction.
The signature is::

    callback(app)


- **app** : points to the correct :ref:`application instance<App>` being loaded.

It runs once the project is loaded, for a *.ntp* and a *.py* project alike. The parameter values that it
sets are edits of the project, as if made by hand: the nodes are told of them and render again, and the
project is marked as modified and auto-saved, so a callback that sets values on every open leaves the
project modified.

You can set this callback in the project settings:

.. figure:: projectCallbacks.png
    :width: 400px
    :align: center

This is a good place to do some checks to opened projects or to setup something:

::

    def onProjectLoaded(app):
        # createIconViewer() does nothing if the layout of the project restored the icon viewer
        if not NatronEngine.natron.isBackground():
            createIconViewer(app)

    app.afterProjectLoad.set("onProjectLoaded")

.. note::

    You can set a default After project loaded callback for all new projects in the *Preferences-->Python* tab.

The Before project save callback
----------------------------------

This function will be called prior to saving a project either via an auto-save or from
user interaction. The signature is::

    callback(filename, app, autoSave)

- **filename** : This is the file-path where the project is initially going to be saved.

- **app** :  points to the correct :ref:`application instance<App>` being created.

- **autoSave** : This indicates whether the save was originated from an auto-save or from user interaction.

.. warning::

        This function should return the filename under which the project should really be saved.
        If it returns anything other than a string or bytes (for example ``None``, when it has no ``return``
        statement), the project is saved under its initial file name, and the Script Editor says so.

You can set the callback from the project settings:

.. figure:: projectCallbacks.png
    :width: 400px
    :align: center


::

    def beforeProjectSave(filename, app, autoSave):
        print("Saving project under: ",filename)
        return filename

    app.beforeProjectSave.set("beforeProjectSave")

.. note::

    You can set a default Before project save callback for all new projects in the *Preferences-->Python* tab.


The Before project close callback
---------------------------------

This function is called prior to closing a project either because the application is about
to quit or because the user closed the project. The signature is::

    callback(app)

- **app** : points to the correct :ref:`application instance<App>` being closed.

This function can be used to synchronize any other device or piece of software communicating
with Natron.

You can set the callback from the project settings:

.. figure:: projectCallbacks.png
    :width: 400px
    :align: center

::

    def beforeProjectClose(app):
        print("Closing project")

    app.beforeProjectClose.set("beforeProjectClose")

.. note::

    You can set a default Before project close callback for all new projects in the *Preferences-->Python* tab.


The After node created callback
---------------------------------

This function is called after creating a node in Natron. The signature is::

    callback(thisNode, app, userEdited)


- **thisNode** points to the :ref:`node<Effect>` that has been created.

- **app** points to the correct :ref:`application instance<App>`.

- **userEdited** will be *True* if the node was created
  by the user (or by a script using the :func:`createNode(pluginID,version,group)<NatronEngine.App.createNode>` function)
  or *False* if the node was created by actions such as pasting a node or when the project is
  loaded.

This is a good place to change default parameters values.

You can set the callback from the project settings:

.. figure:: projectCallbacks.png
    :width: 400px
    :align: center

::

    def onNodeCreated(thisNode, app, userEdited):
        print(thisNode.getScriptName()," was just created")
        if userEdited:
            print(" due to user interaction")
        else:
            print(" due to project load or node pasting")

    app.afterNodeCreated.set("onNodeCreated")

.. note::

    You can set a default After node created callback for all new projects in the *Preferences-->Python* tab.

This callback can also be set in the *Node* tab of any **Group** node (or *PyPlug*).
If set on the Group, the callback will be invoked for the *Group* node and all its direct children (not recursively).

The Before node removal callback:
---------------------------------

This function is called prior to deleting a node in Natron. The signature is::

    callback(thisNode, app)

- **thisNode** : points to the :ref:`node<Effect>` about to be deleted.

- **app** : points to the correct :ref:`application instance<App>`.


.. warning::

    This function will **NOT** be called when the project is closing

You can set the callback from the project settings:

.. figure:: projectCallbacks.png
    :width: 400px
    :align: center

::

    def beforeNodeDeleted(thisNode, app):
        print(thisNode.getScriptName()," is going to be destroyed")


    app.beforeNodeRemoval.set("beforeNodeDeleted")

.. note::

    You can set a default Before node removal callback for all new projects in the *Preferences-->Python* tab.

This callback can also be set in the *Node* tab of any **Group** node (or *PyPlug*).
If set on the Group, the callback will be invoked for the *Group* node and all its direct children (not recursively).

.. _renderCallbacks:
.. _afterRenderCallback:

The render callbacks
--------------------

A Write node has four render callbacks, set in the *Node* tab of its settings panel:

.. figure:: writePython.png
    :width: 400px
    :align: center

.. list-table::
   :header-rows: 1
   :widths: 25 35 40

   * - Callback
     - Signature
     - Called
   * - ``beforeRender``
     - ``callback(thisNode, app)``
     - once, before the first frame
   * - ``beforeFrameRender``
     - ``callback(frame, thisNode, app)``
     - before each frame; *frame* is the frame about to be rendered
   * - ``afterFrameRender``
     - ``callback(frame, thisNode, app)``
     - after each frame; *frame* is the frame just rendered
   * - ``afterRender``
     - ``callback(aborted, thisNode, app)``
     - once, after the last frame, or when the render is aborted (*aborted* is then *True*)

**thisNode** is the :ref:`Write node<Effect>` and **app** the :ref:`application instance<App>`. The
callbacks are called in this order:

.. mermaid::
   :alt: When a render starts, with app.render() or the -w option, Natron calls the
         beforeRender callback with thisNode and app. Then for each frame it calls
         beforeFrameRender with frame, thisNode and app, renders the frame, and calls
         afterFrameRender with frame, thisNode and app. At the end, or when the render is
         aborted, it calls afterRender with aborted, thisNode and app, and app.render() returns.
         An exception in beforeRender, beforeFrameRender or afterFrameRender aborts the render;
         one in afterRender makes it fail.
   :caption: The render callbacks of a Write node.

   sequenceDiagram
       participant S as Script or command line
       participant W as Write node
       participant Py as Python callbacks
       S->>W: app.render(), or -w
       W->>Py: beforeRender(thisNode, app)
       loop each frame
           W->>Py: beforeFrameRender(frame, thisNode, app)
           W->>W: render the frame
           W->>Py: afterFrameRender(frame, thisNode, app)
       end
       W->>Py: afterRender(aborted, thisNode, app)
       W-->>S: app.render() returns
       Note over Py,W: an exception in beforeRender, beforeFrameRender<br/>or afterFrameRender aborts the render

An exception raised in *beforeRender*, *beforeFrameRender* or *afterFrameRender* aborts the render.
An exception raised in *afterRender*, or a wrong signature, makes the render fail, but the frames
are already written. A blocking render (:func:`app.render()<NatronEngine.App.render>` in background
mode, NatronRenderer) returns after *afterRender* has returned.
They may run in a render thread, where :meth:`Effect.destroy()<NatronEngine.Effect.destroy>` and the other
functions that edit the graph (see :doc:`Effect<PythonReference/NatronEngine/Effect>`) raise :class:`RuntimeError`:
to delete a node there, use :meth:`Effect.destroyLater()<NatronEngine.Effect.destroyLater>`.
A parameter value that they set (or that a Python thread sets during the render) doesn't stop the render. In
background mode, the frames whose render starts a few milliseconds after the change use the new value; a frame that
is rendering at that time may use the old value, the new one, or both, in different parts of its render (and a frame
that starts just after it may still find the old image in the cache). In the Natron application,
the nodes get the new value once none of their frames is rendering: when the frames render one at a time (**Number
of parallel renders** set to 1, in the Threading tab of the Preferences), it comes during one of the next frames,
which may then use both values; when several frames render at a time, it may come only after the render. To change
a value at an exact frame, animate the parameter or give it an expression instead.

A value set on the Write node being rendered (its file name, format or channels, for example) is set when its render
ends, in both modes: every frame of the render is written with the settings that it started with. This also holds
for a value set on a parameter that a parameter of the Write node follows: a parameter it is an alias of (as in a PyPlug),
is linked to, or reads in an expression. Until the render ends, ``getValue()`` (or ``get()``) on these parameters
returns the value that the render started with. The values are set by the main thread at the end of the render,
before ``app.render()`` returns when it is called from the main thread; a script that calls ``app.render()`` from
another thread may still read the old value just after it returns. Values set in *beforeRender* are set at once,
before the first frame; values set in *afterRender* are set after those set during the render, so they win. The next
render of the Write node, also one asked for while it renders (it waits for the first one), starts once these values
are set and uses them (if a viewer shows the Write node at that time, once the viewer's render has ended). Since the
main thread sets them, a Python thread that renders the same Write node again after values were held waits for the
main thread to handle its events: the main thread should not wait for that thread in ``join()`` meanwhile. An
expression that reads something other than a parameter (the time, a Python variable) is not held: it may change
during the render. A change of the graph, such as a disconnected or deleted node, still aborts the render.

These callbacks run in GUI and background modes; to run code in one mode only, test
``NatronEngine.natron.isBackground()``. They can be used, for example, to tell an external program
(a render-farm manager) about the progress of a render::

    def afterFrame(frame, thisNode, app):
        print("rendered frame", frame, "of", thisNode.getScriptName())

    app.Write1.afterFrameRender.set("afterFrame")

.. _callbacks-threads:

Threads: which calls are allowed where
--------------------------------------

Natron runs Python code on several threads. The **main thread** runs the user interface and the
project: the scripts given on the command line, the startup scripts (see :ref:`startupScripts`), the
Script Editor, the menu commands, the PySide panels and their timers, and the callbacks of this page
that are not render callbacks (param changed, input changed, project and node callbacks, buttons).
The **render threads** render the frames, many at a time: they evaluate the
:ref:`expressions<paramExpr>`, and the render callbacks (*beforeRender*, *beforeFrameRender*,
*afterFrameRender*, *afterRender*) may run there. A script may also start **Python threads** of its own
(``threading``), which follow the rules of the render threads.

.. mermaid::
   :alt: The main thread runs the scripts, the user interface callbacks, the param changed callbacks and
         the graph edits. It starts the renders, which run on the render threads; these evaluate the
         expressions and may run the render callbacks. A render thread or a Python thread can read the
         graph and set parameter values; the param changed callbacks of those values, and the edits
         queued with the Later functions, run later on the main thread.
   :caption: What runs on the main thread and on the render threads.

   flowchart LR
       subgraph Main[Main thread]
           S[scripts, Script Editor,<br/>menus, panels, timers]
           C[param changed, input changed,<br/>project and node callbacks]
           E[graph edits, undo,<br/>viewer, project functions]
       end
       subgraph Render[Render threads and Python threads]
           X[expressions]
           R[render callbacks]
           V[read the graph,<br/>set parameter values]
       end
       S -- "app.render()" --> Render
       V -- "the param changed callback<br/>runs later" --> C
       R -- "Effect.destroyLater()<br/>and the other *Later() functions" --> E

On every thread, a script can read the graph and the parameters, and set the values of parameters
(with *set()* or *setValueAtTime()*). The following calls must be made from the main thread, and raise :class:`RuntimeError`
("... must be called from the main thread") on another thread:

- the functions that edit the graph: creating, deleting, connecting, renaming and moving nodes, and
  the others listed in :ref:`the Effect class<effectGraphEdits>`, the functions that edit the items of a Roto node or
  the tracks of a Tracker, and those that create or remove user parameters, and
  :func:`refreshUserParamsGUI()<NatronEngine.UserParamHolder.refreshUserParamsGUI>`;
- :func:`setInterpolationAtTime()<NatronEngine.AnimatedParam.setInterpolationAtTime>` and
  :func:`setDerivativesAtTime()<NatronEngine.AnimatedParam.setDerivativesAtTime>`;
- the undo functions (:meth:`app.undoGroup()<NatronEngine.App.undoGroup>`,
  :meth:`app.undo()<NatronEngine.App.undo>`, :meth:`app.redo()<NatronEngine.App.redo>`,
  :meth:`app.getUndoHistory()<NatronEngine.App.getUndoHistory>`...), the project functions
  (:meth:`app.loadProject()<NatronEngine.App.loadProject>`,
  :meth:`app.closeProject()<NatronEngine.App.closeProject>`,
  :meth:`app.resetProject()<NatronEngine.App.resetProject>`...) and
  :meth:`app.waitForRenders()<NatronEngine.App.waitForRenders>`;
- in the user interface, the functions that change it: the selection, copy and paste functions, the
  file, directory and colour dialogs of :doc:`GuiApp<PythonReference/NatronGui/GuiApp>`
  (:meth:`app.getFilenameDialog()<NatronGui.GuiApp.getFilenameDialog>`,
  :meth:`app.getRGBColorDialog()<NatronGui.GuiApp.getRGBColorDialog>`...) and
  :meth:`app.createModalDialog()<NatronGui.GuiApp.createModalDialog>`, the layout functions
  (:meth:`app.moveTab()<NatronGui.GuiApp.moveTab>`,
  :meth:`app.restoreDefaultLayout()<NatronGui.GuiApp.restoreDefaultLayout>`,
  :meth:`app.registerPythonPanel()<NatronGui.GuiApp.registerPythonPanel>`,
  :meth:`app.unregisterPythonPanel()<NatronGui.GuiApp.unregisterPythonPanel>` and the
  :doc:`PyTabWidget<PythonReference/NatronGui/PyTabWidget>` functions that add, remove, close, float or
  split tabs and panes, change the current tab or set their sizes), the functions of a
  :doc:`PyPanel<PythonReference/NatronGui/PyPanel>` or a
  :doc:`PyModalDialog<PythonReference/NatronGui/PyModalDialog>` that add widgets or set its label, and
  :func:`exec()<NatronGui.PyModalDialog.exec>`, and the viewer functions that change the viewer, with
  :func:`getPixel()<NatronGui.PyViewer.getPixel>` and :func:`getImage()<NatronGui.PyViewer.getImage>` (see
  :ref:`viewersInteraction`). :meth:`app.saveScreenshot()<NatronGui.GuiApp.saveScreenshot>` returns False
  there, and saves nothing.

The message dialogs of :doc:`natron<PythonReference/NatronGui/PyGuiApplication>`
(:meth:`natron.informationDialog()<NatronGui.PyGuiApplication.informationDialog>`,
:meth:`warningDialog()<NatronGui.PyGuiApplication.warningDialog>`,
:meth:`errorDialog()<NatronGui.PyGuiApplication.errorDialog>` and
:meth:`questionDialog()<NatronGui.PyGuiApplication.questionDialog>`) don't raise: called from another thread, they
show the dialog in the main thread and wait for it to close, without keeping Python's lock, so that the main thread
can run Python meanwhile. They may be called from any thread, a render thread or a Python thread, as long as the main
thread is not waiting for that thread, which would deadlock.

The rest of NatronGui (the getters, which don't check the thread but read the user interface), and PySide
(the widgets of a panel or a dialog, and any other Qt object of the user interface), must be called from the
main thread only, although they don't raise.

To delete, connect, disconnect or rename a node from a render callback or a Python thread, use
:func:`destroyLater()<NatronEngine.Effect.destroyLater>`,
:func:`connectInputLater()<NatronEngine.Effect.connectInputLater>`,
:func:`disconnectInputLater()<NatronEngine.Effect.disconnectInputLater>`,
:func:`setScriptNameLater()<NatronEngine.Effect.setScriptNameLater>` or
:func:`setLabelLater()<NatronEngine.Effect.setLabelLater>`: the main thread makes the edit once it runs
its events. Linking parameters and setting expressions (:func:`slaveTo()<NatronEngine.Param.slaveTo>`,
:func:`setAsAlias()<NatronEngine.Param.setAsAlias>`, *setExpression()*) are not refused there, but they
change what the renders read: call them from the main thread.

An expression is evaluated wherever its value is needed, on any thread, at any frame and in any
order: it should only compute a value from what it reads, and never set values or edit the graph.

The main thread must not wait for something that needs it: a param changed callback that loops on
``time.sleep()`` freezes the user interface and never sees the render it waits for. Wait for the
renders with :meth:`app.waitForRenders()<NatronEngine.App.waitForRenders>`, and see
:ref:`pyplugWriting-pitfalls` for the other ways of waiting. How the C++ code of Natron shares its
data between these threads is explained in the Maintainers Guide's :ref:`maint-threading`.
