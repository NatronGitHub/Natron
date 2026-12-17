.. _maint-lifecycle:

Nodes and Projects Lifecycle
============================

This chapter follows a node from its creation to its deletion, and a project
from its file to the first render. Most bugs in loading, pasting, cloning and
PyPlugs are in these paths: a value that is lost, an action called too early
or twice, a hash that doesn't change. The objects themselves are introduced in
:ref:`maint-architecture`; the format of the files in
:ref:`maint-serialization`.

Unless noted, the functions are in ``Engine/AppInstance.cpp`` (``AppInstance``),
``Engine/NodeMain.cpp``, ``Engine/Node.cpp`` and ``Engine/NodeInputs.cpp``
(``Node``), ``Engine/NodeGroup.cpp`` (``NodeCollection``) and
``Engine/Project.cpp`` and ``Engine/ProjectPrivate.cpp`` (``Project``). All of
them run on the main thread.

.. _maint-lifecycle-objects:

The objects of a node at render time
------------------------------------

.. mermaid::
   :alt: A Node owns its main EffectInstance, an OfxEffectInstance for an
         OpenFX plug-in, which owns the KnobI objects of the node and an
         OfxImageEffectInstance, the HostSupport instance of the plug-in, which
         owns the clip and parameter instances. The main instance keeps a pool
         of render clones: each is a copy of the effect with its own
         OfxImageEffectInstance and its own plug-in instance, and shares the
         knobs, clips and parameters of the main instance. On each render
         thread, every effect of the tree has its ParallelRenderArgs in
         thread-local storage.
   :caption: The objects of an OpenFX node at render time.

   flowchart LR
       N["Node"] --> M["main instance<br/>OfxEffectInstance"]
       M --> K["KnobI<br/>(the node's knobs)"]
       M --> OI["OfxImageEffectInstance<br/>(HostSupport)"]
       OI --> CP["OfxClipInstance,<br/>OfxParamInstance"]
       CP -. "set and read" .-> K
       OI --> PI(["plug-in instance"])
       M --> RC["render clones<br/>(renderClonesPool)"]
       RC --> COI["their own<br/>OfxImageEffectInstance"]
       COI --> CPI(["their own<br/>plug-in instance"])
       RC -. "share" .-> K
       COI -. "share" .-> CP
       T["ParallelRenderArgs<br/>(TLS, per effect and render thread)"] -. "read by" .-> M

- The ``Node`` owns one effect, its **main instance**
  (``Node::getEffectInstance``). The effect is a ``KnobHolder``: it owns the
  knobs of the node. An OpenFX effect also owns its HostSupport instance
  (``OfxImageEffectInstance``), which owns the OFX clip and parameter
  instances (``OfxClipInstance``, the ``OfxParamInstance`` classes), each tied
  to a knob.
- A **render clone** (``EffectInstance::getOrCreateRenderInstance``,
  ``OfxEffectInstance::createRenderClone``) is a copy of the effect with its own
  HostSupport and plug-in instance (``kOfxActionCreateInstance`` is called for
  it), and the knobs, clips and parameters of the main instance. It is made
  only when a render needs it (see :term:`render clone`), and it is dropped
  when the plug-in may have changed its state
  (``EffectInstance::clearRenderInstances``, after an input change or the
  "inputs restored" action below). The effects and their clones are always
  destroyed on the main thread (``GPUContextPool::EffectDeleter``; the detach
  of their OpenGL contexts is in :ref:`maint-gpu-contexts`).
- What a render reads about its tree (time, view, hashes, the nodes upstream)
  is not in the effect but in the per-thread :term:`ParallelRenderArgs`
  installed by ``ParallelRenderArgsSetter`` (see :ref:`maint-rendering`). An
  action that the main thread calls outside a render, and that may read its
  inputs (an input change, the "inputs restored" action), installs one first.

.. _maint-lifecycle-create:

Creating a node
---------------

Every node is created by ``AppInstance::createNode(CreateNodeArgs&)``: from
the menus (``ToolButton::onTriggered``), a paste, a project load, a PyPlug or
Python (``App.createNode``). ``CreateNodeArgs`` (``Engine/CreateNodeArgs.h``) is
a property map; the properties that change the path are:

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Property
     - Effect
   * - ``kCreateNodeArgsPropPluginID``, ``…PluginVersion``
     - the plug-in, and its major and minor version (-1: the highest)
   * - ``kCreateNodeArgsPropGroupContainer``
     - the ``NodeCollection`` that receives the node (default: the project)
   * - ``kCreateNodeArgsPropNodeSerialization``
     - a saved node (project load, paste, clone): its values, its name, its
       children; the node is created "from a serialization"
   * - ``kCreateNodeArgsPropNodeInitialParamValues`` (``addParamDefaultValue``)
     - values set right after the knobs are created, before the
       create-instance action (e.g. the file of a Read)
   * - ``kCreateNodeArgsPropSilent``
     - no dialog: errors go to ``stderr`` and the error log
   * - ``kCreateNodeArgsPropNoNodeGUI``, ``…OutOfProject``
     - no ``NodeGui``; a node out of the project (e.g. to show a plug-in's
       documentation) is not counted as an instance
   * - ``kCreateNodeArgsPropAutoConnect``, ``…AddUndoRedoCommand``
     - GUI only: connect to the selected node, and push an
       ``AddMultipleNodesCommand``
   * - ``kCreateNodeArgsPropDoNotLoadPyPlugFromScript``
     - a PyPlug made as a plain Group from its saved nodes, without running
       its script

.. mermaid::
   :alt: AppInstance::createNode calls createNodeInternal, which finds the
         Plugin in AppManager, describes an OFX plug-in in its context on first
         use, creates the Node, adds it to its NodeCollection and calls
         Node::load. Node::load builds a built-in effect with BuildEffect, or
         asks AppManager::createOFXEffect, that is OfxHost::createOfxEffect,
         which creates the OfxEffectInstance; createOfxImageEffectInstance then
         calls populate, Node::initializeKnobs, loads the saved values, sets the
         initial values and calls the create-instance action. Node::load then
         computes the hash of a new node, calls onEffectCreated, refreshes the
         input-related data unless a node tree is being created, and runs the
         onNodeCreated callback. Back in createNodeInternal, the NodeGui is
         created, and a Group gets its Input and Output nodes.
   :caption: Creating a node (an OpenFX node; a built-in node replaces the
             OfxHost steps by BuildEffect).

   sequenceDiagram
       participant AI as AppInstance
       participant AM as AppManager
       participant NC as NodeCollection
       participant N as Node
       participant OH as OfxHost
       participant OE as OfxEffectInstance
       participant P as OFX plug-in
       AI->>AM: getPluginBinary(), getPluginContextAndDescribe() (first use)
       AI->>N: new Node (or InspectorNode)
       AI->>NC: addNode()
       AI->>N: load(args)
       N->>OH: AppManager::createOFXEffect() → createOfxEffect()
       OH->>OE: new OfxEffectInstance, initNodeScriptName()
       OH->>OE: createOfxImageEffectInstance()
       OE->>P: populate(): clips and parameters, hence the knobs
       OE->>N: initializeKnobs() (the knobs that Natron adds)
       OE->>N: loadKnobs(serialization), setValuesFromSerialization(args)
       OE->>P: kOfxActionCreateInstance
       N->>N: computeHash() (new node), onEffectCreated()
       N->>N: refreshAllInputRelatedData() (not in a node tree)
       N->>N: onNodeCreated callback
       AI->>AI: createNodeGui(), then the Input and Output of a new Group

1. ``createNodeInternal`` refuses to create a node in an instance that is
   quitting, and handles the special cases first: a Viewer in background mode
   is not created but kept as data (``NodeCollection::createViewerWithoutGui``,
   so that it is saved with the project); a reader or writer plug-in ID becomes
   a ``ReadNode`` or ``WriteNode`` that embeds it (the plug-in ID and version go
   into its decoder or encoder parameter); the old Roto OFX ID becomes the
   built-in Roto.
2. It finds the ``Plugin`` (``AppManager::getPluginBinary``, then the IDs from
   before Natron 1.0). A PyPlug goes to ``createNodeFromPythonModule`` (see
   :ref:`maint-lifecycle-python`), unless
   ``kCreateNodeArgsPropDoNotLoadPyPlugFromScript`` makes it a plain Group. An
   OpenFX plug-in that has no descriptor yet is described in its context
   (``AppManager::getPluginContextAndDescribe`` →
   ``OfxHost::getPluginContextAndDescribe``, see :ref:`maint-openfx`).
3. It creates the ``Node`` (an ``InspectorNode`` for the Viewer, the
   RotoPaint nodes and OFX plug-ins with many inputs of the same name), adds it
   to its collection **before** loading it (the Python variable of the node is
   declared during the load), and calls ``Node::load``. If the load throws, the
   node is removed again and ``createNode`` returns null.
4. ``Node::load`` creates the effect:

   - **Built-in:** ``BuildEffect`` of the plug-in's ``LibraryBinary``, then
     ``initNodeScriptName``, ``EffectInstance::initializeData``, the roto and
     tracker contexts, ``initializeInputs``, ``initializeKnobs`` (which calls
     the effect's ``initializeKnobs()`` and adds Natron's own knobs, see
     :ref:`maint-builtin-node`), ``setDefaultMetadata``, and for a saved node
     ``onKnobsAboutToBeLoaded`` and ``loadKnobs``; then the initial values
     (``setValuesFromSerialization``). A built-in effect has no
     create-instance action.
   - **OpenFX:** ``AppManager::createOFXEffect`` → ``OfxHost::createOfxEffect``
     creates the ``OfxEffectInstance``, sets it on the node and names the node,
     then ``OfxEffectInstance::createOfxImageEffectInstance`` refuses a second
     instance of a single-instance plug-in, creates the
     ``OfxImageEffectInstance`` and calls ``populate()`` (the clips and the
     parameters, and with them the knobs, see :ref:`maint-openfx`),
     ``Node::initializeInputs`` and ``Node::initializeKnobs``. The saved values
     are loaded (``Node::loadKnobs``) and the initial values set **before**
     ``kOfxActionCreateInstance``, so that the plug-in creates its instance
     with them.

5. The rest of ``Node::load`` is common: the overlay interact, the dynamic
   properties, the Python attributes of the node (``declarePythonFields``),
   ``NodeCollection::notifyNodeActivated``. A node created from scratch gets a
   random :term:`knobs age` and its hash (``computeHash``); a saved node got
   its saved age from ``loadKnobs``. Then ``EffectInstance::onEffectCreated``,
   the node is marked created (``isNodeCreated``), its input-related data
   (clip preferences, metadata) are refreshed unless a node tree is being
   created (see :ref:`maint-lifecycle-tree`), and the ``onNodeCreated`` Python
   callback runs.
6. Back in ``createNodeInternal``: the ``NodeGui`` (``createNodeGui``, which
   pushes the undo command and auto-connects in the GUI). A Group created from
   a serialization ends with ``onGroupCreationFinished``; a new Group made by
   the user gets one Input and one Output node, connected.
7. ``createNode`` then makes the menus restored by index forget their saved
   option (``Node::forgetSavedChoiceOptions``), unless the node is part of a
   node tree or a project load, which do it when they end.

.. _maint-lifecycle-connect:

Connecting an input
-------------------

``Node::connectInput``, ``replaceInput`` and ``disconnectInput``
(``Engine/NodeInputs.cpp``) follow the same steps. They are called by the node
graph's ``ConnectCommand``, by ``NodeCollection::connectNodes`` (project
load), by Python (``Effect.connectInput``) and by the paste code. In this
order:

1. The checks: no cycle (``checkIfConnectingInputIsOk``), not the roto-brush
   input, and, outside a project load, a node that doesn't support
   multi-resolution only gets inputs of the same size.
2. The renders of the node are aborted (``abortAnyEvaluation``) and the input
   is set. A node that is rendering only gets its GUI input (``guiInputs``):
   the render input follows when the node dequeues its changes after the
   render (``Node::dequeueActions``, which then calls ``onInputChanged``).
   The expressions that were invalid are checked again
   (``recheckInvalidExpressions``), and ``inputChanged`` is emitted for the GUI.
3. ``Node::onInputChanged``, inside ``beginInputEdition`` /
   ``endInputEdition``. Unless a node tree is being created, it refreshes the
   input-related data of **this node and its dirty inputs** first
   (``refreshInputRelatedDataInternal``): the action may fetch an image of the
   new input, whose components come from the clip preferences. Then it installs
   the render args (``ParallelRenderArgsSetter``, the tree upstream only if the
   action looks at it), calls the effect's action
   (``OfxEffectInstance::onInputChanged``: ``kOfxActionInstanceChanged`` on the
   clip, reason ``kOfxChangeUserEdited``; in a node tree, only a RotoPaint node
   gets it, to set up its internal graph) and drops the render clones. A Group passes the change on to the nodes that
   read its GroupInput, a GroupOutput to the nodes that read its Group, and the
   output node of a Precomp to the nodes that read the Precomp.
4. The hash: ``Node::computeHashAfterInputChange`` (``computeHash``, and for a
   Group, the hashes of the nodes that read its inputs), or nothing yet in a
   node tree (see :ref:`maint-lifecycle-tree`).
5. The ``onInputChanged`` Python callback of the node.
6. ``endInputEdition``, when the outermost edition ends: the input-related
   data of the node **and of every node downstream**
   (``forceRefreshAllInputRelatedData``, not in a node tree), the dynamic
   properties, and a render of the Viewers downstream.

So the node's own data are refreshed before its action, the hash after it, and
the nodes downstream last: an action that changes a parameter that the nodes
downstream depend on is seen by them. The walks of these refreshes are
iterative (see :ref:`maint-deep-graphs`).

.. _maint-lifecycle-edit:

A user edit, end to end
-----------------------

.. mermaid::
   :alt: The slider of a KnobGuiValue calls sliderEditingEnd, which pushes a
         KnobUndoCommand onto the panel's QUndoStack. The push calls redo,
         which calls KnobGui::setValue, which calls Knob setValue with the
         reason user edited. The value change goes to KnobHolder endChanges,
         which calls onSignificantEvaluateAboutToBeCalled: it aborts the
         renders of the node and increments its knobs age, which computes the
         hash of the node and of the nodes downstream. Then endChanges calls
         the node's action, kOfxActionInstanceChanged for an OpenFX node,
         emits valueChanged for the widgets, refreshes the listeners, and
         calls evaluate, which asks each Viewer downstream to render the
         current frame. The render engine renders it on a render thread with
         renderRoI, and the frame reaches ViewerGL through updateViewer on the
         main thread.
   :caption: From a slider to the Viewer (the parts are detailed in
             :ref:`maint-gui-flows`, :ref:`maint-knobs` and
             :ref:`maint-rendering`).

   sequenceDiagram
       participant KG as KnobGuiValue
       participant US as QUndoStack
       participant K as KnobDouble
       participant H as EffectInstance (KnobHolder)
       participant N as Node
       participant P as OFX plug-in
       participant V as ViewerInstance
       participant R as render thread
       participant GL as ViewerGL
       KG->>US: sliderEditingEnd(): push(KnobUndoCommand)
       US->>K: redo() → KnobGui::setValue() → setValue(eValueChangedReasonUserEdited)
       K->>H: appendValueChange(), endChanges()
       H->>H: onSignificantEvaluateAboutToBeCalled(): abortAnyEvaluation()
       H->>N: incrementKnobsAge() → computeHash() (and downstream)
       H->>P: onKnobValueChanged_public() → kOfxActionInstanceChanged
       H->>H: s_valueChanged (widgets), refreshListenersAfterValueChange()
       H->>V: evaluate() → renderCurrentFrame()
       V->>R: ViewerCurrentFrameRequestScheduler → renderViewer() → renderRoI()
       R->>V: the frame (main thread): updateViewer()
       V->>GL: transferBufferFromRAMtoGPU(), redraw

The order inside ``KnobHolder::endChanges`` (``Engine/Knob.cpp``) matters:
the node gets its new knobs age and hash **before** its ``knobChanged``
action runs, so that what the action asks (a RoD, an image of an input) is
cached under the new hash, and the render that ``evaluate`` starts uses it.
While a project is loading there is no action, no new age and no render (see
:ref:`maint-lifecycle-load`). During an input change
(``Node::duringInputChangedAction``) the action runs, but there is no new age
and no render: ``computeHashAfterInputChange`` and ``endInputEdition`` follow
with the hash, the refresh and the render. In both cases the widgets and the
listeners are refreshed.

.. _maint-lifecycle-delete:

Deleting a node
---------------

A deleted node goes through two stages, because the deletion can be undone:

``Node::deactivate`` takes the node out of the graph, and ``Node::activate``
puts it back:

1. It aborts the node's renders (unless it is being destroyed), and, with
   ``unslaveKnobs``, unlinks the knobs of other nodes that are linked to its
   knobs (keeping their values) and marks their expressions invalid. The knobs
   of its own parent Group keep their links, so that undo gives a working
   Group back (see :ref:`maint-knobs`).
2. It removes itself from the outputs of its inputs, and disconnects its
   outputs, or reconnects them to its single connected input (``reconnect``).
   It remembers them (``deactivatedState``) for ``activate``.
3. It detaches its OpenGL contexts, ends the edit of its knobs
   (``endEditKnobs``, ``kOfxActionEndInstanceEdit``), deactivates the decoder
   of a Read, the nodes of a Group and the children of a multi-instance node,
   frees its script name, runs the ``onNodeDeletion`` callback, deletes its
   Python variable, and suspends a single-instance OFX plug-in so that a new
   instance can be created.

The node is now only referenced by the undo command that deleted it
(``RemoveMultipleNodesCommand`` in ``Gui/NodeGraphUndoRedo.cpp``, whose
``redo`` calls ``deactivate`` and ``undo`` calls ``activate``).

``Node::destroyNode(blockingDestroy, autoReconnect)`` deletes it for good: when
that command is destroyed, from Python (``Effect.destroy``), when a load
deletes a node whose plug-in is missing, or when creating a node fails after
its load. It forbids the previews, then:

- with ``blockingDestroy``, or when nothing of the node (or of the nodes
  inside a Group) is rendering and no Python callback of a node is running, it
  calls ``doDestroyNodeInternalEnd`` at once (after
  ``quitAnyProcessing_blocking`` in the blocking case);
- otherwise it deactivates the node now, so that it is out of the graph before
  ``destroyNode`` returns, and a ``NodeRenderWatcher`` calls
  ``doDestroyNodeInternalEnd`` from the event loop once the renders have
  quit.

``Node::doDestroyNodeInternalEnd`` deactivates the node (if its app still
exists), destroys its GUI, clears the nodes of a Group, quits its
``RenderEngine``, removes its images from the caches and releases its cache
ID (see :ref:`maint-cache`), frees the plug-in's memory, releases the effect,
and removes the node from its collection. The last reference to the effect
may drop on another thread (a render that still holds it): the effect, and
with it its render clones, is then destroyed later on the main thread
(``GPUContextPool::EffectDeleter``).

Closing a project (``Project::reset``) forgets the pending node-tree
notifications (``discardInputsConnectedInNodeTree``), marks the project as
closing (``isProjectClosing``: ``onInputChanged`` does nothing from then on),
quits the processing of every node, then ``doResetEnd`` runs the
``onProjectClose`` callback and clears the nodes (``clearNodesBlocking`` when
Natron quits, ``clearNodesNonBlocking`` otherwise) before resetting the
project knobs.

.. _maint-lifecycle-tree:

Creating a node tree: ``CreatingNodeTreeFlag_RAII``
---------------------------------------------------

When many nodes are created and connected at once, refreshing each node at
each connection would be wrong (a node would run its actions with half of its
inputs) and quadratic. ``CreatingNodeTreeFlag_RAII`` (``Engine/AppInstance.h``)
marks such a **node tree creation**; it nests, and only the outermost one
ends it (``AppInstance::setIsCreatingNodeTree``, ``isCreatingNodeTree``).

Who creates node trees:

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Operation
     - Where
   * - loading a project (``.ntp``)
     - ``ProjectPrivate::restoreFromSerialization``
   * - running a Python project (``.py``)
     - ``AppInstance::runPythonProjectScript``
   * - a PyPlug instance, or a toolset
     - ``AppInstance::createNodeFromPythonModule``
   * - a command-line script that defines ``createInstance``
     - ``AppInstance::loadPythonScript``
   * - paste
     - ``NodeGraphPrivate::pasteNodesInternal`` (``Gui/NodeGraphPrivate10.cpp``)
   * - clone
     - ``NodeGraph::cloneSelectedNodes`` (``Gui/NodeGraph40.cpp``)
   * - a Group made from the selection
     - ``NodeGraph::copyNodesAndCreateInGroup`` (``Gui/NodeGraph45.cpp``)

While a node tree is created:

- ``Node::load`` doesn't refresh the input-related data of the new node;
- ``onInputChanged`` calls no action (except on a RotoPaint node, which builds
  its internal graph there) and refreshes nothing, and ``endInputEdition``
  refreshes nothing either;
- ``computeHashAfterInputChange`` computes no hash: the node is queued
  (``computeHashAfterNodeTreeCreation``), except during a project load, which
  computes the hashes from the saved ages later.

When the outermost creation ends, ``setIsCreatingNodeTree(false)`` computes the
hashes of the queued nodes, in the order of their connections (each one clears
the action results cached under its old hash first, and the propagation
downstream stops at a node whose hash doesn't change), and queues the same
nodes for ``notifyInputsConnectedInNodeTree``. The caller then refreshes the
trees (a paste of a single node refreshes that node's metadata instead, and
the trees inside it if it is a Group):
``NodeCollection::forceComputeInputDependentDataOnAllTrees`` splits the
nodes into trees (``Project::extractTreesFromNodes``), marks every node dirty
and refreshes each tree from its output, then calls
``AppInstance::notifyInputsConnectedInNodeTree``. That calls, upstream nodes
first, ``Node::onInputsRestoredAfterProjectLoad`` on each queued effect that
has a connected input (``wantsInputsRestoredAfterProjectLoad``): for an OpenFX
effect, one ``kOfxActionInstanceChanged`` per connected input clip with reason
``kOfxChangePluginEdited`` (``OfxEffectInstance::onInputsRestoredAfterProjectLoad``),
so that a plug-in that sets parameters from a newly connected input keeps the
pasted or loaded values. openfx ``main`` (after OFX 1.5.1, which has no such
rule) asks for this action, with this reason, when a host loads an instance
from a saved project (``kOfxActionInstanceChanged`` in ``ofxCore.h``); calling
it after a paste, a clone, a PyPlug or a Python project too is Natron's own
extension of that rule. ``AppInstance::notifyInputsRestored`` sets the render args once per
tree, not once per effect.

Two more guards go with the flag, declared **before** it so that they are
destroyed after it, in this order: ``RefreshPreviewsOfCreatedNodes_RAII``
(outermost), ``InputsConnectedInNodeTree_RAII``, then
``CreatingNodeTreeFlag_RAII``.

- ``InputsConnectedInNodeTree_RAII`` discards the queued nodes if the tree
  creation fails (a Python error, a paste error), unless ``keep()`` was
  called: no ``instanceChanged`` for nodes that the failed operation left.
- ``RefreshPreviewsOfCreatedNodes_RAII`` computes the previews of the new
  nodes once the tree is complete (none are computed during the creation).

A new operation that creates several nodes must declare the three in that order,
call ``forceComputeInputDependentDataOnAllTrees`` once the flag has ended, and
restore the knob links once all its nodes exist (``Node::storeKnobsLinks``
then ``Node::restoreKnobsLinks``, as the paste does).

.. _maint-lifecycle-load:

Loading a project
-----------------

File > Open (``Gui::openProjectInternal``), the command line and
``App.loadProject`` (``AppInstance::loadProject``) end in
``Project::loadProject``.

.. mermaid::
   :alt: Project::loadProject calls loadProjectImpl, which resets the project,
         chooses the auto-save, and calls loadProjectInternal with the flag
         isLoadingProject set. It reads the archive into a ProjectSerialization
         with isLoadingProjectInternal set, and calls Project::load, that is
         ProjectPrivate::restoreFromSerialization. Inside a node tree creation,
         it restores the project knobs, seeks the timeline, and calls
         NodeCollectionSerialization::restoreFromSerialization, which creates
         the nodes with AppInstance::createNode, connects them, and stores
         their links and restores their expressions; then each knob restores
         its links, and the placeholders of missing plug-ins are kept or
         deleted. After the node tree creation, forceComputeInputDependentDataOnAllTrees
         refreshes the clip preferences and the hashes, and notifyInputsRestored
         calls the inputs restored action of each effect, upstream first.
         Back in loadProjectInternal, the keyframes of non-animating knobs are
         dropped, the GUI data are read, finishLoad creates the lock file, and
         the afterProjectLoad callback runs once the load flag is cleared.
   :caption: Loading an .ntp project.

   sequenceDiagram
       participant PR as Project
       participant PP as ProjectPrivate
       participant NCS as NodeCollectionSerialization
       participant AI as AppInstance
       participant N as Node
       participant K as KnobI
       PR->>PR: loadProjectImpl(): reset(), the auto-save
       PR->>PR: loadProjectInternal() [isLoadingProject]
       PR->>PR: read ProjectSerialization [isLoadingProjectInternal]
       PR->>PP: load() → restoreFromSerialization()
       Note over PP,K: CreatingNodeTreeFlag_RAII
       PP->>PP: project knobs, then the timeline
       PP->>NCS: restoreFromSerialization(nodes, project)
       NCS->>AI: createNode(serialization), groups recursively
       NCS->>N: NodeCollection::connectNodes(), then storeKnobsLinks() (expressions)
       PP->>K: restoreLinks() on every knob
       PP->>PP: missing plug-ins: keep or delete the placeholders
       Note over PP,K: end of the node tree
       PP->>N: NodeCollection::forceComputeInputDependentDataOnAllTrees()
       PP->>AI: notifyInputsRestored(): onInputsRestoredAfterProjectLoad()
       PR->>PR: dropKeyFramesOfNonAnimatingKnobs(), loadProjectGui()
       PR->>PR: finishLoad(): lock file, pending events
       PR->>PP: runOnProjectLoadCallback(): afterProjectLoad [no flag]

1. ``Project::loadProjectImpl`` resets the project (``reset``), proposes a
   recent auto-save instead of the file (not in background or test mode, not
   with ``--no-dialogs``), and calls ``loadPythonProjectInternal`` for a
   Python project (below) or ``loadProjectInternal``.
2. ``Project::loadProjectInternal`` sets ``isLoadingProject`` until
   ``finishLoad`` has returned (the ``afterProjectLoad`` callback runs after
   it), detects the format (text or binary), and reads the archive into a
   ``ProjectSerialization`` with ``isLoadingProjectInternal`` set. Reading
   creates no node: only the serialization objects, which hold the saved
   values (a ``KnobSerialization`` holds a temporary knob of the saved type),
   and the version of the file (``AppInstance::setProjectBeingLoadedInfo``).
3. ``Project::load`` calls ``ProjectPrivate::restoreFromSerialization``, which,
   inside a ``CreatingNodeTreeFlag_RAII``:

   a. restores the project knobs (the format menu is filled with the saved
      formats first), sets the project directory and the OCIO config, and,
      for a project of Natron 2.5 or earlier, the "Natron 2.5 Alpha to Color"
      setting;
   b. seeks the timeline to the saved frame;
   c. calls ``NodeCollectionSerialization::restoreFromSerialization``
      (``Engine/NodeGroupSerialization.cpp``) on the project. For each saved
      node, in the saved order, it creates the node with ``createNode`` (silent,
      with the serialization), after asking which version of a PyPlug to use,
      and a placeholder (``PLUGINID_NATRON_PLACEHOLDER``) if the plug-in is
      missing. The nodes of a Group are restored right after the Group, by a
      recursive call; those of a PyPlug are made by its script
      (``Node::load`` records the values that their plug-ins saw in their
      create instance action, ``Node::recordKnobsSeenByCreateInstance``), and
      get the saved values on top (``loadKnobs``, with ``createNodes`` false);
      their plug-ins are told of the values that differ in step 4b. Then,
      for the nodes of this collection: the links to a master node
      (``slaveAllKnobs``), the inputs (``NodeCollection::connectNodes``, by
      input label, or by index for Natron 1 files), the Viewers kept in
      background mode, and ``Node::storeKnobsLinks``, which stores the knob
      links for later and restores the expressions;
   d. calls ``KnobI::restoreLinks`` on every knob of every node, now that all
      the nodes exist, and collects the errors;
   e. keeps, deletes or refuses the placeholders, as the user or
      ``--missing-plugins`` chose.

   When the flag ends, no hash is computed (the load computes them next).

4. Still in ``restoreFromSerialization``, after the flag:

   a. ``forceComputeInputDependentDataOnAllTrees``: the clip preferences and
      metadata of every tree, upstream first, and the hash of each node from
      its saved knobs age (``Node::refreshAllInputRelatedData`` clears the
      action results cached while the nodes were created, then
      ``computeHashInternal``), so that the disk cache of the last session
      matches;
   b. ``AppInstance::notifyInputsRestored`` calls
      ``Node::onInputsRestoredAfterProjectLoad`` on every effect with a
      connected input, and on every node made by a PyPlug's script, upstream
      first (see :ref:`maint-lifecycle-tree`). A node made by a PyPlug's
      script first gets one instance changed action per parameter whose value
      differs from what its create instance action saw, with
      ``kOfxChangePluginEdited`` (the reason of the clips of a loaded project),
      in one bracket, before those of the clips; its Python ``onParamChanged``
      callbacks get ``userEdited`` false. The values compared are those that
      the plug-in reads: the keyframes of an animated parameter, else the
      value at the current frame, so that a parameter driven by an expression
      or a link that varies with time is compared at the current frame only;
   c. the menus restored by index forget their saved option, the project gets
      its name, path and save time, and the errors of the links are thrown
      at the end, once everything else is restored.

   Steps a and b remember the RoD failures while they run (``RoDFailureScope``),
   so that a node whose RoD fails is not asked again by every node downstream.

5. Back in ``loadProjectInternal``: the keyframes that the PyPlugs of the load
   set on parameters that can't animate are dropped
   (``dropKeyFramesOfNonAnimatingKnobs``), the GUI part is read
   (``AppInstance::loadProjectGui``; in background mode it is kept, to be
   saved again), the format and the version are set, and ``finishLoad``
   creates the lock file and processes the pending events. Then
   ``isLoadingProject`` ends, and ``loadProjectImpl`` runs the
   ``afterProjectLoad`` callback (``ProjectPrivate::runOnProjectLoadCallback``)
   and refreshes the Viewers and previews. The callback runs without the
   flag, as after the script of a ``.py`` project: its knob changes call the
   ``knobChanged`` actions, give new knobs ages, start renders and the
   auto-save, and mark the project as modified; it can save the project, and
   the nodes it creates are new nodes, not nodes of the file.

**Knobs changed during the load.** While ``isLoadingProject`` is set,
``KnobHolder::endChanges`` calls no ``knobChanged`` action, increments no
knobs age and starts no render: the saved values are the state. The actions that do run (the
create-instance action, the "inputs restored" action) may still change knobs.
Only the changes of the "inputs restored" action are recorded
(``KnobHolder::ValueChangesRecorder``); those of the create-instance action
are not: the node keeps its saved knobs age, and the project is not marked as
modified. For the recorded changes: if a knob that affects the render
changed, its node gets a new knobs age, the input-related data of the node
and of the nodes downstream are refreshed, and the render args are set again
for the next action; a changed saved value marks the project as modified and is listed in
the Script Editor; a plug-in that tried to set an animated parameter is
listed too (no keyframe is set during a load). Display-only knobs, neither
saved nor rendered, change nothing.

**Python projects** (``.py``, ``Project::loadPythonProjectInternal``) are
not read but run: ``AppInstance::runPythonProjectScript`` runs the script in a
node tree creation (``app.createNode``, ``setValue``, ``connectInput``…) with
``isLoadingProject`` **not** set, but with ``isCreatingPythonGroup`` set, as
for a PyPlug (see :ref:`maint-lifecycle-python`): the knob changes give new
knobs ages and run the Python callbacks, but the plug-ins' own ``knobChanged``
actions are not called. So once the script has run,
``runPythonProjectScript`` lets the decoders of the Reads read their files,
restores the values that the script set, and refreshes all the trees.

.. _maint-lifecycle-python:

The Python path
---------------

Python reaches the same functions, on the main thread only (the graph edits
from another thread raise, or use the ``…Later()`` variants, which queue the
edit to the main thread):

- ``App.createNode`` (``Engine/PyAppInstance.cpp``) fills a ``CreateNodeArgs``
  (``makeCreateNodeArgs``) and calls ``AppInstance::createNode``;
  ``App.createReader`` and ``App.createWriter`` do the same for a Read or a
  Write with its file.
- ``Effect.connectInput`` and ``Effect.disconnectInput``
  (``Engine/PyNode.cpp``) call ``Node::connectInput`` and
  ``Node::disconnectInput``.
- ``Effect.destroy`` calls ``destroyNode(false, …)``, which waits for the
  renders and the running callbacks (in an undo group, ``App.beginUndoGroup``,
  the node is only deactivated, so that undo can restore it).
  ``Effect.destroyLater`` does the same when it can, and otherwise marks the
  node (``markDestroyPending``) and destroys it from the event loop.
- A **PyPlug** instance is ``AppInstance::createNodeFromPythonModule``: inside
  a node tree creation, it creates a Group (without its initial Input and
  Output), runs ``<module>.createInstance(app, group)``, whose
  ``app.createNode`` calls create and connect the nodes inside it, loads the
  saved values of the Group on top if there is a serialization, and ends with
  ``onGroupCreationFinished`` (the Group's inputs, and, for a new Group
  outside a load, the refresh of its trees; a pasted PyPlug is refreshed by
  the paste). A toolset runs its script the same way but creates no Group. If
  the script fails, the Group is destroyed.

  While the script runs, ``AppInstance::isCreatingPythonGroup`` is set (also
  for a ``.py`` project and a command-line script). A change of a parameter
  that the plug-in declared then calls no ``knobChanged`` action of the
  plug-in (``EffectInstance::onKnobValueChanged_public`` only marks its private
  data to be synced before its next action); the knobs age, the hash and the
  Python ``onParamChanged`` callback are handled as usual. The flag also turns
  off the file dialogs of readers and writers and the initial Input and Output
  of a new Group, and the ``onNodeCreated`` callback gets ``userEdited``
  false.
- A ``.py`` project and a command-line script with ``createInstance`` run in a
  node tree creation too (see :ref:`maint-lifecycle-tree`).

Before you change these paths
-----------------------------

- Test the four ways a node comes to life: from the menu, by a paste, by a
  project load and from a PyPlug or Python script. They take different
  branches of the same functions.
- A new action call during creation, connection or load must say what
  happens during a node tree creation, during a PyPlug or Python script and
  during a project load (``isCreatingNodeTree``, ``isCreatingPythonGroup``,
  ``isLoadingProject``), and must not run before the inputs of a tree are
  connected.
- A knob change made by Natron during a load must be recorded, or the project
  is silently different from its file (see "Knobs changed during the load").
- Keep the hash order: a node's hash after its own action, the nodes
  downstream after it (see :ref:`maint-cache`).
- ``Tests/`` has the regression tests of these paths; run the ones of the
  area you change (see :ref:`maint-tests`).
