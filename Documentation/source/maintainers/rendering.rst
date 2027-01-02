.. _maint-rendering:

Rendering, Threading and Caching
================================

This is the most intricate part of Natron. It is worth reading slowly, because
almost every performance-sensitive bug lives here.

Demand-driven, region-based rendering
-------------------------------------

Natron renders **lazily and locally**: it computes only the pixels that are
actually needed to satisfy a request, not whole frames of every node. A request
originates from an *output* effect — the Viewer showing the current frame, or a
Writer rendering a range — and flows *up* the graph toward the readers.

The central call is::

    RenderRoIRetCode EffectInstance::renderRoI(const RenderRoIArgs& args,
                                               std::map<ImagePlaneDesc, ImagePtr>* outputPlanes)

``RenderRoIArgs`` says *what* to produce: the time, the view, the :term:`render scale`
(mip-map level — a power-of-two downscale used for :term:`proxy` and for zoomed-out
viewing), the :term:`region of interest` (a ``RectI``), and the desired :term:`planes <plane>`
(components) and bit depth. ``renderRoI`` finds the :term:`region of definition`,
handles :term:`identity` and cached results, recursively renders the inputs it needs,
and then calls the effect's render action on what is left. The
:ref:`worked example <maint-renderroi-example>` below follows one call step by
step.

The *actions* an effect implements mirror the OpenFX action set:
``getRegionOfDefinition``, ``getRegionsOfInterest``, ``getFramesNeeded``,
``isIdentity``, ``getPreferredMetadata`` (components, bit depth,
:term:`premultiplication` state, pixel aspect, frame rate),
``beginSequenceRender``/``endSequenceRender``, and ``render``. The engine
calls them through ``…_public`` wrappers (``getRegionOfDefinition_public``,
``isIdentity_public``, ``render_public``, …), which add caching of the results
and recursion checks. ``renderRoIInternal`` (in ``EffectInstanceRenderRoI.cpp``)
is the private core that runs ``beginSequenceRender``, the ``render`` action on
each rectangle, and ``endSequenceRender``; the public ``renderRoI``
orchestrates recursion, identity and cache decisions.

Per-render context: ParallelRenderArgs and TLS
----------------------------------------------

A single frame render is a deep recursive tree walk executed by many threads. It
needs a lot of shared context: which frame/view is being rendered, the node
hashes captured at the start (so the tree is consistent even if the user changes
something mid-render), the abort flag, timing/statistics, and safety flags.

Threading that through every function signature would be intractable, so Natron
stores it in **thread-local storage**. ``ParallelRenderArgs`` is described in
its header as *"thread-local arguments given to render a frame by the tree …
not to a single renderRoI call but to the rendering of a whole frame."* It is
installed for the duration of a render by ``ParallelRenderArgsSetter`` (and
``ViewerParallelRenderArgsSetter``, in ``ViewerInstance.cpp``) and reached
through the ``TLSHolder`` / ``AppTLS`` machinery.

The Viewer and writer frame renders and the node previews do three things
before they call ``renderRoI`` (see ``DefaultRenderFrameRunnable::renderFrame``
in ``OutputSchedulerThread.cpp`` for writers,
``ViewerInstance::renderViewer_internal`` for the Viewer, and
``Node::makePreviewImage`` for previews). Other entry points (the tracker,
analysis actions, ``DefaultScheduler::processFrame``) only do the first one,
without the request pass:

1. Construct a ``ParallelRenderArgsSetter`` for the tree
   (``ParallelRenderArgs.cpp``). Its constructor visits every node upstream of
   the output and stores a ``ParallelRenderArgs`` in the TLS of each of their
   effects (``setParallelRenderArgsTLS``); its destructor removes them.
2. Run the **request pass**, ``EffectInstance::computeRequestPass()``. It walks
   the tree once without rendering (``getInputsRoIsFunctor`` and
   ``treeRecurseFunctor`` with ``isRenderFunctor`` false) and records, for each
   node, the region of definition, the regions of interest of its inputs and
   the frames it needs.
3. Store the result in the TLS with
   ``ParallelRenderArgsSetter::updateNodesRequest()``.
   ``renderRoI`` then reuses these results (for example the frames needed)
   instead of calling the actions again.

If ``renderRoI`` finds no ``ParallelRenderArgs`` in the TLS, it prints a
``[BUG]`` message and creates a minimal one on the fly
(``EffectInstanceRenderRoI.cpp``, at the start of ``renderRoI``), so a missing
setter shows up in the log rather than as a crash.

.. note::

   Because so much render state is captured up front and stored in TLS, the two
   classic ways to break rendering are (a) reading live node state during a
   render instead of the captured hash/args, and (b) forgetting to install or
   restore the ``ParallelRenderArgsSetter`` on a new code path. When adding a
   render entry point, mirror an existing one exactly.

.. _maint-scheduler-threads:

Scheduler threads and playback
------------------------------

Interactive playback and batch rendering are driven by scheduler threads built
on a common base:

.. mermaid::
   :alt: RenderEngine, owned by the output effect, starts the
         OutputSchedulerThread with renderFrameRange, or the
         ViewerCurrentFrameRequestScheduler with renderCurrentFrame. On the
         command line, startWritersRendering calls renderFullSequence, which
         uses the RenderEngine. The scheduler starts RenderThreadTasks that
         pick frames: for a writer, DefaultRenderFrameRunnable renders and
         calls notifyFrameRendered; for the Viewer, ViewerRenderFrameRunnable
         calls renderViewer and appendToBuffer, and the scheduler calls
         ViewerInstance::updateViewer in order. Both install the
         ParallelRenderArgsSetter, run the request pass and call renderRoI.
   :caption: Who calls renderRoI: playback and batch rendering
             (OutputSchedulerThread.cpp).

   flowchart TD
       CLI["AppInstance::startWritersRendering()<br/>→ renderFullSequence()"] --> RE
       subgraph out ["OutputEffectInstance (Viewer or writer)"]
           RE["RenderEngine"]
       end
       RE -->|"renderFrameRange()"| OST["OutputSchedulerThread<br/>startRender(), startTasks()"]
       RE -->|"renderCurrentFrame() (Viewer)"| CFS["ViewerCurrentFrameRequestScheduler"]
       OST --> T["N × RenderThreadTask::run()<br/>pickFrameToRender()"]
       T -->|writer| W["DefaultRenderFrameRunnable::renderFrame()"]
       T -->|Viewer| V["ViewerRenderFrameRunnable<br/>→ ViewerInstance::renderViewer()"]
       CFS -->|"RenderCurrentFrameFunctorRunnable"| V
       W --> S["ParallelRenderArgsSetter<br/>computeRequestPass()<br/>renderRoI()"]
       V --> S
       W -->|"notifyFrameRendered()"| OST
       V -->|"appendToBuffer()"| OST
       OST -->|"Viewer: ViewerDisplayScheduler::processFrame()"| UV["ViewerInstance::updateViewer()"]
       CFS --> UV

- ``GenericSchedulerThread`` (``GenericSchedulerThread.cpp``): a reusable
  start/abort/quit worker-thread abstraction, with a watcher
  (``GenericSchedulerThreadWatcher``) that runs a callback when the thread
  finishes.
- ``RenderEngine`` (``OutputSchedulerThread.h``), owned by each
  ``OutputEffectInstance``, creates the scheduler on first use:
  a ``DefaultScheduler`` for writers, a ``ViewerDisplayScheduler`` for the
  Viewer (``ViewerRenderEngine``). Both derive from ``OutputSchedulerThread``,
  which derives from ``GenericSchedulerThread``.
- ``OutputSchedulerThread`` schedules the rendering of a *range* of frames:
  ``startRender()`` and ``startTasks()`` start ``RenderThreadTask`` workers,
  each of which picks the next frame (``pickFrameToRender()``) and renders it.
  For writers, the worker (``DefaultRenderFrameRunnable``) calls ``renderRoI``
  on the writer itself and reports the frame with ``notifyFrameRendered()``.
  For the Viewer, the worker (``ViewerRenderFrameRunnable``) calls
  ``ViewerInstance::renderViewer()`` and appends the result to the scheduler's
  buffer (``appendToBuffer()``); the scheduler thread then shows the frames in
  order and at the right rate (``ViewerDisplayScheduler::processFrame()`` →
  ``ViewerInstance::updateViewer()``).
- The Viewer has its own "current frame" scheduler
  (``ViewerCurrentFrameRequestScheduler``, used by
  ``RenderEngine::renderCurrentFrame()``) so that scrubbing the timeline or
  editing a parameter coalesces and cancels stale requests.
- On the command line, ``AppInstance::startWritersRendering()``
  (``AppInstance.cpp``) calls ``OutputEffectInstance::renderFullSequence()``
  on each writer, which goes through the same ``RenderEngine``.
- ``ThreadPool`` (``ThreadPool.cpp``) and Qt's ``QtConcurrent`` provide the
  worker threads that render rectangles in parallel; ``AbortableThread`` /
  ``AbortableRenderInfo`` let a render be cancelled promptly when the user acts
  again. All the threads, and what each may touch, are listed in
  :ref:`maint-threads`.

Aborting renders
----------------

Any render in flight can be **aborted**: ``AbortableRenderInfo`` tracks
whether a render was cancelled, and render code polls it and unwinds. Who
aborts, who checks, and what happens to a render that ignores it is in
:ref:`maint-aborts`.

.. _maint-deep-graphs:

Deep graphs and the stack
-------------------------

The threads that render have stacks of ``getRenderThreadStackSize()`` bytes
(``ThreadPool.h``). A traversal that recurses once per node uses a few KB of
stack per node, which is enough for chains of a few thousand nodes; a deeper
graph must fail cleanly instead of crashing. The rule, for
every new traversal that walks the graph, upstream or downstream, and for the
old ones as they are fixed:

- It is **iterative** (an explicit stack, or ``visitNodesDepthFirst`` in
  ``Node.cpp``), and visits the nodes in the order of the recursion it replaces
  when the order matters (the hashes depend on it, see :ref:`maint-cache`).
- Or it is **guarded**: a ``GraphDepthGuard`` (``GraphDepthGuard.h``) at the
  start of each recursive call stops the traversal when less than a safety
  margin is left on the stack of the thread. The call returns a failure, every
  guarded call of the thread then fails until the outermost one returns, and
  the outermost guard sets the "Node graph too deep" persistent message on its
  node.
- Code that would take a failure for an empty result (an empty RoD, for
  example) checks ``GraphDepthGuard::hasFailed()``. Nothing computed while a
  guard has tripped is cached: the ``ActionsCache`` setters and ``renderRoI``
  check it.

The table lists the graph traversals, with what bounds their depth. "Iterative" means
``visitNodesDepthFirst`` or an explicit stack.

.. list-table:: The graph traversals and how each one stays within the stack
   :header-rows: 1
   :widths: 46 14 40

   * - Traversal
     - Direction
     - Iterative or guarded
   * - ``EffectInstance::renderRoI``, and the renders that the render action needs (``renderHandler``)
     - upstream
     - guarded (``eGraphTraversalRender``)
   * - ``getRegionOfDefinition_public``
     - upstream
     - guarded (``eGraphTraversalRegionOfDefinition``)
   * - the :term:`request pass` (``getInputsRoIsFunctor``, from ``computeRequestPass``)
     - upstream
     - guarded (``eGraphTraversalRequest``)
   * - ``getFrameRange_public``
     - upstream
     - guarded (``eGraphTraversalFrameRange``)
   * - ``isFrameVaryingOrAnimated_Recursive``
     - upstream
     - iterative, each node once
   * - the nodes of a render tree (``getAllUpstreamNodesWithDependencies``, in ``ParallelRenderArgsSetter``, before any guard)
     - upstream
     - iterative
   * - the hash propagation (``Node::computeHashDownstream``)
     - downstream
     - iterative
   * - whether to cache a node's output (``Node::shouldCacheOutput``, in ``renderRoI``)
     - downstream
     - iterative, not guarded
   * - the clearing of persistent messages (``Node::clearPersistentMessageUpstream``)
     - upstream
     - iterative
   * - the refresh of the previews (``Node::refreshPreviewsRecursivelyDownstream``)
     - downstream
     - iterative
   * - the input-related data on connection and project load:

       | ``Node::markInputRelatedDataDirtyRecursive``
       | ``Node::refreshInputRelatedDataRecursiveInternal``
       | ``Node::refreshInputRelatedDataInternal``
     - downstream, then upstream
     - iterative (note 1)
   * - the split of the nodes into trees on project load (``Project::extractTreesFromNodes``)
     - upstream
     - iterative
   * - the RotoPaint stroke walks (``Node::getNodesOnPathsUpstreamTo``)
     - upstream
     - iterative, each node once (once per path was exponential on chains of diamonds)
   * - the Viewers and output nodes downstream, on every connection:

       | ``Node::getConnectedViewers``
       | ``Node::getConnectedOutputNodes``
     - downstream
     - iterative
   * - the Gui copy of the split into trees, for the node graph's Extract command (``extractTreesFromNodes``, ``addTreeInputs``, ``Gui/NodeGraphUndoRedo.cpp``)
     - upstream
     - iterative
   * - the metadata refresh after a metadata-changing edit (``EffectInstance::refreshMetadata_recursive``)
     - downstream
     - iterative (note 2)
   * - the cycle check of a connection (``Node::isUpstreamOf``, main thread)
     - upstream and downstream, in turn
     - iterative, each node once; it stops at the first walk that ends, so that appending to a chain visits no node
   * - the effects told that their inputs are connected, after a project load or the creation of a node tree (``AppInstance::notifyInputsRestored``)
     - upstream
     - iterative, each node once, with the render args set up once per tree
   * - the nodes upstream that need OpenGL (in ``ParallelRenderArgsSetter::setUpTree``, only when a node of the tree may render with OpenGL)
     - upstream
     - iterative, each node once
   * - the nearest node that is not an :term:`identity` (``EffectInstance::getNearestNonIdentity``)
     - upstream
     - iterative (a loop along the identity inputs)
   * - the nearest enabled node (``EffectInstance::getNearestNonDisabled``)
     - upstream
     - iterative (a loop along the followed inputs)
   * - the dope sheet's walks (``Gui/DopeSheet.cpp``, main thread):

       | ``DopeSheet::getNearestTimeNodeFromOutputs``
       | ``DopeSheet::getNearestReader``
       | ``DopeSheetPrivate::getInputsConnected``
     - downstream, upstream
     - iterative, each node once
   * - making room around a new node (``NodeGui::moveBelowPositionRecursively``, ``moveAbovePositionRecursively``, main thread)
     - downstream, upstream
     - iterative, only through the nodes that overlap the moved one

Notes:

1. The walk downstream also visits the nodes that the walk upstream refreshed,
   so that their other outputs are refreshed too.
2. Its explicit stack keeps the ``ClipPreferencesRunning_RAII`` guard of each
   node on the path set while its outputs are refreshed, as the recursion did.
   It follows the outputs of the input-related data walks, so that the Group,
   Input and Output nodes of nested Groups are refreshed too.

The cache
---------

Rendered images are kept in the caches owned by ``AppManager`` (node images,
``DiskCache`` node images and Viewer textures), under a hash that changes
whenever a parameter or an input changes. See :ref:`maint-cache`.

.. toctree::
   :maxdepth: 1

   cache

.. _maint-gpu-contexts:

GPU rendering contexts
----------------------

Some rendering (and all viewer display) uses OpenGL. The off-screen contexts of
the renders are openfx HostSupport's (``openfx::HostSupportOpenGL``,
``ofxhOpenGLContext.h``),
with its backends: EGL devices, EGL surfaceless, then GLX on Linux and BSD
(no window system needed, so Wayland and headless NatronRenderer work
alike), CGL on macOS, WGL on Windows. ``Engine/GPUContextPool.h`` holds
Natron's side.

**Renderers and devices.** ``GPUContextPool::probe()`` lists the renderers
once, at startup, before the OFX plug-in scan. Software renderers (llvmpipe,
the Apple Software Renderer) are refused unless
``NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1``. Without a
renderer, the GPU preferences are hidden and no context is ever asked for.
Each device enabled in Preferences > GPU Rendering (several may be, stored as
``backend:id:renderer`` in ``openGLDevices``) has its own HostSupport
``ContextPool`` of at most "No. of OpenGL Contexts" contexts.

**The frame's OpenGL slot.** A frame render renders with OpenGL on one device
(``OpenGLFrameLease``), but holds no context for the frame.
``ParallelRenderArgsSetter`` creates the lease when it sets up the render args
of the tree. It is wanted only if a node of the tree will render with OpenGL: a
plug-in that needs it, or one that can use it, visited once in the tree and
without "Force caching" (what is only known later, the render window and the
render time, is assumed to allow it). So the frames that render on the CPU are
never capped by the number of contexts.

**The context of an OpenGL action.** Each OpenGL render action takes its
context when it starts, after the action's render locks (and the queues of
the actions it is nested in), last in the lock order
(``OpenGLActionContext``). An action nested in another one on the thread, or in
a frame nested in one, reuses the context the thread holds already; the
outermost action gives it back. The first context of a frame comes from
``GPUContextPool::acquire``, which tries the devices in round-robin order,
starting from the next one, and takes a free context from the first device
that has one; the frame's later actions take one of that device only. An
action that may wait and finds none waits on the first device it tried, until
a context of that device is released or the render is aborted.

**A thread that holds a context waits for nothing that may wait for a
context**, while a thread that waits for one may hold render locks; a queue of
OpenCL, Metal or CUDA makes nobody wait. What that means for the renders
upstream of a GPU action is in :ref:`maint-lock-order`.

.. list-table:: Who gets an OpenGL context in its OpenGL action
   :header-rows: 1
   :widths: 46 30 24

   * - Render
     - Context
     - Waits for one?
   * - The render of a frame by a render thread (``isFrameRender``: the
       writers' ``DefaultRenderFrameRunnable`` and
       ``DefaultScheduler::processFrame``, the Viewer's
       ``ViewerParallelRenderArgsSetter``), whose tree may render with OpenGL
     - one context of the frame's device, for the action
     - yes, with its render locks held, without the GIL
       (``AbortableRenderInfo`` wakes it on abort)
   * - The render args of actions, previews and analysis, and any render on
       the main thread
     - a free context, or none (the CPU)
     - never
   * - An OpenGL action nested in another one on the same thread, directly
       or in a nested frame render
     - the context the thread holds
     - never
   * - Another frame render nested on the same thread (the outer frame may
       hold render locks)
     - a free context, or none
     - never
   * - A tree in which no node will render with OpenGL, or OpenGL rendering
       disabled or unavailable
     - none
     - never
   * - The tiles of an ``eRenderSafetyFullySafeFrame`` effect (see
       :term:`render safety`) rendered in parallel, and the thread functions
       of the OFX multi-thread suite (``OpenGLParallelWork``)
     - none on their thread: they render on the CPU
     - never

.. mermaid::
   :alt: A render thread constructs the ParallelRenderArgsSetter of a frame.
         Its setUpTree lists the nodes of the tree and decides whether one
         will render with OpenGL, then creates the OpenGLFrameLease, which
         holds no context. renderRoI takes the render locks of a node, then,
         for an OpenGL render action, constructs an OpenGLActionContext. If
         the thread holds a context already, the action reuses it. Otherwise
         it asks GPUContextPool::acquire for one, of the frame's device if the
         frame had one, else of the next device in round-robin order. If none
         is free and the frame is a top-level frame render that may wait, it
         waits on the first device it tried, without the GIL, until a context
         is released or the render is aborted. The OpenGL render of the
         instance is an OpenGLRenderScope on that context. The outermost
         OpenGLActionContext gives the context back, which wakes an action
         waiting on that device. When the setter is destroyed, the lease
         of a render thread detaches the render clones whose detach was deferred
         to a context of the frame's device, if one is free.
   :caption: The OpenGL context of an OpenGL render action (ParallelRenderArgs.cpp,
             EffectInstanceRenderRoI.cpp, GPUContextPool.cpp).

   sequenceDiagram
       participant RT as Render thread
       participant S as ParallelRenderArgsSetter
       participant L as OpenGLFrameLease
       participant A as OpenGLActionContext
       participant GP as GPUContextPool
       participant CP as HostSupport ContextPool (one per device)
       RT->>S: construct (isFrameRender = true)
       S->>S: setUpTree(): getAllUpstreamNodesWithDependencies(), openGLNeeded
       S->>L: OpenGLFrameLease(openGLNeeded, isFrameRender, abortInfo): no context
       S->>S: setParallelRenderArgsTLS() on each node, with the lease
       RT->>RT: renderRoI(): render locks
       RT->>A: OpenGLActionContext(lease), for an OpenGL render action
       alt the thread holds a context
           A-->>RT: that context
       else
           A->>GP: acquire(key, &device, wait): the frame's device, or each from the next one
           opt none free, and wait (top-level frame render, not the main thread)
               GP->>CP: acquire(key, abort) on the first device tried, without the GIL
           end
           CP-->>A: context, or nullptr
       end
       RT->>RT: OpenGL render: OpenGLRenderScope on that context
       RT->>A: destructor (the outermost one)
       A->>GP: release(key, device): wakes an action waiting on this device
       RT->>S: destructor
       S->>L: ~OpenGLFrameLease()
       L->>GP: a render thread's frame: tryAcquire on its device, detachDeferred(context), release

**Without a context.** A plug-in that needs OpenGL and gets no context in its
action (all are used by other frames, and the render can't wait) fails for that
render only, and so do the nodes downstream, without a persistent message
(``OpenGLFrameLease::neededRenderGotNoContext()``). Only the renders that its
render is nested in on the frame's thread are downstream of it
(``OpenGLFrameLease::NodeRenderScope``, one per ``renderRoI``): the other
renders of the frame, such as another input of a node downstream, still post
their own errors. A plug-in that can also
render on the CPU (OpenGL "true", or "needed" with
``kOfxImageEffectPropCPURenderSupported`` set to "true" by the plug-in)
renders that frame on the CPU. The persistent error is for
OpenGL disabled or unavailable.

**Messages with a context.** A message or a question that a plug-in posts
with the message suite while its thread has an OpenGL context (in an OpenGL
render action, in ``kOfxActionOpenGLContextAttached`` or
``kOfxActionOpenGLContextDetached``, or in a render nested in a fetch of a
suspended OpenGL render, which reserves its context) is written to the
error log, as from any render thread, and never shown in a dialog, whether it is
posted on the instance or on the host (a NULL handle):
``OpenGLFrameLease::messageMustBeLogged()``, used by ``Node::message()``,
``Node::question()`` and ``OfxHost::vmessage()``. On the main thread, a modal
dialog would run the event loop with the context held, which could wait for the
render locks of a frame that waits for that context, detach another instance
while a detach holds the pool's lock, or make a viewer's context current in the
middle of the action.

**Only the frame's thread renders with OpenGL**, so the result
doesn't depend on the threads, and a context is never current on two threads.
The tiles and the OFX thread functions render on the CPU what they fetch (the
last row of the table). An effect with a plug-in upstream of it that can't
render on the CPU (it needs OpenGL, or sets
``kOfxImageEffectPropCPURenderSupported`` to "false", whatever GPU API it
supports: ``ParallelRenderArgs::upstreamNeedsGPU``, looked for whether or not
the frame wants OpenGL) renders its tiles on the frame's thread, one after the
other, and runs one thread function there, with ``multiThreadNumCPUs`` giving
1, as does any effect while its thread holds a context. Thread functions
that wait for each other would never return one after the other. So a tile never
waits for a context.

**Attaching and detaching instances.** The instances are attached to a context
by frame threads only, and an action renders a :term:`render clone` attached to
its context, so that an instance is not switched between contexts. They are
detached on the main thread when a node is destroyed. A render clone cleared on
a parameter change is not detached there, which would wait for the render
thread that holds the context: ``GPUContextPool::deferDetach()`` keeps it until
a frame render of a render thread on that device ends with a free context and detaches it
(``detachDeferred()``), and it is then destroyed on the main thread.

**An OpenGL render.** The OpenGL render of an instance is a ``RenderSession``
(``OpenGLRenderScope``): it attaches the instance
(``kOfxActionOpenGLContextAttached``), uploads the inputs in
``clipLoadTexture``, renders into an output texture and reads it back into the
output image. Between two connected nodes that render with OpenGL, the image
stays in its texture instead: see :ref:`maint-gpu-chains`. OpenGL renders are
still not cached. Natron sets the projection of the render window after
``setOutput()``, which third-party plug-ins expect.
``NATRON_OPENGL_RENDER_LOG=1`` (or ``NATRON_GPU_RENDER_LOG=1``, for every
GPU API) prints a line per OpenGL render action
("OpenGL render: <node> frame <t> (<renderer>)"), e.g. to check that
NatronRenderer rendered a GPU project with OpenGL, and the images that the
action copied to the GPU and back ("GPU transfers: ...").

**Texture reuse.** Each context keeps the textures of its finished renders
for the next ones (HostSupport's texture pool: the output's, and the inputs'
that the plug-in didn't free), so that a sequence of frames of one size
allocates them once, as far as they fit in the context's bound: a texture
larger than the bound is never kept, and one that doesn't fit with those
kept already is allocated again each frame (a UHD float RGBA texture is about
127 MiB, so with 2 contexts a context keeps two of them, and with 8 none).
The contexts of a device share 512 MiB
(``GPUContextPool::kTexturePoolBytesPerDevice``): each context's bound
(``Hooks::bufferPoolBytes``) is that divided by "No. of OpenGL Contexts"
when the context is created (``texturePoolBytesPerContext()``), and a context
keeps its bound when the setting changes. No context is destroyed before
Natron quits, so after the setting is raised the contexts of a device may
keep more: less than twice 512 MiB after a single raise, and at most
512 MiB × (1 + 1/2 + … + 1/8), about 1.4 GiB, when it is raised one step at
a time from 1 to 8. OpenGL deletes a texture in the context current on the
calling thread, so ``GPUContextPool::trimTexturePools()``
deletes the idle textures of the context that the calling thread holds at
once, and those of the other contexts when a thread next makes them current,
before their next render. The trims of the GPU APIs below
(``OpenGLBackend::trimBufferPools()``) run on threads that hold no context:
they call ``GPUContextPool::trimUnclaimedTexturePools()``, which deletes at
once the idle textures of the contexts that no render is lent and no thread
holds or reserves, by making each one current in turn, and those of the
others when they are next made current. The contexts to which instances are
still attached are trimmed at once too (an instance that rendered with
OpenGL stays attached to its context until its node is deleted, and a
cleared render clone until a later OpenGL frame on that device): the
instances stay attached and get no ``kOfxActionOpenGLContextDetached``, and
only the pool's idle textures are deleted, no OpenGL object of the plug-in,
so a context that no longer renders, for example after OpenGL is turned off
in the Preferences, gives its idle textures back at the next trim. A context
that renders during the trim only deletes the textures it had then, when the
render first gives one back; if it never renders again (OpenGL turned off or
its device unchecked during that render), the textures that render gives back
stay idle until the next trim (Clear All Caches, memory pressure) or until
Natron quits. The trim
runs on a thread of its own, which it waits for: the calling thread may have
a context of Qt's current (the viewer's, on the main thread), which on Linux
may be a GLX context while the pool's are EGL contexts, and HostSupport saves
and restores only a context of the pool's own API.
``flushResources`` (``OfxHost::flushOpenGLResources()``, which a plug-in
short of GPU memory calls during its render) calls ``trimTexturePools()``
on the plug-in's thread, and returns
``kOfxStatOK``, so that the plug-in retries its allocation, only if the
plug-in's context had idle textures; it doesn't destroy the idle contexts.
An OpenGL render that runs out of memory (it returns
``kOfxStatGPUOutOfMemory`` or ``kOfxStatErrMemory``, or its output or input
texture can't be made: ``OpenGLRenderScope::setOutOfMemory()``) deletes the
idle textures of its own context when the scope ends, after the render's
session gave its textures back and while the context is still current, before
Natron renders it again on the CPU; the other contexts keep theirs. An output
texture that OpenGL can't allocate is first tried once more, if the context
had idle textures, after they are deleted, as the buffer APIs' pools do.

GL entry points of the viewer and the other OpenGL widgets are loaded with
**glad** (``Global/GLIncludes.h``), from a context of Qt's with Qt's loader
(``AppManager::setOpenGLFunctionLoader()``); the renders never use glad's
functions, so glad's and HostSupport's loaders are never mixed. The viewer
widgets themselves are ``QOpenGLWidget`` subclasses (see :ref:`maint-gui`), and
share no OpenGL objects with the render contexts.

**The GPU APIs.** OpenGL is one of four GPU APIs (``Engine/GPURender.h``),
with one mechanism for all of them:

- **The order.** A node renders with the first API of its GPU API order
  (``Engine/GPUApiOrder.h``) that its plug-in supports and that every level
  allows: the Preferences (``enableGPURendering``: Enabled / Disabled /
  Disabled If Background), the project's ``gpuRendering``, the node's
  ``enableGPURendering`` (the same three values), and a device for the frame.
  Otherwise the next API, or the CPU (``chooseGPUApi()``).
  The order is a list of the four APIs and the CPU. An API below the CPU is not
  used, except if the plug-in can't render on the CPU (below): then the CPU is
  skipped, and the APIs below it come after the others
  (``GPUApiList::order()``, which ``Node::getGPUApiOrder()`` calls with the
  ``canRenderOnCPU()`` of the node's effect). It is stored as text, the same on every OS
  (``OpenCL,OpenGL,CPU,CUDA,Metal``): in the Preferences (``gpuAPIOrder``,
  by default Metal, CUDA, OpenCL, OpenGL, CPU), per plug-in ID
  (``pluginGPUAPIOrder``, lines ``<ID>=<list>``, edited in Preferences >
  Plug-ins) and per node (``gpuAPIOrder``). The most specific one that is set
  replaces the others (``Node::getGPUApiOrderList()``); an empty one means
  "same as above". When a list is read, an entry that isn't known keeps its
  place and is ignored, a missing API is not used, and a missing CPU is
  after the last entry (``GPUApiList::entries()``); a script that sets such a
  list gets a ``ValueError``. The editor (``Gui/GPUApiOrderEdit.h``) always shows
  the four APIs and the CPU, and an edited list names them all, so that a
  project has an order on any computer. An entry that isn't used is struck out;
  for a plug-in or a node, an entry that the plug-in can't render with here is in
  grey italics: an API that its descriptor doesn't declare
  (``Plugin::declaresGPUApi()``) or that has no usable device
  (``Settings::isGPUApiAvailable()``), or the CPU (in the Preferences, as far as
  the descriptor tells: ``Plugin::canRenderOnCPU()``). A plug-in may declare an
  API only if the host's property says "true", as the OpenFX Support library does
  for OpenGL; a plug-in that declares none has no list.
  The render reads the order once per frame tree
  (``ParallelRenderArgs::gpuApiOrder``).
  The CPU is refused only when
  ``kOfxImageEffectPropCPURenderSupported`` is "false" or the plug-in needs
  OpenGL, as openfx HostSupport's ``ImageEffect::canRenderOnCPU()`` decides
  (``OfxEffectInstance::canRenderOnCPU()``): a plug-in whose OpenGL is
  "needed" but that set ``kOfxImageEffectPropCPURenderSupported`` to "true"
  itself renders as one whose OpenGL is "true"
  (``Node::getCurrentOpenGLRenderSupport()``): with OpenGL when the
  GPU API order, the project, the node and the context attach allow it, else on the CPU, and on the CPU again after a
  failed OpenGL render. HostSupport departs from the spec there, with a
  warning. With the default "true", it is refused. A plug-in whose OpenGL is
  "true" also renders on the CPU when OpenGL is below it in the order.
  "needed" is a value of ``kOfxImageEffectPropOpenGLRenderSupported`` only: a
  plug-in's "needed" for OpenCL, Metal or CUDA is "true"
  (``bufferApiSupport()``), so the plug-in still renders on the CPU when
  none of them can; a plug-in that can only render
  with them sets ``kOfxImageEffectPropCPURenderSupported`` to "false". When a
  plug-in that can't render on the CPU gets no API, the message says which list
  names none of its APIs (``Node::getGPUApisNotInOrderMessage()``), else it
  names OpenGL if the plug-in needs it, else the first API it supports. A render that fails with
  an API (``kOfxStatGPURenderFailed``, ``kOfxStatGPUOutOfMemory``,
  ``kOfxStatErrMemory``, or an image that couldn't be copied to or from it)
  renders again with that API excluded (``RenderRoIArgs::excludedGPUApis``):
  the next API, or the CPU, or the render fails if the plug-in can't render on
  the CPU. The projects of Natron 2.5 have ``enableGPURendering`` only, which
  is unchanged. A node whose plug-in asks for it uses only the APIs of its
  neighbours: :ref:`maint-gpu-only-in-chain`.
- **The devices.** Each API has a backend (``GPUApiBackend``), probed once at
  startup, before the OFX plug-in scan: its devices, each with a stable key
  stored in the Preferences (``<api>Devices``, one checkbox per device, the
  software ones greyed unless the API's variable allows them), and its host
  properties ("true" when a device can render, whatever the Preferences). A
  stored device that is gone is reported in the error log; the other stored
  devices render, or the first usable device when none of them is left. The
  API's Preferences are hidden when no device can render. Natron doesn't offer
  a plug-in whose ``kOfxImageEffectPropCPURenderSupported`` is "false" when
  the host property of none of its GPU APIs is "true", nor one whose OpenGL is
  "needed" when no usable OpenGL renderer was found
  (``OfxHost::canOfferPlugin()``, the rule of openfx HostSupport's
  ``ImageEffect::canRenderOnHost()``). The plug-in scan keeps such a plug-in
  (``NatronImageEffectPluginCache``) and registers it: it is listed by
  ``natron.getPluginIDs()``, the Preferences and the documentation, but it
  isn't in the plug-in menus, and a new node of it in the project is refused,
  from the menus, Python (also a toolset, a script given on the command line
  or ``--onload``) or a paste (``Plugin::isOffered()``,
  ``createNodeInternal()``); the error log says so, and a placeholder made for
  such a node gives the reason. A project that loads, and a PyPlug's
  ``createInstance()``, keep their nodes of that plug-in, and NatronRenderer
  loads such a project. Such a node is disabled (``Node::isPluginUnavailable()``),
  as a placeholder is: it passes its input through, and its persistent message
  says why from the load on; it is enabled again when a re-probe offers the
  plug-in (``Node::refreshPluginAvailability()``), unless its Disable parameter
  is checked. A node of a plug-in that can't render on the CPU never renders on
  the CPU: when none of the GPU APIs it supports can render the frame, its
  render fails with a persistent message. A node out of the project (the
  documentation's) is made all the same. A new node gets an offered version of
  the plug-in, if one exists, and the Read and Write nodes only use the offered
  readers and writers of a format (``AppManager::getPluginBinary()``,
  ``AppManager::getReaderPluginIDForFileType()``). A re-probe of an API
  (``AppManager::reprobeGPUApi()``) applies the rule again with the new host
  properties (``AppManager::refreshOfferedPlugins()``): the error log names
  each plug-in that is now offered or no longer, and the plug-in menus are
  made again (``GuiApplicationManager::onOfferedPluginsChanged()``). The nodes
  of a plug-in that is no longer offered stay, disabled.
- **The buffer APIs** (OpenCL, Metal, CUDA: ``GPUBufferBackend``). A frame tree
  uses one device per API, chosen round-robin among the enabled devices, and
  takes a queue (or stream) from that device's unbounded pool only for its GPU
  render actions (``GPUFrameResources``). An action nested in another open
  action of the same API (a node upstream, rendered during a fetch) gets
  another queue of the same device, as HostSupport's queues serve one render
  at a time. The queues go back when the outermost action of the API ends.
  Taking one never waits. A queue that can't be created (for lack of memory,
  for example) fails only that render, which renders without the API, and
  the rest of its frame doesn't try the API again; the device is disabled for
  the session when it is lost, or after three frames in a row failed so. The
  render of an action is a session
  (``GPURenderSession``, HostSupport's ``RenderSession`` of the API): it takes
  the host's output image, gives the plug-in the API's images in
  ``clipGetImage`` (``OfxClipInstance``, also on the threads of the
  multi-thread suite, where ``SpawnedThreadEffect_RAII`` opens the session's
  scope), and copies the render window back after the action. With
  these APIs, images between nodes are in RAM (not with OpenGL, see
  :ref:`maint-gpu-chains`), and a GPU render isn't cached.
  HostSupport's ``Device`` of each device keeps the device memory of the
  finished sessions for the next ones (its buffer pool, at most 512 MiB and
  64 idle buffers per ``Device`` by default, ``Hooks::bufferPoolBytes``; for
  CUDA, the release threshold of the ``Device``'s memory pool), and the host
  staging buffers of its copies, within a bound of their own of the same size
  (Metal's texture copies; the OpenCL and CUDA copies of top-down rows, and
  OpenCL image rows that aren't a whole number of pixels apart), in system
  RAM. On Apple silicon, on integrated GPUs and on a CPU OpenCL device, the
  device memory is system RAM too, outside the RAM cache's limit. It stays
  held until ``Device::trimBufferPool()``, which frees both, or the
  ``Device``'s destruction.
  ``GPUApiBackend::trimBufferPools()`` trims every ``Device`` of the API; a
  render that runs during a trim gives its buffers back to the pool when it
  ends, after the trim. Natron trims:

  - on **Clear all caches** (``AppManager::clearAllCaches()``), before
    ``clearCaches()`` drops the OpenCL and Metal ``Device`` objects from the
    backend: one that a queue still uses goes, with what its renders give
    back, when its last queue is given back. CUDA keeps its ``Device``
    objects, so a CUDA render that ends after the trim fills its pool again;
  - when the API's **<API> Rendering** setting changes in the Preferences
    (``Settings::onKnobValueChanged()``). When the API no longer renders,
    ``GPUApiBackend::dropDevices()`` also drops its ``Device`` objects, CUDA's
    included, so the memory of the renders still running goes when they end;
  - when one of the API's device checkboxes changes;
  - when the system is short of memory (the memory pressure monitor, which
    also trims the node cache, ``AppManagerPrivate::startMemoryPressureMonitor()``);
  - after a render that ran out of GPU memory (``kOfxStatGPUOutOfMemory``,
    ``kOfxStatErrMemory``: ``GPURenderSession::setOutOfMemory()``),
    once its session has given its buffers back, on the device of its queue
    (``GPUQueueLease::trimBufferPool()``), so that the next renders, the
    plug-in's own allocations included, get that memory. The render itself
    goes on without the API, as for the other failures;
  - when a device fails: each queue that can't be created
    (``GPUApiBackend::queueFailed()``, as memory may be short), and a device
    disabled for the session after an error that lasts (``deviceFailed()``: a
    sticky CUDA error, or OpenCL broken by a faulty kernel).

  The switches of a node, a plug-in or the project don't trim: the device
  still renders the other nodes, which reuse that memory.
- **Only the frame's thread renders on a GPU**, with the whole render window
  in one action, as for OpenGL above.
- **Logging.** HostSupport's messages: errors and warnings in the error log,
  information on the terminal at startup only, debug messages to ``qDebug``.
  At startup, a line names each device found, or says that an API isn't
  available, and why (``probeGPUApi()``).
  ``NATRON_GPU_RENDER_LOG=1`` prints a line per GPU render action
  ("<API> render: <node> frame <t> (<device>)"), and one per GPU render that
  fails, with what ``chooseGPUApi()`` gives without that API ("<API> render
  failed: <node> frame <t>, next: <API>", "next: CPU", or "next: none" for a
  plug-in that can't render on the CPU, or whose error, such as
  ``kOfxStatFailed``, doesn't ask for another render), and one per render on the
  CPU that :ref:`maint-gpu-only-in-chain` explains
  ("CPU render: <node> frame <t> (not between GPU nodes, else <API>)").
  A render that didn't try
  OpenGL because every context was in use, or that gave up because an input was
  busy, prints no such line.

**Metal** (macOS only, ``Engine/GPURenderMetal.cpp``, openfx HostSupport's
Metal component, ``-DOFX_HOSTSUPPORT_METAL=ON`` on Apple platforms; the
component is Objective-C++ with ARC inside, and its headers are plain C++, so
Natron's own code stays C++). The devices are those of ``MTLCopyAllDevices()``,
the system default device first (the default device of the Preferences), with
the key ``metal:<registryID>:<name>``. ``registryID`` is "global to all tasks"
(``MTLDevice.h``) but isn't documented as kept across a restart, so a stored key
whose ``registryID`` is gone matches a device of the same name, each key its own
device (two identical GPUs). Each device gets a HostSupport Metal ``Device``,
created on first use by its ``registryID``, and its unbounded pool of command
queues. The host declares both ``kOfxImageEffectPropMetalRenderSupported`` and
``kOfxImageEffectPropMetalTextureSupported``. A plug-in gets Metal buffers by
default (on Apple Silicon they avoid a copy and a wait per input), or Metal
textures if it supports only those, or if both and **Prefer Metal textures**
(``preferMetalTextures``) is on; an output larger than 16384 pixels, the largest
Metal texture, or an input that large rendered before the action, gets buffers
when the plug-in has them, otherwise the next API or the CPU; an input that
large fetched only in the action (outside the regions of interest) can't be a
texture either, and that render goes to the next API or the CPU. On macOS,
every GPU render runs in an Objective-C autorelease pool
(``GPUAutoreleasePool``), since Natron's threads have none, and Metal, and
Apple's OpenCL and OpenGL drivers, which run on Metal, autorelease objects on
the calling thread, which would stay until the thread ends:
``renderRoI()`` opens one around the GPU part of each render (the OpenGL
context and session, or the queue and session of the other APIs), the Metal
and OpenCL backends one on each thread of the multi-thread suite (their
thread scope), and ``OpenGLFrameLease`` one around the deferred detaches of a
frame. A plug-in's own command buffer
that fails isn't seen by the host (Metal has no queue-wide error): the render
reads back what the output holds, and there is no retry unless the plug-in
returns ``kOfxStatGPURenderFailed``.

**OpenCL** (``Engine/GPURenderOpenCL.cpp``, openfx HostSupport's OpenCL
component; the OpenCL library is loaded at run time, so the build needs no
SDK). The devices are those of every platform, with the key
``opencl:<platform>:<device>`` (identical devices get ``#2``, ``#3``, in the
order of the platforms; a stored key matches the same names when its device
is gone). The CPU devices (for example PoCL's) are greyed and never render
unless ``NATRON_OPENCL_ALLOW_CPU_DEVICE=1`` is set before Natron starts. Each
device gets one OpenCL context, created on first use. A plug-in gets OpenCL
buffers, or OpenCL Images if it supports only those. Natron provides the
OpenCL program suite: the programs are built for the device of the render
of the calling thread, and their binaries are kept in the ``OpenCL`` folder
of the disk caches (the per-user cache location by default, or the folder
of ``--cache-dir``, ``NATRON_DISK_CACHE_PATH`` or the *Disk cache path*
preference), private to the user, which **Clear all caches** empties. A
faulty kernel can break OpenCL for the whole process: after a failed render,
HostSupport checks the device with a small write on a new queue, and Natron
disables it for the session if that fails too (``Device::usable()``).

**CUDA** (``Engine/GPURenderCUDA.cpp``, openfx HostSupport's CUDA component;
Linux and Windows only, nothing CUDA is built on macOS). The CUDA driver
(``libcuda.so.1``, ``nvcuda.dll`` from System32) is loaded at run time, so the
build needs no CUDA toolkit. The devices are those that CUDA enumerates,
after ``CUDA_VISIBLE_DEVICES`` and ``CUDA_DEVICE_ORDER``, with their UUID as
the key (``GPU-…``, from ``cuDeviceGetUuid_v2``, which is also the UUID of a
MIG instance). A stored UUID that is gone matches nothing else: two identical
GPUs must not swap silently. Each device's primary context is retained while
the device is used, and is current during the session (HostSupport's
``ContextScope``) and on the threads of the multi-thread suite
(``GPUBufferBackend::threadScope()``). Without it, the plug-in's kernels on
those threads run on device 0. The queue of a frame is a HostSupport
``CUDA::Stream`` (``CU_STREAM_NON_BLOCKING``). The session opens it, and the
plug-in gets it (``kOfxImageEffectPropCudaStream``) only if the plug-in also
supports streams; ``readOutput()`` waits for it. A sticky CUDA error (for
example ``CUDA_ERROR_ILLEGAL_ADDRESS`` from a plug-in's kernel) breaks the
device's context for the whole process. ``deviceFailed()`` then disables the
device for the session (``disableDevice()``, with a warning). The render that
got it renders again without CUDA, and the next frames use the other enabled
devices. When the plug-in supports streams and the driver has the
stream-ordered allocator, a session's device memory is allocated and freed on
its stream, from the ``Device``'s memory pool. Otherwise HostSupport frees it
with ``cuMemFree``, which waits for the device's other streams, so frames
rendered in parallel on one GPU wait for each other at the end of each CUDA
node. The tests use a fake
CUDA driver (``Tests/FakeCUDA``), a library that both the ``Tests`` binary
(through ``setCUDAProcAddressForTests()`` and
``AppManager::reprobeGPUApi()``) and the test plug-in load, so they run on any
Linux or Windows machine. ``NATRON_TESTS_CUDA_REAL=1`` runs them on the
machine's CUDA driver.

.. _maint-gpu-only-in-chain:

GPU only between GPU nodes
--------------------------

The images between two nodes are in RAM, except between two nodes that render with
OpenGL (:ref:`maint-gpu-chains`), so a GPU render costs the copies of its inputs to
the GPU and of its output back. For a merge, a crop or a grade, that is
more than the whole render on the CPU. Even when images stay on the GPU between two
GPU nodes, such an effect is only worth rendering there if its neighbours do:
elsewhere it adds copies. Only the plug-in knows that it is such an effect, and only
the host knows the neighbours. So the plug-in sets
``kNatronOfxImageEffectPropGPUOnlyInChain`` to 1 (``ofxNatron.h``), on its descriptor
or on an instance, and Natron applies the rule (``Engine/GPUOnlyInChain.h``).

**The rule.** The node renders with a GPU API if one of its image inputs and one of
its readers render with this API, directly or through other nodes that the rule
applies to. A mask isn't an image input, but a node that only reads a mask from it is
a reader. The node takes the first API of its GPU API order that satisfies this, else
the CPU.

``Node::isGPUOnlyInChain()`` says whether the rule applies to a node. It doesn't:

- when the plug-in can't render on the CPU: the node renders on the GPU, as ever;
- when the node or its plug-in has its own GPU API order: the user's list is followed
  as it is. The list of the Preferences is the same for all the nodes, so it doesn't
  say anything about this one, and the rule applies.

**When.** ``ParallelRenderArgsSetter::updateNodesRequest()`` applies it after the
request pass, before any render, with ``applyGPUOnlyInChain()``. The request pass
records what each (node, time, view) reads (``FrameViewRequest::inputs``). It already
knows the nodes that are identities there, the disabled ones included: they have no
API, and the node that reads one reads what it gives. The groups aren't in the request,
only the nodes inside. The nodes that the rule doesn't apply to are placed first, each
with the API that it will render with (``usableGPUApis()``: its order, the support of
the instance at that time, the switches, and no GPU for a render that must be cached).
``gpuOnlyInChainApis()`` then makes two passes over the graph, for all the APIs
together:

.. mermaid::
   :alt: From the sources to the root, a node that the rule applies to keeps the
         APIs of its image inputs. Then from the root to the sources, it keeps, among
         these, the APIs of its readers.
   :caption: The two passes, with G a GPU node, C a CPU node, and a, b, c nodes that
             the rule applies to: a and b render on the GPU, c on the CPU.

   flowchart LR
       G1[G] -->|"1: GPU"| a
       a -->|"1: GPU"| b
       b -->|"1: GPU"| G2[G]
       G2 -->|"1: GPU"| c
       c --> C[C: viewer, writer]
       G2 -.->|"2: GPU"| b
       b -.->|"2: GPU"| a
       C -.->|"2: CPU"| c

The graph has no cycle, so each pass visits each connection once, and the order of the
nodes doesn't change the answer. It is in ``FrameViewRequest::gpuOnlyInChain``, which
``renderRoI()`` reads when it chooses the API. A request without a node that the rule
applies to returns before the first pass, and nothing changes in its render.

**What it doesn't know.** The answer comes before the renders, from the graph, the
settings and the devices, never from the cache or from timings:

- a render without a request pass (an analysis, an image that an overlay asks for), or
  of a frame that isn't in the request, uses the CPU, and the log doesn't say why. So
  does a view other than the first of a plug-in whose views differ only by the planes
  that it passes through (``kFnOfxImageEffectPropViewInvariance`` 1), which renders the
  first view instead;
- a node asked at another time than its reader's renders on the CPU, to be cached, and
  counts as a CPU node, unless it can't render there;
- a node that the rule applies to and that several nodes read renders on the CPU too, to be
  cached, also when they read it through a Dot or a disabled node;
- when a GPU render fails, this node renders again with the next API that satisfies the
  rule, or on the CPU, and the answers of the others don't change;
- an image larger than the OpenGL textures, several output planes, a device lost in this
  frame, or a plug-in that refuses a frame in its render action are found in the render: a
  neighbour that the passes took for a GPU node then renders on the CPU. The image is
  right, with more copies;
- a GPU node that the rule doesn't apply to (without the property, or with its own GPU API
  order) and that several nodes read through a Dot or a disabled node still renders on the GPU, once per reader: the number of visits that
  ``renderRoI()`` checks stops at the Dot.

The engine depends on the root of the render: a node may render on the CPU when the
viewer shows it, and its cached image then serve a render where it would have been on
the GPU. The keys of the cache don't hold the engine, for this rule as for the GPU API
order.

.. _maint-renderroi-example:

Worked example: the life of a ``renderRoI`` call
------------------------------------------------

To make the pipeline concrete, here is the actual path a single request takes
through ``EffectInstance::renderRoI`` (in ``EffectInstance.h`` and
``EffectInstanceRenderRoI.cpp``), in the order of the code. Method and enum
names below are the real ones, so you can follow along in the source.

Suppose the Viewer needs the visible region of a Blur node at frame 10.

.. mermaid::
   :alt: The caller installs the ParallelRenderArgs and runs the request pass,
         then calls renderRoI on node N. N reads its ParallelRenderArgs from
         the TLS, gets its region of definition, and checks identity: if
         identity, it calls renderRoI on the identity input and returns.
         Otherwise it concatenates transforms, computes the RoI and looks up
         the cache. It gets the frames needed and marks the rectangles left to
         render. If some are left, it renders its inputs through
         renderInputImagesForRoI and treeRecurseFunctor, which call renderRoI
         on input I, then renderRoIInternal calls beginSequenceRender, the
         render action on each rectangle (in parallel if the effect is fully
         safe) and endSequenceRender. In all cases it then waits for the
         rectangles rendered elsewhere, unmarks them, and returns
         eRenderRoIRetCodeOk.
   :caption: The life of a renderRoI call (EffectInstanceRenderRoI.cpp,
             EffectInstance.cpp, ParallelRenderArgs.cpp).

   sequenceDiagram
       autonumber
       participant C as Caller (Viewer or writer task)
       participant N as EffectInstance N
       participant K as AppManager caches
       participant I as EffectInstance I (input)
       participant P as Render action (OFX plug-in or C++)
       C->>C: ParallelRenderArgsSetter, computeRequestPass()
       C->>N: renderRoI(args, &planes)
       N->>N: ParallelRenderArgs from the TLS
       N->>N: getRegionOfDefinition_public()
       N->>N: isIdentity_public()
       alt identity
           N->>I: renderRoI() on the identity input
           I-->>N: image
           N-->>C: eRenderRoIRetCodeOk
       end
       N->>N: tryConcatenateTransforms(), RoI (clipped if tiles are supported)
       N->>K: getImageFromCacheAndConvertIfNeeded()
       K-->>N: cached image and its bitmap, if any
       N->>N: getFramesNeeded_public(), markImageAsBeingRendered()
       opt rectangles left to render
           N->>N: optimizeRectsToRender() (paint strokes only)
           N->>I: renderInputImagesForRoI() → treeRecurseFunctor() → renderRoI()
           I-->>N: input images (kept in the TLS)
           N->>N: renderRoIInternal(): beginSequenceRender_public()
           loop each rectangle, in parallel if eRenderSafetyFullySafeFrame
               N->>P: tiledRenderingFunctor() → renderHandler() → render_public()
           end
           N->>N: endSequenceRender_public()
       end
       N->>N: waitForPendingRegions(), unmarkImageAsBeingRendered()
       N-->>C: eRenderRoIRetCodeOk

1. **The call.** ``ViewerInstance::renderViewer_internal`` has installed the
   ``ParallelRenderArgs`` and run the request pass (see above), then calls
   ``blur->renderRoI(args, &planes)`` with a ``RenderRoIArgs`` describing time
   10, the view, the mip-map level, the region of interest and the desired
   planes and bit depth. The function returns a ``RenderRoIRetCode`` —
   ``eRenderRoIRetCodeOk``, ``eRenderRoIRetCodeAborted`` or
   ``eRenderRoIRetCodeFailed``. If the Blur is a render clone, the call is
   forwarded to the main instance. ``renderRoI`` then fetches its
   ``ParallelRenderArgs`` from the TLS.

2. **Region of definition.** ``getRegionOfDefinition_public`` gives the Blur's
   RoD for these args (unless the caller passed a precomputed one).

3. **Pass-through planes.** Planes that the Blur does not produce itself are
   fetched directly from its pass-through input with ``renderRoI``.

4. **Identity check.** ``isIdentity_public``: if the Blur is a pass-through for
   these args (e.g. size 0, or disabled), it does not render at all — it calls
   ``renderRoI`` on the identity input and returns that (the "Check if effect
   is identity" block).

5. **Transform concatenation.** If the preference is enabled, consecutive
   transform nodes are merged (``tryConcatenateTransforms``), so the image is
   resampled only once. The image also gets the edge handling of the folded
   node closest to the source whose edge handling isn't "none"
   (``kNatronOfxImageEffectPropTransformEdges``: Black Outside or Extend
   Edges), which the receiving plug-in may apply instead of its own. When the
   receiver repeats the source's edges (a folded Extend Edges, or a folded value
   of 0 and the receiver's transform action reports an edge value that isn't
   Black Outside, or fails for a receiver that only applies transforms),
   ``transformInputRois`` clamps its region of interest, mapped
   by the inverse of the folded matrix, into the source's RoD
   (``clampRoIToSourceEdges``). On each side of each axis where the region's
   near end is before the RoD's edge plus a strip 2 source pixels thick
   (clipped to the RoD), the region gets that strip added, instead of being left empty or thinner there;
   elsewhere it is unchanged, and still intersected with the RoD. A larger
   region never gets fewer pixels. These are the rules of openfx-supportext's
   own clamp, which this one replaces. A region that falls outside the source
   becomes the source's edge strip, which the source and its own inputs then
   render. The
   same clamp applies with nothing folded, to the transform input of a node
   whose own edge value isn't Black Outside. That is a node that can
   transform, when its transform action succeeds in a non-draft render, or a
   node that only applies transforms: a masked Transform or CornerPin, or a
   Distortion plug-in such as LensDistortion, whose edge value counts as
   repeating when its transform action fails or doesn't exist. The clamp is
   done by ``clampOwnTransformInputRoI``, from ``getInputsRoIsFunctor``, and
   from ``renderInputImagesForRoI`` in a render without a request pass, such
   as the tracker's. A plug-in can then leave its region of interest where its
   transform maps it, on a host that sets
   ``kNatronOfxImageEffectHostPropSupportsTransformEdges``, and Natron is the
   one that clamps it. A plug-in that clamps its own region (the released
   openfx-supportext Transform3x3 does, against the RoD it sees) gets it
   clamped again by Natron. With nothing folded, that changes nothing: its
   region already holds the strip. With a fold, its tiles get source pixels
   instead of none, but can still differ from a whole-frame render, because
   its own clamp moved the region to the edge of the folded node's RoD; a
   plug-in that leaves the clamp to the host doesn't have that problem.
   ``transformInputRois`` runs in the request pass (``getInputsRoIsFunctor``)
   and in a render without one (``renderInputImagesForRoI``): either way, the
   folded input's region goes to the source of the fold, where it is merged
   with the region of any other input that reads that source directly.
   Then the RoI is computed: if the effect supports tiles, the requested RoI is
   clipped to the image bounds; otherwise the RoI becomes the full image bounds.

6. **Cache lookup.** ``shouldCacheOutput`` decides whether the result goes to
   the cache (see :ref:`maint-cache`). The cache key is built from the node
   hash and the args, and ``getImageFromCacheAndConvertIfNeeded`` looks for an
   existing image (in draft mode, the full-quality image is looked up first);
   an image of a higher resolution can be downscaled. The image's **bitmap**
   records which pixels are already valid, so only the missing rectangles are
   rendered. A full hit does not return here: it still goes through steps 7
   and 8, finds nothing left to render, skips the inputs and the render, ends
   with ``eRenderRoIStatusImageAlreadyRendered`` and still waits for the pixels
   that other threads are rendering (step 11).

7. **Frames needed.** ``getFramesNeeded_public`` (or the result of the request
   pass) says which frames of which inputs the Blur needs.

8. **What is left to render.** For a cached image, an
   ``ImageBitMapMarker_RAII`` calls ``markImageAsBeingRendered``: it returns
   the rectangles that are neither rendered nor being rendered by another
   thread, and marks them as being rendered by this one. Only during a paint
   stroke, when the effect supports tiles and its inputs include a mask or
   have different regions of definition (``tryIdentityOptim``),
   ``optimizeRectsToRender`` splits these rectangles and marks the parts that
   are identity.

9. **Input images.** ``renderInputImagesForRoI`` asks for the regions of
   interest of the inputs (``getRegionsOfInterest_public``, unless the request
   pass already has them) and calls ``treeRecurseFunctor``, which calls
   ``renderRoI`` on each input for each frame needed. This recursion is what
   walks the graph toward the readers. The input images are kept in the TLS,
   where the render action finds them (``EffectInstance::getImage``).

10. **Render.** The output planes are allocated (in the cache, or not), and
    ``renderRoIInternal`` calls ``beginSequenceRender_public``, then
    ``tiledRenderingFunctor`` on each rectangle, then
    ``endSequenceRender_public``. The rectangles are rendered in parallel with
    ``QtConcurrent::mapped`` only if the effect's :term:`render thread safety` is
    ``eRenderSafetyFullySafeFrame``, there is more than one rectangle and the
    render is not on the GPU; otherwise they are rendered one after the other.
    Around ``renderRoIInternal``, ``renderRoI`` holds the lock that the thread
    safety asks for (see :ref:`maint-ofx-threading`): ``eRenderSafetyUnsafe``
    takes the node's ``getRenderInstancesSharedMutex()``, then the plug-in's
    lock (``Plugin::getPluginLock()``: one render at a time for all its
    instances);
    ``eRenderSafetyInstanceSafe`` renders in a render clone
    (``getOrCreateRenderInstance()``) and takes the node's
    ``getRenderInstancesSharedMutex()``, which all its clones share. The fully
    safe levels take no lock, except that an OpenGL render of an effect without
    concurrent OpenGL renders also uses a render clone, and takes the node's
    mutex when the main instance renders.
    ``tiledRenderingFunctor`` calls ``renderHandler`` (``EffectInstance.cpp``),
    which calls ``render_public`` and so the effect's ``render`` action. For
    OpenFX nodes, ``OfxEffectInstance::render`` calls the plug-in's render
    action (see :ref:`maint-openfx`); for built-ins it runs the native C++ code.
    ``renderRoIInternal`` returns a ``RenderRoIStatusEnum``
    (``eRenderRoIStatusImageAlreadyRendered``, ``…ImageRendered``,
    ``…RenderFailed``, ``…RenderOutOfGPUMemory``).

11. **Concurrency: "being rendered elsewhere".** If another thread was
    rendering part of the RoI, the marker first releases this thread's
    rectangles (``releaseImageRects``: marked as rendered if the render
    succeeded, cleared otherwise), then waits for the rectangles of the other
    threads (``waitForPendingRegions`` → ``waitForImageBeingRenderedElsewhere``).
    Otherwise its destructor releases them. They are cleared, not marked as
    rendered, if the render was aborted or failed, or if an exception is
    thrown; the destructor then drops the reference to the image
    (``unmarkImageAsBeingRendered``). If the wait ends with pixels still
    missing (another thread released its rectangles without rendering them),
    ``renderRoI`` calls itself again to render them (at most three times).
    This keeps concurrent renders from duplicating work.

    A thread never waits for its own rectangles: they are released before it
    waits for the others. The reference count of the images being rendered is
    only changed under ``imagesBeingRenderedMutex``, and no thread waits for an
    image's ``ImageBeingRendered::lock`` while holding that mutex.

    A render that stops with the CPU idle is waiting, not busy: this wait,
    a cache entry and the scheduler's condition variables are the places to
    check, against the lock order of :ref:`maint-threading`. The *Render
    soak* workflow (``render_soak.yml``, see :doc:`github-builds`) renders for
    hours and saves the backtraces of all the threads of a render that stops
    making progress, and :ref:`maint-debugging` lists the other tools.

    **Render locks.** The render action of an Unsafe or Instance-safe effect
    runs under its node's render lock, and that of an Unsafe plug-in also under
    the plug-in's lock, which is released while the action renders upstream or
    waits for other threads; a GPU render also holds a context or a queue. The
    rules, the lock order and the known exceptions are in
    :ref:`maint-lock-order`.

    When ``renderRoI`` is called from ``getImage`` and the cached image is too
    small, the image is copied into a larger one (``copyAndResizeIfNeeded``)
    that replaces it in the cache. The pixels other threads are rendering into
    the old image are cleared in the copy, and this thread renders them itself;
    the marker is then created on the copy, after it is allocated.

12. **Return.** An aborted render returns ``eRenderRoIRetCodeAborted``; a failed
    one throws; a render that ran out of GPU memory is retried on the CPU.
    Otherwise the rendered pixels are already in the (cached) image, with its
    bitmap updated, and ``renderRoI`` returns ``eRenderRoIRetCodeOk``. The
    Viewer then converts the result into a ``FrameEntry`` texture, which has
    its own cache.

Throughout, the per-frame context (hashes captured up front, the abort flag,
statistics) is read from the thread-local ``ParallelRenderArgs``, not from live
node state. That is what keeps these steps consistent even if the user changes
a parameter mid-render — and why bypassing that TLS is a classic source of
render bugs.
