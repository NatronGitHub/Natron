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
  again.

Aborting renders
----------------

Because feedback must be immediate, any in-flight render can be **aborted**.
``AbortableRenderInfo`` tracks whether a given render has been cancelled;
render code polls it and unwinds cleanly. When you write a long-running loop in
render code, check the abort flag periodically — a render that ignores aborts
makes the whole UI feel stuck.

Deep graphs and the stack
-------------------------

``renderRoI``, ``getRegionOfDefinition_public``, the request pass
(``getInputsRoIsFunctor``) and ``getFrameRange_public`` (#1846) recurse
upstream, once per node, using a few KB of
stack per node. The threads that render have stacks of
``getRenderThreadStackSize()`` bytes (``ThreadPool.h``), enough for chains of a
few thousand nodes. A ``GraphDepthGuard`` (``GraphDepthGuard.h``) at the start
of each of these recursive calls stops the traversal when less than a safety
margin is left on the stack of the thread: the call returns a failure, every
guarded call of the thread then fails until the outermost one returns, and the
outermost guard sets the "Node graph too deep" persistent message on its node,
instead of crashing (#1440). Nothing computed while a guard has tripped is
cached: the ``ActionsCache`` setters and ``renderRoI`` check
``GraphDepthGuard::hasFailed()``. A new recursive traversal that walks upstream
must either be iterative (like ``isFrameVaryingOrAnimated_Recursive``) or create
a guard, and code that would treat a failure as an empty result (an empty RoD,
for example) must check ``GraphDepthGuard::hasFailed()``. This also applies to
the traversals that walk downstream. Iterative traversals (#1611): the
upstream walk of ``ParallelRenderArgsSetter``, which runs before the guards,
and the users of ``visitNodesDepthFirst`` (``Node.cpp``): the hash propagation,
the downstream walk of ``Node::shouldCacheOutput`` (in ``renderRoI``, not
guarded), the clearing of messages upstream of the viewer and the refresh of
the previews. They keep the order of the recursions they replaced, which the
hashes depend on (see :ref:`maint-cache`). Also iterative (#1628), in the
order of the recursions they replaced: the refresh of the input-related data on
connection and project load (the marking downstream, a ``visitNodesDepthFirst``
user, the walk downstream of
``Node::refreshInputRelatedDataRecursiveInternal`` and the walk upstream of
``Node::refreshInputRelatedDataInternal``; the walk downstream also visits the
nodes that the walk upstream refreshed, so that their other outputs are
refreshed too, #1951), the split of the nodes into trees
on project load (``Project::extractTreesFromNodes``), and the RotoPaint stroke walks
(``Node::getNodesOnPathsUpstreamTo``), which visit each node once instead of
once per path, which was exponential on chains of diamonds. Also iterative
(#1950), in the same order: the walks downstream to the Viewers and the output
nodes (``Node::getConnectedViewers`` and ``Node::getConnectedOutputNodes``,
``visitNodesDepthFirst`` users run on every connection), and the Gui copy of
the split into trees, used by the node graph's Extract command
(``addTreeInputs`` in ``Gui/NodeGraphUndoRedo.cpp``). Also iterative (#1988):
the refresh of the metadata downstream after a metadata-changing edit
(``EffectInstance::refreshMetadata_recursive``), whose explicit stack keeps
the ``ClipPreferencesRunning_RAII`` guard of each node on the path set while
its outputs are refreshed, as the recursion did, and which follows the
outputs of the input-related data walks, so that the Group, Input and Output
nodes of nested Groups are refreshed too.

The cache
---------

Rendered images are kept in the caches owned by ``AppManager`` (node images,
``DiskCache`` node images and Viewer textures), under a hash that changes
whenever a parameter or an input changes. See :ref:`maint-cache`.

.. _maint-gpu-contexts:

GPU rendering contexts
----------------------

Some rendering (and all viewer display) uses OpenGL. The off-screen contexts of
the renders are openfx HostSupport's (``openfx::HostSupportOpenGL``,
``ofxhOpenGLContext.h``, `#1984 <https://github.com/NatronGitHub/Natron/issues/1984>`_),
with its backends: EGL devices, EGL surfaceless, then GLX on Linux and BSD
(no window system needed, so Wayland and headless NatronRenderer work
alike), CGL on macOS, WGL on Windows. ``Engine/GPUContextPool.h`` holds
Natron's side:

- ``GPUContextPool::probe()`` lists the renderers once, at startup, before the
  OFX plug-in scan. Software renderers (llvmpipe, the Apple Software Renderer)
  are refused unless ``NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1``
  (`#2083 <https://github.com/NatronGitHub/Natron/issues/2083>`_). Without a
  renderer, the GPU preferences are hidden and no context is ever asked for.
- Each device enabled in Preferences > GPU Rendering (several may be, stored as
  ``backend:id:renderer`` in ``openGLDevices``) has its own ``ContextPool`` of
  at most "No. of OpenGL Contexts" contexts. Each frame renders on one device.
- A frame render takes one context for its whole tree when it starts
  (``OpenGLFrameLease``, in ``ParallelRenderArgsSetter``), before any render
  lock, and only if a node of the tree will render with OpenGL: a plug-in that
  needs it, or one that can use it, visited once in the tree and without
  "Force caching" (what is only known later, the render window and the render
  time, is assumed to allow it). So the frames that render on the CPU are never
  capped by the number of contexts. Only the render of a frame by a render
  thread waits for a context, without the GIL and with its abort; the render
  args of actions, previews, analysis and the main thread take a free one or
  none. A frame render nested on the same thread reuses it; one nested in a
  frame that took none takes a free one.
- A plug-in that needs OpenGL and gets no context for this render (all are
  used by other frames, and the render can't wait) fails for that render only,
  and so do the nodes downstream, without a persistent message
  (``OpenGLFrameLease::neededRenderGotNoContext()``). The persistent error is
  for OpenGL disabled or unavailable.
- Only the frame's thread renders with OpenGL
  (`#1927 <https://github.com/NatronGitHub/Natron/issues/1927>`_): the tiles of
  a fully safe frame effect rendered in parallel, and the thread functions of
  the OFX multi-thread suite, render on the CPU what they fetch
  (``OpenGLParallelWork``), on whatever thread they run, so the result doesn't
  depend on the threads. An effect with a plug-in that needs OpenGL upstream of
  it renders its tiles on the frame's thread, one after the other, and runs
  one thread function there, with ``multiThreadNumCPUs`` giving 1
  (`#2131 <https://github.com/NatronGitHub/Natron/issues/2131>`_: thread
  functions that wait for each other would never return one after the
  other). So a context is never current on two threads, a tile never
  waits for the frame's context, and the instances are attached by frame
  threads only (they are detached on the main thread when a node is
  destroyed, and a :term:`render clone` cleared on a parameter change is detached by
  the next frame of a render thread that waits for its context, then destroyed
  on the main thread).
- The OpenGL render of an instance is a ``RenderSession``
  (``OpenGLRenderScope``): it attaches the instance
  (``kOfxActionOpenGLContextAttached``), uploads the inputs in
  ``clipLoadTexture``, renders into an output texture and reads it back into
  the output image. Images between nodes are always in RAM (OpenGL renders are
  still not cached, as before). Natron sets the projection of the render window
  after ``setOutput()``, which third-party plug-ins expect.
  ``NATRON_OPENGL_RENDER_LOG=1`` prints a line per OpenGL render action
  ("OpenGL render: <node> frame <t> (<renderer>)"), e.g. to check that
  NatronRenderer rendered a GPU project with OpenGL.

GL entry points of the viewer and the other OpenGL widgets are loaded with
**glad** (``Global/GLIncludes.h``), from a context of Qt's with Qt's loader
(``AppManager::setOpenGLFunctionLoader()``); the renders never use glad's
functions, so glad's and HostSupport's loaders are never mixed. The viewer
widgets themselves are ``QOpenGLWidget`` subclasses (see :ref:`maint-gui`), and
share no OpenGL objects with the render contexts.

The preferences extend to the other GPU APIs (OpenCL, Metal, CUDA,
`#1985 <https://github.com/NatronGitHub/Natron/issues/1985>`_ to
`#1987 <https://github.com/NatronGitHub/Natron/issues/1987>`_) the same way:
per API, an ``enable<API>Rendering`` choice (Enabled / Disabled / Disabled if
background), a device list stored by stable identity, and on each node, under
``enableGPURendering``, one checkbox per API the plug-in supports. An API is
used only if all levels allow it, in the order CUDA, Metal, OpenCL, OpenGL;
otherwise the next one, or the CPU. Knobs are saved by name, so old projects get
the defaults, and older versions ignore the new knobs.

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
   resampled only once. Then the RoI is computed: if the effect supports
   tiles, the requested RoI is clipped to the image bounds; otherwise the RoI
   becomes the full image bounds.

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
    safety asks for: ``eRenderSafetyUnsafe`` takes the plug-in's lock
    (``Plugin::getPluginLock()``: one render at a time for all its instances);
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

    Until 2.6, this could hang
    (`#811 <https://github.com/NatronGitHub/Natron/issues/811>`_):

    - a thread waited for its own rectangles, which were only marked as
      rendered after the wait, so two threads waiting on the same image waited
      for each other forever;
    - the reference count of the images being rendered was racy
      (`#1127 <https://github.com/NatronGitHub/Natron/issues/1127>`_): an entry
      could be erased while another thread used it, and that thread's
      rectangles then stayed ``PIXEL_UNAVAILABLE`` forever. The count is now
      only changed under ``imagesBeingRenderedMutex``, and no thread waits for
      an image's ``ImageBeingRendered::lock`` while holding that mutex.

    The CPU-idle stall of
    `#248 <https://github.com/NatronGitHub/Natron/issues/248>`_ may be related
    (see :ref:`maint-issue-triage`).

    **Render locks.** These locks guard the plug-in code of the render
    action, not data. The render action of an Unsafe or Instance-safe effect
    (or of an effect without concurrent OpenGL renders, on its main instance)
    runs under the node's lock (``Node::getRenderInstancesSharedMutex()``), so
    it never runs twice at the same time on the node. That of an Unsafe
    plug-in also runs under the plug-in's lock (``Plugin::getPluginLock()``,
    shared by all its instances), taken after it. The action may render
    images upstream: ``getImage`` of an image that was not rendered before the
    action (a frame not asked for in ``getFramesNeeded``, a larger region), or
    an identity tile. The lock order: node locks are taken from downstream to
    upstream, following the graph, and are held during the whole action; a
    plug-in lock is taken last, and released while the thread renders upstream
    or waits for the pixels of other threads. The nested ``renderRoI``
    releases it (``UpstreamRenderLockRelease`` and ``RenderLock`` in
    ``EffectInstanceRenderRoI.cpp``) before it renders anything or waits for
    other threads, and takes it again when it returns. The locks of Unsafe
    plug-ins are shared by nodes anywhere in the graph: holding one while
    waiting upstream could deadlock two renders
    (`#1614 <https://github.com/NatronGitHub/Natron/issues/1614>`_). The code
    of an Unsafe plug-in still never runs on two threads at once, but a render
    of another node of the plug-in may run while an action waits in
    ``clipGetImage``.

    **GPU renders** (`#1998 <https://github.com/NatronGitHub/Natron/issues/1998>`_).
    A GPU render holds GPU resources during its action: a GPU context (or
    queue) current for the frame, and the instance's attachment to it
    (HostSupport's ``Attachment``, which may make the instance wait for the
    renders on another context before it attaches it to this one). Where the
    context goes in the lock order depends on how it is shared:

    - **A context shared by the renders of several frames, taken during the
      frame** (Natron's contexts before #1984). Such a context is a lock taken after render locks, so the
      rule is: **a thread that holds it never waits for a render lock or for
      the pixels of another thread**, and a thread that waits for it may hold
      render locks. An effect takes its render locks for its own GPU render
      without holding the context (it releases it, takes the locks, then takes
      it again), and releases it before it waits for pixels that another
      thread is rendering. Inside a GPU render action the context can't be
      released (the plug-in's GPU state is in it): the images rendered upstream
      for that action never wait. Their render locks are only tried and never
      released, and pixels being rendered by another thread are not waited
      for. When an upstream render would have to wait, the input fetch fails
      (``kOfxStatErrMemory``). The renders on the way are then neither cached
      nor reported as failures, and the effect renders the frame again without
      the GPU, by the same rule as an input texture that can't be allocated
      (`#1945 <https://github.com/NatronGitHub/Natron/issues/1945>`_,
      `#1980 <https://github.com/NatronGitHub/Natron/issues/1980>`_). A plug-in
      that can only render on the GPU fails then. The plug-in lock of a GPU
      render is never released: taking it back would wait with the context
      held.
    - **A context (or queue) leased exclusively for a whole frame** (a pool
      that gives each frame render its own: openfx HostSupport's
      ``ContextPool::Lease``, or a CUDA stream, OpenCL queue or Metal command
      queue pool). The lease is taken before the frame takes any render lock,
      and never by a thread that holds one: it is first in the lock order. Its
      holder may then wait for render locks and pixels. A pool that makes
      frames wait for a lease must not be entered with render locks held.
      Natron's OpenGL contexts are leased this way (``OpenGLFrameLease``,
      asserted in debug builds). Inside a GPU render action the context is
      current or reserved, and an instance attached to it elsewhere waits for
      it, so Natron keeps the rules above as a backstop: the renders upstream
      of the action never wait, and the plug-in lock of a GPU render is never
      released.

    Known exceptions: the threads of the OFX multi-thread suite and the tile
    threads of an ``eRenderSafetyFullySafeFrame`` effect have neither the render
    locks nor the GPU-action state of the thread that started them, while that
    thread holds them: an upstream render on such a thread waits as usual. They
    never use OpenGL (``OpenGLParallelWork``), so they hold no context.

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

.. toctree::
   :maxdepth: 1

   cache
