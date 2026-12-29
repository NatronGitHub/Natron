.. _maint-threading:

=================
Threads and locks
=================

Deadlocks, lost wake-ups and changes made on the wrong thread are a recurring
class of bugs in Natron. This chapter is the one place where the threading
rules are stated. Check every change to render, scheduler, knob, cache, GPU or
Python code against it.

The chapter goes from the threads to the rules that tie them together. It
first lists the threads and what each one may touch, the main thread first.
It then describes what the render threads share: the global thread pool and
the thread-local storage, and how Natron meets the threading rules of the
OpenFX standard. The next two sections are about the main thread: how the
other threads hand work to it, and its event loop and timers, which differ
between the GUI and the background mode. Then come the lock order, the Python GIL,
which has its place in that order, and aborts. The chapter ends with the
common mistakes, a checklist for a change, and the tools to debug a stall.

How a frame is rendered is in :ref:`maint-rendering`; this chapter only says
which thread does what, and which locks it holds while it does it.

.. _maint-threads:

The threads
-----------

.. list-table:: Natron's threads
   :header-rows: 1
   :widths: 26 40 34

   * - Thread
     - What it runs
     - Where
   * - **The main thread**
     - The project, the nodes and their knobs, the GUI and the viewers' OpenGL,
       the OFX main-thread actions, Python scripts and callbacks, the
       destruction of effects. In GUI mode it runs the Qt event loop; in
       background mode (``NatronRenderer``, ``Natron -b``) it runs none (see
       :ref:`maint-event-loop`)
     - ``qApp->thread()``
   * - **Output schedulers**: ``DefaultScheduler`` (writers),
       ``ViewerDisplayScheduler`` (Viewer playback)
     - Schedule a range of frames, start the render threads, and give the
       rendered frames out in order: a writer's on the scheduler thread, the
       Viewer's on the main thread (``requestExecutionOnMainThread``)
     - ``OutputSchedulerThread`` (``OutputSchedulerThread.h``), a
       ``GenericSchedulerThread``
   * - **Render threads** (``RenderThreadTask``)
     - One frame at a time (``pickFrameToRender()``):
       ``DefaultRenderFrameRunnable`` for a writer,
       ``ViewerRenderFrameRunnable`` for the Viewer
     - ``OutputSchedulerThread.cpp``; ``QThread`` and ``AbortableThread``
   * - **The current-frame scheduler**
       (``ViewerCurrentFrameRequestScheduler``)
     - Coalesces the Viewer's current-frame requests (scrubbing, parameter
       edits). Each render is a ``RenderCurrentFrameFunctorRunnable`` on the
       global thread pool, or on ``ViewerCurrentFrameRequestRendererBackup``
       when the pool is nearly full, while painting or while tracking; on the
       main thread when multi-threading is off
       (``Settings::getNumberOfThreads()`` is -1)
     - ``OutputSchedulerThread.cpp``
   * - **Tile workers**
     - The rectangles of an ``eRenderSafetyFullySafeFrame`` effect, in
       parallel (``QtConcurrent::mapped``), on the CPU only (see
       :ref:`spawned threads <maint-spawned-threads>`)
     - ``EffectInstanceRenderRoI.cpp``; the global ``QThreadPool``
       (``ThreadPool.h``: its threads are ``AbortableThread``\ s when Qt is
       built with ``QT_CUSTOM_THREADPOOL``)
   * - **OFX multi-thread suite threads**
     - The thread functions of ``OfxHost::multiThread()``, all at the same
       time: on threads of the global pool if free, else on ``OfxThread``\ s
       (the last one on the calling thread), or each on a new ``OfxThread``
       when the thread pool is off; on the CPU only. Or a single function,
       told it is the only one, on the calling thread (see
       :ref:`spawned threads <maint-spawned-threads>`)
     - ``OfxHost.cpp``
   * - **Cache threads**: ``CacheCleanerThread``, ``DeleterThread``
     - Remove the entries of hashes that can't be produced any more; destroy
       evicted entries away from the thread that evicted them
     - ``Cache.h`` (see :ref:`maint-cache`)
   * - **Aborted-render watchdog** (``AbortedRenderWatchdog``)
     - Reports the renders that still run 5 s after their abort (see
       :ref:`maint-aborts`); started at the first abort, stopped first in
       ``~AppManager``
     - ``AbortableRenderInfo.h``; owned by the ``AppManager``
   * - **Autosave**
     - ``Project::autoSave()``, through ``QtConcurrent::run``, never while a
       node renders; the main thread first syncs the OFX private data
       (``Project::syncOpenFXPrivateData()``)
     - ``Project.cpp``
   * - **Other schedulers**: ``TrackScheduler`` (tracking: the tracks of
       each step run on the global pool),
       ``PreviewThread`` (node previews), ``HistogramCPU``,
       ``FileGathererThread``, ``ProcessInputChannel`` (the pipe of a
       background render process), ``GenericSchedulerThreadWatcher``
       (waits for a scheduler on behalf of the main thread)
     - Their own tasks; the trackers and the previews render with
       ``renderRoI`` too, and so does the tracker overlay, which fetches the
       marker images on the global pool (``QtConcurrent::run`` in
       ``TrackerNodeInteract.cpp``)
     - ``TrackerContext.h``, ``Gui/PreviewThread.h``, ``HistogramCPU.h``,
       ``FileSystemModel.h``, ``ProcessHandler.h``,
       ``GenericSchedulerThreadWatcher.h``
   * - **Python**
     - No thread of its own: Python runs on whichever thread holds the GIL
       (scripts and callbacks on the main thread, expressions and render
       callbacks on the render threads). The interactive prompt of the
       background mode (``AppManager::launchPythonInterpreter()``) runs
       ``Py_Main`` on the main thread
     - see :ref:`maint-gil`

The scheduler classes and the playback flow are described in
:ref:`maint-scheduler-threads`. The diagram shows the hand-offs between the
threads during Viewer playback.

.. mermaid::
   :alt: The main thread asks the RenderEngine to render a frame range. The
         output scheduler thread starts the render threads, each of which
         picks a frame, sets up its ParallelRenderArgs and calls renderRoI.
         renderRoI may hand the rectangles of a fully safe frame effect to
         tile workers of the thread pool, and an OFX plug-in may run thread
         functions there, and waits for them. The render thread appends the
         frame to the scheduler's buffer. The scheduler thread asks the main
         thread to show it (requestExecutionOnMainThread) and waits until it
         has. A parameter changed on the main thread aborts the renders
         through AbortableRenderInfo; a value set on a node while it renders
         is queued and applied on the main thread when the node stops
         rendering.
   :caption: The threads of Viewer playback and their hand-offs
             (OutputSchedulerThread.cpp, EffectInstanceRenderRoI.cpp,
             Node.cpp).

   sequenceDiagram
       participant M as Main thread
       participant S as Output scheduler thread
       participant R as Render thread (RenderThreadTask)
       participant P as Pool threads (tiles, OFX threads)
       M->>S: RenderEngine::renderFrameRange(): startTask()
       S->>R: startTasks(): N render threads
       R->>R: pickFrameToRender(), ParallelRenderArgsSetter, renderRoI()
       opt eRenderSafetyFullySafeFrame, or OFX multiThread()
           R->>P: QtConcurrent::mapped() / multiThread(): copy of the TLS
           P-->>R: done (the render thread waits)
       end
       R->>S: appendToBuffer(frame)
       S->>M: requestExecutionOnMainThread(): updateViewer()
       M-->>S: done (the scheduler thread waits)
       M--)R: a parameter changed: AbortableRenderInfo::setAborted()
       R--)M: unsetNodeIsRendering(): mustDequeueActions (queued)

.. _maint-thread-ownership:

What each thread may touch
--------------------------

**The main thread owns the live state**: the project, the nodes, their inputs
and their knobs. It creates, connects and destroys the nodes, runs the OFX
main-thread actions and Python scripts, and draws the viewers. Effects are
destroyed on the main thread (``GPUContextPool::EffectDeleter``): an effect
whose last reference drops on another thread is destroyed later by
``GPUContextPool::destroyDetached()``, from the main thread's event loop. OFX
lists the only actions that may be called on a render thread ("The only actions
that can be called on a render thread are..." the begin sequence render,
render, end sequence render, is identity, get frames needed, get region of
definition and get regions of interest actions, ``ofxThreadSafety.rst``); every
other action is a main-thread action. Natron calls two more actions on render
threads, on purpose: the OpenGL context attached action, when an OpenGL render
attaches the instance to its context (``OpenGLRenderScope``), and the OpenGL
context detached action, when a render thread detaches the deferred render
clones (``GPUContextPool::detachDeferred()``).

**Engine never includes Gui.** The rule that lets ``NatronRenderer`` link the
Engine without Gui (see :ref:`maint-overview`) is also a threading rule. The
widgets, the node graph and the viewers' OpenGL contexts are Qt GUI objects,
which only the main thread may use. The Engine reaches them only through the
interfaces that Gui implements (``NodeGuiI``, ``KnobGuiI``,
``OpenGLViewerI``, …, see :ref:`maint-design-interfaces`) and the virtual
functions of ``AppInstance`` that ``GuiAppInstance`` overrides. A function
called through them runs on the caller's thread. Most are called on the main
thread only: from another thread, the Engine emits a signal instead, which Qt
queues to the main thread (the knob widgets follow ``KnobSignalSlotHandler``
this way), or hands the work over as described in
:ref:`maint-main-thread-handoff`. The few that the Engine calls on render
threads are MT-safe in Gui: the ``OpenGLViewerI`` getters that a Viewer render
reads (``getZoomFactor()``, ``getBitDepth()``,
``getExactImageRectangleDisplayed()``, ``getCompositingOperator()``, …, called
from ``ViewerInstance::getRenderViewerArgsAndCheckCache()``) read a copy under
a mutex of ``ViewerGL`` or ``ViewerTab`` ("MT-SAFE"), and touch no widget and
no OpenGL context. A new interface function called off the main thread follows
the same rule. In background mode these interfaces have no GUI behind them,
and the main thread runs no event loop (see :ref:`maint-event-loop`).

**Render threads read a snapshot.** Everything a render needs that may change
during the render is captured when the render starts, in the thread-local
:term:`ParallelRenderArgs` of each node of the tree
(``ParallelRenderArgsSetter``): the :term:`node hash`, the time and view, the
abort info, the render safety,
the request pass, the frame's GPU slot. Render code reads it, never the live
state (see :ref:`maint-renderroi-example`). Besides it, render threads read:

- the knob values through ``getValue()``, which reads the render copy
  (``_values``) on any thread but the main one, which reads ``_guiValues``
  (see :ref:`maint-knobs`);
- the render inputs (``Node::getInput()``); the main thread edits the GUI
  inputs (``Node::getGuiInput()``).

**What a render thread must not do**: change the graph, or destroy a node or
an effect.

**Changes while a node renders are queued.** A value set on a node while it
renders is queued (``EffectInstance::canSetValue()``,
``KnobHolder::isSetValueCurrentlyPossible()``; never in background mode), and
so is a change of its inputs. When the last render of the node ends,
``Node::unsetNodeIsRendering()`` emits ``mustDequeueActions``, and
``Node::dequeueActions()`` applies them on the main thread: the queued values
(``dequeueValuesSet``), the GUI inputs copied to the render inputs, the queued
connections of a group. How a queued value is seen meanwhile is in
:ref:`maint-knobs`. A frame render that starts meanwhile waits until the
main thread has dequeued (``Node::setNodeIsRenderingInternal()`` waits on
``nodeIsDequeuingCond``, under ``RenderingFlagSetter``): a render thread
waiting for the main thread, which runs ``knobChanged`` and Python while it
dequeues. That wait happens when a frame render starts, before it takes any
render lock; a frame render nested in an action waits with the action's locks
held. An abort doesn't wake it: it waits until the dequeue ends.

**Setting up the render args reads the whole tree.** A
``ParallelRenderArgsSetter`` may set up its tree lazily, when a node first
uses its thread-local storage
(``ParallelRenderArgsSetter::setUpPendingTree()``), which reads the inputs,
hashes and parameters of every node of the tree: never
get the thread-local storage of an effect while holding a lock of a node or of
a group.

.. _maint-spawned-threads:

**Spawned threads** (the tile workers and the OFX thread functions):

- They start with a copy of the thread-local storage of the thread that
  started them (``AppTLS`` and ``CopiedTLS_RAII``, ``TLSHolder.h``), so that
  they see the same render args.
- They render on the CPU only (``OpenGLParallelWork``): only the frame's
  thread renders with a GPU, so a GPU context is never current on two threads
  and the result doesn't depend on the threads (see
  :ref:`maint-gpu-contexts`).
- They don't have the node render locks nor the GPU-action state of the thread
  that started them, which holds them and waits for the spawned threads. An
  upstream render on a spawned thread waits as usual, for render locks and for
  pixels. The threads of the multi-thread suite started by the render action of
  an Unsafe plug-in hold its plug-in lock with the action's thread, and release
  it for their upstream renders (see :ref:`maint-render-locks`).
- No thread is spawned, and the work runs on the calling thread, while it
  holds an OpenGL context (so that it waits for nothing) and when a plug-in
  upstream can't render on the CPU (``upstreamNeedsGPU``: only the frame's
  thread may render it, and there the GPU may be used); the thread functions
  also run there with one CPU or multi-threading off. The tiles are then
  rendered one after the other. The multi-thread suite runs a single thread
  function, told that it is the only one (``nThreads`` 1): thread functions
  that wait for each other would never return if they ran in turn
  (``OfxHost::multiThread()``).

.. _maint-thread-pool:

The thread pool and thread-local storage
----------------------------------------

The render threads share two pieces of machinery: a thread pool, which runs
the short jobs of a render, and the thread-local storage, which carries the
state of a render from one function to the next on the same thread.

The global thread pool
~~~~~~~~~~~~~~~~~~~~~~

Natron runs its short jobs on Qt's global pool
(``QThreadPool::globalInstance()``): the tiles of a host-frame-threaded effect,
the OFX thread functions that find a free thread, the Viewer's current-frame
renders and the Viewer's tile conversion and auto-contrast, the tracking of
each track at each step (``TrackScheduler``) and the tracker's solver, the
autosave, the tracker overlay's image fetches and the items of a blocking
render, among others. When Qt is built with ``QT_CUSTOM_THREADPOOL``,
``AppManager`` makes its own ``ThreadPool`` (``ThreadPool.h``) the global pool,
so that the pool's threads are ``AbortableThread``\ s. The pool's threads
never expire (``setExpiryTimeout(-1)``, in ``AppManager::loadFromArgs()``), so
that none exits with thread-local storage still attached, and they get the
stack size of the render threads (``getRenderThreadStackSize()``: 8 MB, or the
system's default if it is larger; 4 MB on Windows).

The frame renders of a writer or of playback don't run on the pool: each
``RenderThreadTask`` is a thread of its own, and counts itself in
``AppManager::getNRunningThreads()`` while it renders
(``RenderThreadTask::notifyIsRunning()``), as do the ``OfxThread``\ s of the
multi-thread suite. The schedulers and the multi-thread suite add that count
to the pool's active threads to decide how many threads they may still start.

Four preferences, on the *Threading* page
(``Settings::initializeKnobsThreading()``), set the sizes:

.. list-table:: The threading preferences
   :header-rows: 1
   :widths: 30 70

   * - Preference
     - What it sets
   * - *Number of render threads* (``noRenderThreads``)
     - The pool's maximum thread count, in ``AppManager::setNThreadsToRender()``,
       which the settings call when they are restored at launch
       (``Settings::restoreSettings()``) and when the preference changes
       (``Settings::onKnobValueChanged()``).
       -1 turns multi-threading off: the pool gets one thread, the renders in
       flight are aborted (``AppManager::abortAnyProcessing()``), tiles and
       thread functions run on the calling thread, and the Viewer renders its
       current frame on the main thread. 0, the default, gives
       :math:`\min\left(n_\text{cores}, \max\left(1, \lfloor \text{RAM} / 3.5\,\text{GiB} \rfloor\right)\right)`,
       where :math:`n_\text{cores}` is the hardware thread count
       (``QThread::idealThreadCount()``), and any other value is the count
       itself.
   * - *Number of parallel renders* (``nParallelRenders``)
     - How many frames a scheduler renders at once
       (``OutputSchedulerThread::adjustNumberOfThreads()``): 0 means as many
       as the hardware threads (``AppManager::getHardwareIdealThreadCount()``).
       The scheduler starts a render thread while both the threads running in
       the application and its own render threads are fewer than that number
       (and always one when it has none), and stops one when both are more.
       A render that must follow frame order renders with one thread (see
       :ref:`maint-ofx-threading`).
   * - *Effects use the thread-pool* (``useThreadPool``)
     - Whether the thread functions of the multi-thread suite run on the pool
       (when a thread is free) or each on a new ``OfxThread``
       (``OfxHost::multiThread()``). Creating a Furnace node offers to turn it
       off and to render one frame at a time
       (``AppInstance::createNodeInternal()``).
   * - *Max threads usable per effect* (``nThreadsPerEffect``)
     - The most thread functions that one ``multiThread()`` call runs; 0 means
       the pool's maximum thread count (``OfxHost::multiThreadNumCPUS()``).

``multiThreadNumCPUs`` gives the free threads of the pool, plus one for the
calling thread, which waits for the others anyway, within the per-effect limit:
:math:`\max\left(1, \min\left(n_\text{max} - n_\text{active} + 1, n_\text{per effect}\right)\right)`,
where :math:`n_\text{active}` counts the pool's active threads and
``getNRunningThreads()``. It gives 1 when multi-threading is off, and when a
plug-in upstream can't render on the CPU (see
:ref:`spawned threads <maint-spawned-threads>`).

A thread of the pool that waits for other jobs of the pool keeps its place in
it. Where that would starve the jobs it waits for, the waiting thread gives
its place back while it waits (``QThreadPool::releaseThread()``, as the items
of a blocking render do, see :ref:`maint-main-thread-handoff`), or the jobs
start on threads of their own when the pool is full (the multi-thread suite's
``tryStart()``, the Viewer's ``ViewerCurrentFrameRequestRendererBackup``).

Thread-local storage
~~~~~~~~~~~~~~~~~~~~

A render passes its state from one function to the next through the
:term:`thread-local storage <TLS>`, not through arguments: the
:term:`ParallelRenderArgs` of each node, the arguments of the current action,
the input images of a render action. Natron's storage is not ``thread_local``
nor ``QThreadStorage``: each object that keeps per-thread data owns a
``TLSHolder<T>`` (``TLSHolder.h``, ``TLSHolderImpl.h``), a map from the
``QThread*`` to its data, under a shared mutex. The holders are
``EffectInstance`` (``EffectTLSData``: the stack of render args, the current
render arguments, the action recursion level), ``OfxHost`` (the stack of the
effects calling the plug-in and the thread indexes of the multi-thread suite),
``OfxClipInstance`` (the view and mip-map level of the current action, and the
output images of a render action), ``OfxParamToKnob`` (the strings that the
string, string-choice, custom and bytes parameters return to the plug-in),
``KnobHelper`` (the expression recursion level) and ``Project`` (the view
names).

``AppTLS`` (``AppManager::getAppTLS()``) keeps the set of the holders that a
thread used, so that it can clean up or copy all of them:

- **Cleanup.** A ``QThread*`` keeps its data until
  ``AppTLS::cleanupTLSForThread()`` removes it. Each thread that renders calls
  it when its work ends: a render thread after each frame
  (``RenderThreadTask::run()``), the current-frame render, the previews
  (``Node::makePreviewImage()``) and the trackers (``TrackerContext.cpp``,
  ``TrackMarker.cpp``). Without the cleanup, the next job of a pool thread
  finds the render args of the last one. The cleanup takes the data out under
  ``AppTLS``'s mutex and destroys it after: the data may hold the last
  references to effects, whose destruction runs plug-in actions that use the
  thread-local storage again.
- **Copy.** A spawned thread (a tile, an OFX thread function) starts with a
  copy of the storage of the thread that started it, and cleans it up at the
  end of its job (``CopiedTLS_RAII``, which also cleans up a copy that failed
  half-way). ``OfxHost::multiThread()`` first sets up the pending render args
  of the tree (``ParallelRenderArgsSetter::setUpPendingTree()``), so that the
  copy has all of them. On the thread-pool path, the calling thread runs the
  last thread function itself, and only once the other threads have copied
  its storage, which that function may change.
- **Nesting.** The render args of a node are a stack: an action that renders
  (an analysis in ``knobChanged``, a ``timelineGoTo`` that renders the
  Viewer) pushes its own on top of those of the render that called it, and
  the ``ParallelRenderArgsSetter`` destructor pops them.

.. _maint-ofx-threading:

OpenFX threading
----------------

The OpenFX standard says which actions may run on which thread, how many
renders a plug-in accepts at once, and gives the plug-in two suites to make
threads and locks of its own. This section maps each of these to Natron's
code; the host side of OpenFX is in :ref:`maint-openfx`.

**Actions.** OFX lists the actions that can be called on a render thread, and
every other action is a main-thread action (see
:ref:`maint-thread-ownership`, which also lists the two OpenGL actions that
Natron calls on render threads). A parameter value set on another thread gets
its ``kOfxActionInstanceChanged`` on the main thread, through the changes that
``KnobHolder::endChanges()`` posts there (see
:ref:`maint-main-thread-handoff`); the tracker's pattern-matching mode is the
one deliberate exception.

**Render thread safety.** A plug-in tells how many renders it accepts at once
with ``kOfxImageEffectPluginRenderThreadSafety``: "only a single 'render' call
can be made at any time among all instances" (unsafe), "any instance can have a
single 'render' call at any one time" (instance safe), or "any instance of a
plugin can have multiple renders running simultaneously" (fully safe).
``kOfxImageEffectPluginPropHostFrameThreading`` 1 means that "the host can call
an instance's render function simultaneously at the same frame, but with
different windows to render" (``ofxImageEffect.h``).
``OfxEffectInstance::renderThreadSafety()`` maps them to ``RenderSafetyEnum``,
and ``renderRoI`` applies it (step 10 of :ref:`maint-renderroi-example`):

.. list-table:: The render thread safety of an OFX plug-in in Natron
   :header-rows: 1
   :widths: 30 25 45

   * - The plug-in's properties
     - ``RenderSafetyEnum``
     - What ``renderRoI`` does
   * - Unsafe
     - ``eRenderSafetyUnsafe``
     - Renders on the main instance, under the node's render lock and the
       plug-in's lock (see :ref:`maint-render-locks`)
   * - Instance safe
     - ``eRenderSafetyInstanceSafe``
     - Renders on a render clone, under the node's render lock, which all
       the clones share
   * - Fully safe, without host frame threading
     - ``eRenderSafetyFullySafe``
     - No render lock; two threads that need the same pixels wait for each
       other on the image ("being rendered elsewhere")
   * - Fully safe, with host frame threading
     - ``eRenderSafetyFullySafeFrame``
     - The same, and the rectangles left to render are rendered in parallel,
       on the pool (``QtConcurrent::mapped``), on the CPU only

Natron never cuts a single rectangle into pieces for host frame threading:
only the rectangles that are left to render (the parts of the image that are
not in the cache, or the identity split of ``optimizeRectsToRender()``) are
rendered in parallel. The parallel tiles also need tiles support, more than
one thread in the preferences and a free thread in the pool, else the effect
renders as ``eRenderSafetyFullySafe``.

Two things lower the safety a node renders with
(``Node::getCurrentRenderThreadSafety()``): the plug-in's *M-T* (multi-threading)
checkbox in the *Plug-ins* preferences, which turns the fully safe levels into
``eRenderSafetyInstanceSafe`` (``Node::applyMultiThreadingPreference()``), and
a paint stroke being drawn, during which the nodes of the RotoPaint tree
render as ``eRenderSafetyInstanceSafe``
(``RotoDrawableItem::setNodesThreadSafetyForRotopainting()``, undone by
``Node::revertToPluginThreadSafety()``). The safety of a frame's nodes is
read once, when its render args are set up, into
``ParallelRenderArgs::currentThreadSafety``.

**Sequential renders.** A node that must render its frames in order
(``kOfxImageEffectInstancePropSequentialRender`` 1, read by
``OfxEffectInstance::getSequentialPreference()``) upstream of a Write node
makes the render to disk render one frame at a time, in frame order. Before
the render threads start, the scheduler finds the nodes that are sequential
or downstream of one (``DefaultScheduler::createFrameOrderRender()``), and
``OutputSchedulerThread::adjustNumberOfThreads()`` then runs a single render
thread. The frames of those nodes rendered before, out of order, are not taken
from the cache (``FrameOrderRender``, ``ParallelRenderArgs.h``). The Viewer
and the other renders keep their usual threads. The writer itself is not
concerned: a writer that is sequential, or prefers it (WriteFFmpeg), gets its
begin and end sequence render actions from the scheduler thread
(``OutputSchedulerThread::startRender()`` and ``stopRender()``), around the
whole range, and puts the frames in order itself. How this meets the
standard is in items 5.15 and 5.16 of :doc:`ofx-host-conformance-imageeffect`.

**The multi-thread suite.** ``OfxHost::multiThread()`` runs the plug-in's
thread functions all at the same time, each with a copy of the caller's
thread-local storage, on the CPU only, or a single one on the calling thread
(see :ref:`spawned threads <maint-spawned-threads>` and
:ref:`maint-thread-pool` for how many). A thread function may not call
``multiThread()`` again (``kOfxStatErrExists``,
``multiThreadIsSpawnedThread()``), but an action that it calls, such as the
render of an upstream effect through ``clipGetImage``, may. Natron waits
for all the functions with the GIL released.

**The mutex suite.** ``OfxHost::mutexCreate()`` and the other mutex
functions wrap a ``QRecursiveMutex``; ``mutexLock()`` releases the GIL while it
waits for a mutex that is not free. These are the plug-in's own mutexes in
the lock order (see :ref:`maint-lock-order`); Natron can't see when a plug-in
holds one across ``clipGetImage``, which is how two known deadlocks arise
(see :ref:`maint-render-locks` and :ref:`maint-gpu-locks`).

.. _maint-main-thread-handoff:

Moving work to the main thread
------------------------------

- **Queued signals.** A signal emitted on another thread reaches a slot of a
  ``QObject`` of the main thread through the main thread's event loop
  (``Qt::AutoConnection``). The widgets follow the ``KnobSignalSlotHandler``
  signals this way (see :ref:`maint-gui`), and ``Node::mustDequeueActions``
  runs ``Node::dequeueActions()``.
- **Knob changes.** On another thread, ``KnobHolder::endChanges()`` closes the
  bracket there. The bracket counter belongs to the holder and is shared by
  all threads, so the outermost bracket is the outermost one on the holder,
  whichever thread opened it. When it ends on another thread, it posts the
  changes it collected to the holder, which lives on the main thread, as an
  event (``EndChangesEvent``). When it ends on the main thread, it handles
  them, and posts those that another thread made after it took its list. The
  outermost bracket also decides whether they request a render
  (``endChanges(true)`` discards it), as on one thread.
  The main thread handles them, for every holder: the knob changed handlers
  (an OFX plug-in's ``kOfxActionInstanceChanged``, which OFX doesn't list among
  the actions that can be called on a render thread, and the Python
  ``onParamChanged`` callback), the knobs that depend on the changed ones, the
  node hash and the render request (none for ``endChanges(true)``). The value
  itself is set at once, and the cached results of the expressions that read
  it are cleared at once, so that the thread that set it reads the new values.
  The parameters that the handlers derive from it change only when the main
  thread has run them. So a value set on another thread on a node that is not
  rendering (for example by a Python render callback, on a node outside the
  tree it renders) gets its action on the main thread. A main thread that
  waits without running its event loop handles these events with
  ``KnobHolder::handleChangesPostedToMainThread()``: a blocking render
  (NatronRenderer, ``app.render()``, the render buttons in a script) does, at
  least every 20 ms while it waits and once more when the render ends
  (``AppInstancePrivate::renderBlockingOnMainThread()``), so the changes made
  by the render callbacks are handled during the render, and all of them
  before the render returns, unless the script that started the render has a
  bracket open on that holder (``beginChanges()`` before ``app.render()``):
  then they are handled when it ends that bracket, as the bracket asks. While
  it waits, the pool thread that runs each render gives its place in the
  global thread pool back (``QThreadPool::releaseThread()``), so the render
  gets as many threads as when the main thread waited for it. Several Write
  nodes can then render at once, up to all of them, beyond the pool's maximum
  thread count, which uses more memory; with a pool of one thread they render
  one after the other. The renders are the same.
- **Deliberate deviation, won't fix**: the tracker's pattern-matching mode (the
  hidden, internal ``TrackerPM`` plug-in of each track) calls the plug-in's
  ``kOfxActionInstanceChanged`` for its track buttons from the tracking
  threads (``TrackMarkerPM::trackMarker()``), and uses its result there. The
  values that a track step sets (the reference frame, and the center and
  correlation keys that the plug-in sets) are handled on the main thread, so
  the main thread may run the plug-in's ``kOfxActionInstanceChanged`` for them
  while a tracking thread runs it for the next step: one instance then gets
  instance-changed actions on two threads at once. It is kept: the node is
  internal and the plug-in is Natron's own, and removing the deviation would
  mean tracking on the main thread, which blocks the GUI, or moving the
  tracking out of ``kOfxActionInstanceChanged`` in the plug-in.
- **A scheduler thread that needs the main thread** calls
  ``GenericSchedulerThread::requestExecutionOnMainThread()``, which emits a
  queued signal and waits until ``executeOnMainThread()`` has run on the main
  thread (the Viewer's ``processFrame``, the current frame's
  ``processProducedFrame``). So the main thread must not block on a scheduler
  thread: it waits through a ``GenericSchedulerThreadWatcher``
  (``waitForThreadToQuitQueued_main_thread()``,
  ``waitForAbortToCompleteQueued_main_thread()``,
  ``RenderEngine::waitForEngineToQuit_main_thread()``), whose thread waits
  and then signals the main thread. The ``_not_main_thread`` waits return at
  once on the main thread. The ``_enforce_blocking`` waits do block it; they
  are used when a node is destroyed with ``blockingDestroy``, when a project
  is reset with ``blocking``, at exit (``Node::quitAnyProcessing_blocking()``,
  ``abortAnyProcessing_blocking()``) and for the current-frame backup thread.
  A scheduler may ask for the main thread while the main thread waits for it
  there: ``requestExecutionOnMainThread()`` keeps its arguments as the
  thread's pending request and wakes the quit and abort waits, which check for
  a pending request with their own mutex held. A main thread in
  ``waitForThreadToQuit_enforce_blocking()`` or
  ``waitForAbortToComplete_enforce_blocking()`` runs the pending request
  itself, and the queued signal, when it comes, finds nothing to do. The wait
  in ``stopThreadBeforeDestruction()`` of a running thread drops the request
  instead, since the object it works on (the viewer, for a Viewer's scheduler)
  may be the one being destroyed: ``requestExecutionOnMainThread()`` then
  returns false, and the scheduler stops (a playback ends; the current-frame
  renderer drops its frame). A thread that is stopping (see the next item)
  makes no request, which ``requestExecutionOnMainThread()`` asserts:
  ``stopThreadBeforeDestruction()`` only joins it. **Known not to work**: a
  wait for a scheduler thread from inside that thread's own
  ``executeOnMainThread()`` still deadlocks; no caller does it.
- **The life of a scheduler thread.** A ``GenericSchedulerThread`` starts
  with its first task (``startTask()``). Until it takes that task its state is
  stopped, as after ``run()`` returns, but it already calls the virtual
  functions of its object: a wait for the quit of a thread that was asked to
  quit while it started waits for it and joins it, as does
  ``stopThreadBeforeDestruction()``. It runs tasks until
  ``resolveState()`` tells its subclass to stop, after an abort or a quit
  (``quitThread()``). The thread is then *stopping*: it is still running, but
  its subclass finishes (an ``OutputSchedulerThread`` waits for its render
  threads and runs the render's end: the ``afterRender`` callback, and the next
  queued render of a Write node) before ``run()`` returns.

  - A task started in that window is not lost and doesn't wait for the stop:
    ``startTask()`` queues it, returns at once, and ``run()`` goes on with it
    instead of returning (the thread *restarts in place*). A wait for the quit
    then ends without joining the thread. Once ``run()`` has decided to
    return, ``startTask()`` waits for it, then starts the thread again.
  - A quit on a stopping thread cancels the task queued meanwhile, as a
    quit drops the queued tasks of a running thread (those started while an
    abort was pending included), and the subclass is told
    of every task that ``startTask()`` had accepted and that a quit drops
    (``onQueuedTasksDropped()``): a Write's scheduler releases the blocking
    callers of its queued renders there, such as the next ``app.render()``,
    which the end of the previous render launched as a quit stopped the
    thread. ``quitThread(false)``, a quit without restarts (its owner is
    going away: the project closes, a node or a group is destroyed), forbids
    every later start, also of a thread that has already stopped or is
    stopping, and passes the quit on to the subclass (``onQuitRequested()``:
    a Viewer's scheduler quits its backup thread there).
    ``Node::quitAnyProcessing_blocking(false)`` is the form to use before a
    node is deleted: ``NodeCollection::clearNodesBlocking()`` uses it for the
    nodes of a project or a group it deletes. A Write render that the engine
    then refuses releases its blocking caller (``app.render()``) as if it had
    ended.
  - A wait for a stopping thread waits until ``run()`` returns or restarts
    in place, also once its state is stopped: the end of ``run()`` may still
    call the subclass (``onQueuedTasksDropped()``).
  - A wait for a thread that has already stopped still calls the subclass's
    ``onWaitForThreadToQuit()``: the current-frame scheduler of a Viewer waits
    there for its renders on the global thread pool, which outlive the
    scheduler thread, and for its backup thread.
    ``RenderEngine::hasThreadsAlive()`` counts those renders too, so that
    ``Node::destroyNode()`` doesn't skip the blocking quit while one runs.
- **Python graph edits.** The Python functions that edit the graph
  (``app.createNode()``, ``Effect.destroy()``, ``connectInput()``,
  ``setScriptName()``, ``setLabel()``, the selection and copy and paste of
  ``GuiApp``, and the others that call ``raiseIfNotMainThread()``) raise a
  ``RuntimeError`` on another thread. Their ``*Later()`` twins
  (``Effect.destroyLater()``, ``connectInputLater()``, …) queue the edit to the
  main thread (``runQueuedEdits()`` in ``PyNode.cpp``), which makes it once the
  render callback that queued it has returned.
- **Dialogs from another thread.** ``Gui::errorDialog()``,
  ``warningDialog()``, ``informationDialog()`` and ``questionDialog()`` called
  on another thread show the dialog on the main thread and block the calling
  thread until it is closed (``_uiUsingMainThreadCond``, ``Gui30.cpp``): never
  with the GIL or a render lock held. ``Node::message()`` and
  ``Node::question()`` on a render thread only log.
- **A closure on the main thread**: ``QMetaObject::invokeMethod(qApp, …,
  Qt::QueuedConnection)``, as ``GPUContextPool`` does to destroy the render
  clones that a render thread detached.
- **Waiting on the main thread** for a thread that may need it (a save or an
  autosave whose callback opens a dialog): serve the events while waiting,
  without the user input (``QCoreApplication::processEvents()`` with
  ``QEventLoop::ExcludeUserInputEvents``, in ``Project::saveProject_imp()``),
  and without the GIL.

.. _maint-event-loop:

The event loop and timers
-------------------------

Every hand-off of the previous section, except the blocking waits, ends in
the main thread's event loop: a queued signal, a posted event, a
``QMetaObject::invokeMethod(…, Qt::QueuedConnection)``, a ``deleteLater()`` and
a ``QTimer`` all run when the main thread next processes its events. Who runs
that loop differs between the GUI and the background mode.

**In GUI mode**, Natron runs the main event loop, ``qApp->exec()`` in
``AppManager::exec()``, called at the end of
``GuiApplicationManager::initGui()``. The project is loaded and the command
line processed from that loop's start. Natron also runs nested loops, and they
process the same events: the ``exec()`` of a modal dialog or of a menu, and
Natron's own loops, each counted by an ``AppManager::NestedEventLoopRAII``
(the update check's ``QEventLoop``, the ``processEvents()`` at the end of a
project load, ``app.waitForRenders()``, the waits of the GUI tests). Code
that destroys windows or quits must not run inside one:
``AppManager::mustDeferQuit()``
checks the loop level (``QThread::loopLevel()``) and the nested-loop count,
and a quit asked for meanwhile is retried every 50 ms with a
``QTimer::singleShot`` (``AppManager::quitOnShutDownSignal()``,
``queueAfterQuitProcessingCallback()``).

**In background mode** (``NatronRenderer``, and ``Natron -b``, which makes a
plain ``AppManager`` instead of a ``GuiApplicationManager``,
``App/NatronApp_main.cpp``), there is no main event loop.
``AppManager::initGui()`` calls ``loadInternalAfterInitGui()`` directly; the
project, the script and its renders run inside it, and ``main()`` returns when
it does. What is posted to the main thread is run only where the main thread
processes the events itself:

- a blocking render handles the changes that other threads posted
  (``KnobHolder::handleChangesPostedToMainThread()``, see
  :ref:`maint-main-thread-handoff`) and, when it ends, destroys the effects
  that the render threads released
  (``GPUContextPool::destroyDetached()``, in
  ``AppInstancePrivate::renderBlockingOnMainThread()``);
- the end of a project load processes all the pending events
  (``Project::finishLoad()``);
- a save serves the events, without the user input, while it waits for
  another save to end (``Project::saveProject_imp()``);
- a script that calls ``app.waitForRenders()``
  (``AppInstance::waitForRenders()``) processes all the events but the user
  input, with the GIL released, until the renders end: the ``*Later()``
  Python edits run there;
- at exit, the effects left to destroy on the main thread are destroyed
  without an event loop (``GPUContextPool::destroyDetached()`` in
  ``~AppManager``).

So a change that relies on the event loop, a queued signal or a timer, does
nothing in background mode until one of these runs.

**Timers.** A ``QTimer`` belongs to the thread that created it, and is
started and stopped there; its slot runs in that thread's event loop. The
timers of the Engine live on the main thread. Among them:

- the autosave timer (``ProjectPrivate::autoSaveTimer``, single-shot),
  started by ``Project::triggerAutoSave()`` on the main thread, and never in
  background mode. When it fires, ``Project::onAutoSaveTimerTriggered()``
  syncs the OFX private data and runs ``Project::autoSave()`` on the pool, or
  tries again in 2 s while a node renders or a dialog is shown;
- the retries that wait for the main thread to be free:
  ``QTimer::singleShot()`` with a main-thread object as context (``qApp``,
  the ``Project``, the ``AppManager``), for the queued Python
  graph edits whose render callback has not returned yet
  (``scheduleQueuedEditsLater()``, ``PyNode.cpp``), the suspension of a
  single-instance plug-in (``OfxEffectInstance::suspendSingleInstance()``),
  the automatic project format (``Project::scheduleAutoSetProjectFormatRetry()``)
  and the deferred quit above.

Playback is not paced by a ``QTimer``: the Viewer's scheduler thread sleeps in
``Timer::waitUntilNextFrameIsDue()`` (``Timer.h``) until the next frame is
due, then hands the frame to the main thread.

.. _maint-lock-order:

The lock order
--------------

A thread takes locks only in this order, top to bottom (`CP.21
<https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-lock>`_).
The locks above the GIL are held across code that Natron doesn't control (the
plug-in's actions, Python): that is why they come first. The short data
mutexes are never held across it (`CP.22
<https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-unknown>`_).
A thread that waits for another thread (its tiles, its OFX thread functions,
pixels being rendered elsewhere, a scheduler, the main thread) counts as
taking every lock that thread may take. The locks of a render nest per node:
``renderRoI`` takes the render locks of the node, then the GPU queue or
context of its action, then calls the action, which holds the node's clip
preferences and may lock the plug-in's own mutexes; the renders the action
starts upstream take the locks of the upstream nodes after all of them.

.. list-table:: The lock order of one node, first to last
   :header-rows: 1
   :widths: 24 30 46

   * - Lock
     - Where
     - Rule
   * - **Node render lock**
     - ``Node::getRenderInstancesSharedMutex()`` (a ``QMutex``), taken by
       ``renderRoI`` (``RenderLock``)
     - Taken around the render action of an Unsafe or Instance-safe effect
       (and of an effect without concurrent OpenGL renders, on its main
       instance), and held for the whole action. Along the graph, from
       downstream to upstream.
   * - **Plug-in lock** (Unsafe plug-ins)
     - ``Plugin::getPluginLock()`` (a ``PluginRenderLock``, shared by all the
       instances of the plug-in, held by a render action on its thread and on
       the threads of the multi-thread suite it starts)
     - After the node lock. Released while the thread renders upstream or
       waits for the pixels of other threads (``UpstreamRenderLockRelease``),
       except in an OpenGL action or upstream of one, and **taken again** when
       that render returns, while the action holds the locks below it: the
       one place where the order is broken (see :ref:`maint-render-locks`).
   * - **GPU queue** (OpenCL, Metal, CUDA)
     - ``GPUFrameResources`` (``GPURender.h``)
     - Taken when the action starts, after the render locks. Taking one never
       waits and nobody waits for one, so a thread that holds one follows the
       CPU rules.
   * - **OpenGL context**
     - ``OpenGLActionContext``, ``GPUContextPool::acquire()``
       (``GPUContextPool.h``)
     - Taken when the OpenGL action starts, after the render locks (and the
       queues of the actions it is nested in). A thread may wait for a context
       with render locks held, and a thread that holds a context must wait for
       nothing that may wait for a context (see :ref:`maint-gpu-locks`).
   * - **Clip preferences** (read)
     - ``OfxEffectInstance``'s ``preferencesLock`` (a
       ``QRecursiveReadWriteLock``, one per instance)
     - Held for reading during the actions (render, sequence render, regions
       of interest, identity, …), on any thread; written on the main thread by
       ``OfxEffectInstance::onMetadataRefreshed()``, which releases the GIL
       first. A waiting writer blocks the new readers. An OpenGL render takes
       those of its effect before the context and holds them through its
       OpenGL action; upstream of an OpenGL action, the actions only try them
       (``EffectInstance::lockForReadInAction()``), and a render holds them
       from before its Begin Sequence Render action to after its End one
       (``EffectInstance::getClipPreferencesLock()``).
   * - **The plug-in's own mutexes**
     - The OFX multi-thread suite mutexes (``OfxHost::mutexLock()``)
     - Locked by the plug-in in its actions. Before the GIL:
       ``mutexLock()`` releases the GIL if the mutex is not free, and takes it
       back once it is locked.
   * - **The Python GIL**
     - ``PythonGILLocker``, ``PythonGILUnlocker`` (``AppManager.h``)
     - After every lock that is held across code that may run Python (all the
       locks above). A thread that holds the GIL never blocks on them, nor
       waits for another thread (see :ref:`maint-gil`).
   * - **Short data mutexes**
     - The knob, curve, node, cache and scheduler mutexes (below)
     - Held only around their own data, never across user code, never while
       taking the GIL, and never while waiting for another thread.

.. mermaid::
   :alt: The lock order of one node, first to last: its render lock; the
         plug-in lock of an Unsafe plug-in, released around upstream renders
         and taken again after them; the queue of OpenCL, Metal or CUDA, or
         the OpenGL context of the action; the clip preferences, read during
         the actions, and the plug-in's own OFX mutexes; the Python GIL; then
         the short data mutexes. The renders that the action starts upstream
         take the locks of the upstream nodes after all of these.
   :caption: The lock order (EffectInstanceRenderRoI.cpp, GPUContextPool.h,
             OfxEffectInstance.cpp, OfxHost.cpp, AppManager.h).

   flowchart TD
       N["Node render lock"] --> P["Plug-in lock (Unsafe)<br/>released around upstream renders"]
       P --> Q["OpenCL, Metal, CUDA queue,<br/>or OpenGL context"]
       Q --> C["Clip preferences (read)<br/>plug-in's OFX mutexes"]
       C --> U["Upstream nodes:<br/>the same locks, in the same order"]
       C --> GIL["Python GIL"]
       U --> GIL
       GIL --> D["Short data mutexes<br/>(knobs, curves, nodes, cache, schedulers)"]

.. _maint-render-locks:

Render locks
~~~~~~~~~~~~

These locks guard the plug-in code of the render action, not data
(``RenderLock`` in ``EffectInstanceRenderRoI.cpp``). The render action of an
Unsafe or Instance-safe effect (or of an effect without concurrent OpenGL
renders, on its main instance) runs under the node's lock, so it never runs
twice at the same time on the node. That of an Unsafe plug-in also runs under
the plug-in's lock, taken after it. The action may render images upstream:
``getImage`` of an image that was not rendered before the action (a frame not
asked for in ``getFramesNeeded``, a larger region), or an identity tile.

The node locks are taken from downstream to upstream and held during the whole
action. A plug-in lock is taken last, and released while the thread renders
upstream or waits for the pixels of other threads: the nested ``renderRoI``
releases it (``UpstreamRenderLockRelease``) before it renders anything or
waits for other threads, and takes it again when it returns. The locks of
Unsafe plug-ins are shared by nodes anywhere in the graph: holding one while
waiting upstream could deadlock two renders. The code of an Unsafe plug-in
still never runs on two threads at once, but a render of another node of the
plug-in may run while an action waits in ``clipGetImage``.

The plug-in lock is held by the render action, not by a thread
(``PluginRenderLock``). The threads of the multi-thread suite that the action
starts hold it with the action's thread, each one once, from before the
action's thread may release it to the end of its thread function
(``EffectInstance::SpawnedThreadRenderLock``, taken in
``OfxHost::multiThread()`` before the action's thread waits for them). Their
upstream renders release it and take it back, as on the action's thread, and
the action's thread releases its own hold while it waits for them
(``SpawnerRenderLockRelease``). The lock is free when no thread holds it for
the action: then no code of the action runs, and another render action of the
plug-in may run, as when the action waits in ``clipGetImage``. Taking it for
the action that holds it never waits.

The plug-in lock is taken back while the action still holds its clip
preferences and any mutex that the plug-in locked across ``clipGetImage``
(`CP.22 <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-unknown>`_):
Natron can't see the plug-in's own locks. **Known not to work**: an Unsafe
plug-in that holds its own mutex across ``clipGetImage`` can deadlock two of
its nodes, on the CPU too: one render holds the mutex and waits to take the
plug-in lock back, the other holds the plug-in lock and waits for the mutex.

The "being rendered elsewhere" wait (step 11 of
:ref:`maint-renderroi-example`) follows the same rule: a thread waits for the
pixels of another thread with its plug-in lock released.

.. _maint-gpu-locks:

GPU renders
~~~~~~~~~~~

A GPU render holds GPU resources during its action: a GPU context (or queue)
current for the frame, and the instance's attachment to it (HostSupport's
``Attachment``, which may make the instance wait for the renders on another
context before it attaches it to this one). The two kinds of GPU resources
take different places in the order:

- **A context taken in the action, after the render locks** (Natron's OpenGL
  contexts, ``OpenGLActionContext``). The context is the last render lock, so
  the rule is: **a thread that holds a context waits for nothing that may wait
  for a context**: no render lock, no pixels of another thread, no work of
  another thread. A thread that waits for a context may hold render locks.
  openfx HostSupport relies on the same rule for its contexts and attachments.
  Inside an OpenGL render action the context can't be released (the plug-in's
  GPU state is in it), so the images rendered upstream for that action never
  wait (``GPURenderAction``): their render locks are only tried
  (``RenderLock::Mode::eTryLock``) and never released, and pixels being
  rendered by another thread are not waited for. When an upstream render would
  have to wait, the input fetch fails (``kOfxStatErrMemory``,
  ``GPURenderAction::refuseWait()``). The renders on the way are then neither
  cached nor reported as failures, and the effect renders the frame again
  without the GPU, by the same rule as an input texture that can't be
  allocated. A plug-in that can only render on the GPU fails then. The plug-in
  lock of an OpenGL render is never released: taking it back would wait with
  the context held. While a thread holds a context, its tiles and its OFX
  thread function run on it (``OpenGLFrameLease::contextOfThisThread()``, see
  :ref:`spawned threads <maint-spawned-threads>`).
- **A queue taken in the action, after the render locks** (the queues of
  OpenCL, Metal and CUDA, ``GPUFrameResources``). Taking one never waits, and
  nobody waits for one: HostSupport's sessions never wait for another thread,
  only for GPU work (their own, or, in CUDA's ``cuMemFree``, that of the
  device's other streams). So it needs no place in the order: the renders
  upstream of such an action take their locks and wait for pixels as on the
  CPU, and the plug-in lock of an Unsafe plug-in is released for them. An
  action of a buffer API nested in an OpenGL action follows the OpenGL rule,
  since its thread holds the context.

The context comes last because a frame never holds one for its whole render:
the frames that render on the CPU are never capped by the number of contexts,
and an OpenGL action can wait for one with its render locks held.

The clip preferences of the effects upstream of an OpenGL action come after the
context too: upstream of an OpenGL action, the actions only try them for
reading (``EffectInstance::lockForReadInAction()``), and the GPU action renders
again without the GPU when they are not free. A render there holds the clip
preferences of its effect from before its first action (the frame range, then
the Begin Sequence Render action) to after its End Sequence Render action, so
that a writer that comes in between refuses none of them: an End would
otherwise be missing after its Begin. The OpenGL effect's own clip
preferences come before the context: its render takes them for reading after
its render locks and before the context, waiting for them as its actions on
the CPU do (it holds no context yet), and holds them through its OpenGL
action, whose actions then take them again at once (the lock is recursive).
A parameter change of the effect during its OpenGL render then waits for the
render, as it waits for a render action on the CPU. Waiting for the clip
preferences of an effect upstream could close a cycle: a
render X, in the render action of an effect E that renders on its main
instance, as most do (render clones have their own lock), holds E's clip
preferences for reading and fetches an image upstream from an OpenGL node,
whose action waits for a context. The main thread refreshes E's metadata
(``OfxEffectInstance::onMetadataRefreshed()``, after a parameter change) and
waits for E's write lock, behind X. A render Y that holds the context X wants
fetches E's image in its OpenGL action: E's actions take E's clip preferences
for reading, which waited behind the main thread's write.

The plug-in's own locks are invisible to Natron here too: one that holds its
own mutex across ``clipGetImage``, while another of its renders holds a
context and wants that mutex, deadlocks, as it would with any host that
follows HostSupport's rule.

``GPUContextPool``'s own mutexes are short: ``detachMutex`` before ``mutex``,
and neither is held while a render clone is destroyed. The waits for a context
and the detaches of render clones (``detachDeferred()``,
``detachDeferredClonesOf()``, ``OfxEffectInstance::dettachAllOpenGLContexts()``)
release the GIL first: the render that holds the context may need it.

Spawned threads and the plug-in lock
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The threads of the multi-thread suite hold the plug-in lock of the Unsafe
plug-in whose render action started them, for that action (see
:ref:`maint-render-locks`): a thread function that renders another node of the
plug-in upstream releases its hold, and the render upstream takes the lock once
no thread of the action holds it, the action's thread waiting for its thread
functions without it. **Known not to work**: a thread function that waits for
another one (a barrier) while that one renders upstream keeps its hold, and the
render upstream waits for it: the plug-in's own synchronisation, which Natron
can't see, as with its own mutexes. The tile threads of an
``eRenderSafetyFullySafeFrame`` effect have no render lock of their own and
need none: the effect holds no render lock, and the locks that the starting
thread holds downstream were released (the plug-in locks) or come before the
upstream ones in the order (the node locks).

Short data mutexes
~~~~~~~~~~~~~~~~~~

Most mutexes guard a few members and are taken last. Where two of them nest,
the order is:

- **Knobs and curves**: a knob's ``_valueMutex``, then a ``Curve``'s ``_lock``,
  then the knob's ``_exprResMutex``, a leaf (``Knob.h``, ``CurvePrivate.h``).
  Never two knobs' ``_valueMutex`` at once: ``Knob<T>::copyValueForType()``
  reads the other knob's values first, then locks its own. An expression is
  evaluated without ``_valueMutex``: it takes the GIL, and Python may read the
  knob (``Knob<T>::getValueFromExpression()``). ``Tests/KnobLockOrder_Test.cpp``
  stresses these orders.
- **Nodes and groups**: a node's ``inputsMutex`` before its group's
  ``nodesLock`` (``NodeGroup.cpp``); the input redirections are applied without
  ``inputsMutex`` (``Node::getInputInternal()``).
- **Images being rendered**: ``imagesBeingRenderedMutex`` is never held while
  blocking on an ``ImageBeingRendered::lock`` (``EffectInstancePrivate.h``);
  it may be taken while that lock is held (``clearPixelsThatNoRenderOwns()``).
- **Images**: an image's lock (``Image::ReadAccess``, ``Image::WriteAccess``,
  and the bitmap of the pixels being rendered) is held only around Natron's own
  reads and writes of it. An ``OfxImage``, which a plug-in keeps across
  ``clipGetImage``, holds an ``Image::BufferPin`` instead, and so does a plug-in
  that waits in its render action for its earlier frames (a sequential one,
  such as WriteFFmpeg), which therefore needs no copy of its source images:
  the buffer can't be resized in place, but the other threads render the other
  pixels of the image meanwhile. A lock held there made them wait for a
  plug-in that waited for them. A pinned image that must grow is copied, and
  the grown copy replaces it in the cache (``growPinnedImage()``,
  ``Cache::swapOrInsert()``); when two threads grow it at the same time, the
  second one grows the first one's copy, so that the image has one entry.
  A render grows a cached image that is too small before it marks the pixels
  that it renders, so that it marks them in the image that it renders into.
  This costs:

  - memory: the old buffer stays alive, outside the cache's count once it is
    replaced, until the last ``OfxImage`` releases it, next to the grown copy;
  - pixels: the pixels that a render was writing into the old image when it
    was copied stay marked as being rendered in the copy
    (``Image::copyAndResizeForReplacementIfNeeded()``), and that render gives
    them to the copy, rendered or not, when it ends
    (``Image::forwardRenderedPixels()``), and wakes up the renders that wait
    for them there. Growing an image no longer makes a render render again
    the pixels that another render is writing, and a render in frame order (a
    sequential plug-in) sees no frame rendered again out of order for that
    reason. (The pixels left to render are a few rectangles around those not
    rendered, which may include pixels that another render is writing: a render
    may render those again, with the same values.) The copy reads those pixels
    while they are written, a race that is harmless: the values copied are
    replaced before anything reads them. The links between the images are weak
    references, which keep no image alive: each copy has the list of the images
    that it replaced, directly or through other copies, and is a replacement of
    each of them (``Image::setReplacedImage()``), so that a render gives its
    pixels to the newest copy when a copy between them is gone, and a render
    waiting for pixels in the copy waits while a render of one of those images
    runs. A render that finds pixels still being rendered once no render of
    the image or of the images it replaced runs marks them as not rendered, and
    renders them (``waitForImageBeingRenderedElsewhere()``): no pixel stays
    marked as being rendered for good. The copy is made, and the pixels left to
    render are read and marked, under the old image's ``_replacementsMutex``,
    which is taken after ``ImageBeingRendered::lock`` and
    ``imagesBeingRenderedMutex`` and before the image's lock, and never with
    another image's ``_replacementsMutex``: a render that marks its pixels
    after the copy knows that the copy doesn't have them.

  The stroke image of a paint stroke being drawn is not cached, and the render
  of the previous tick may hold it: the next tick draws into a copy, which
  becomes the stroke image (``RotoStrokeItem::renderSingleStroke()``), and
  holds the image's lock for writing while it draws, so that no ``OfxImage``
  pins it then.
- **The cache**: ``Cache``'s ``_lock`` before ``CacheCleanerThread``'s
  ``_requestQueueMutex`` (``Cache.h``); in ``CacheCleanerThread`` and
  ``DeleterThread``, ``mustQuitMutex`` before the queue's mutex.
- **Schedulers**: ``GenericSchedulerThread``'s ``mustQuitMutex``, then
  ``enqueuedTasksMutex``, then ``abortRequestedMutex``, then
  ``threadStateMutex``; ``startRequestsMutex`` is taken inside
  ``mustQuitMutex``, and ``executingOnMainThreadMutex`` inside
  ``mustQuitMutex`` and ``abortRequestedMutex``
  (``GenericSchedulerThread.cpp``).

.. _maint-mutex-types:

Mutex types
~~~~~~~~~~~

Engine code uses ``RecursiveMutex`` (``Engine/Mutex.h``) instead of
``std::recursive_mutex``, and ``SharedMutex`` (``Engine/SharedMutex.h``)
instead of ``std::shared_mutex``; they lock with the same ``std::lock_guard``,
``std::unique_lock`` and ``std::shared_lock`` as the standard types. Both
matter for the Windows builds made with GCC (MSYS2 UCRT64), whose libstdc++
builds these types on winpthreads:

- ``std::recursive_mutex`` is initialized statically there and never
  destroyed, so each one that was locked leaks a heap block and a Windows
  handle when its object is destroyed, and knobs and curves, which have one
  each, are created and destroyed by the thousand. ``RecursiveMutex`` destroys
  the native mutex.
- ``std::shared_mutex`` is a winpthreads read/write lock, which older
  winpthreads could fail to lock when two threads locked it for the first
  time at once, and which is never destroyed either. ``SharedMutex`` is a
  Windows slim reader/writer lock (``SRWLOCK``) on every Windows build (the
  GCC, Clang and Microsoft compilers alike; Microsoft's ``std::shared_mutex``
  is one too), and ``std::shared_mutex`` on the other systems.

``std::mutex`` is fine everywhere: libstdc++ on MinGW initializes and
destroys it. Qt's locks (``QMutex``, ``QRecursiveMutex``, ``QReadWriteLock``)
are fine too. The two headers give the details; ``Tests/Mutex_Test.cpp`` and
``Tests/SharedMutex_Test.cpp`` test the two types.

.. _maint-thread-safety-analysis:

Thread-safety annotations
~~~~~~~~~~~~~~~~~~~~~~~~~

Inside ``namespace Natron``, ``QMutex``, ``QRecursiveMutex``,
``QReadWriteLock``, ``QMutexLocker``, ``QReadLocker``, ``QWriteLocker`` and
``QWaitCondition`` are not Qt's classes but wrappers with the same names
(``Global/QtLocks.h``, included by ``Global/Macros.h``). They call the same Qt
functions, and carry the annotations of `Clang's thread-safety analysis
<https://clang.llvm.org/docs/ThreadSafetyAnalysis.html>`_. A read/write lock
that a thread may take again is a ``QRecursiveReadWriteLock`` (Qt's
``QReadWriteLock::Recursive`` mode), since the analysis tells a recursive lock
by its type. Code outside the namespace, and the tests, which use the Engine
after ``NATRON_NAMESPACE_USING``, write ``NATRON_NAMESPACE::QMutex`` for the
lock of an Engine object.

The members that a mutex guards are declared with ``GUARDED_BY(mutex)``, and
the functions that expect their caller to hold it with ``REQUIRES(mutex)``.
With Clang 21 or later (Apple clang 21 included), CMake adds
``-Wthread-safety`` (option ``NATRON_THREAD_SAFETY_ANALYSIS``, on by default),
which warns when such a member is used without its mutex, and when a function
returns with a lock that it should have released. The CI's test builds make
these warnings errors where their compiler has the analysis (option
``NATRON_THREAD_SAFETY_WERROR``, which :doc:`building` describes, with the
builds that turn it on); a red job is fixed before the merge, like any other.
A function that takes or releases a lock for its caller says so with
``ACQUIRE``, ``ACQUIRE_SHARED`` or ``RELEASE`` (``Image::lockForRead()``, ``lockForWrite()`` and ``unlock()``).
Where the analysis can't follow the lock (one held across calls of another
code, such as the OFX multi-thread suite's mutexes, which the plug-in locks and
unlocks, or a lock held while a flag says so), the functions that take and
release it are marked ``NO_THREAD_SAFETY_ANALYSIS``, with a comment that says
who holds it. The analysis
works within each function and sees only what is annotated; the standard
mutexes (``std::mutex``, ``RecursiveMutex``, ``SharedMutex``) are not
annotated. GCC and MSVC compile the same wrappers without the analysis.

.. _maint-gil:

Threads and the GIL
-------------------

Python runs on several threads: scripts and callbacks on the main thread,
Python expressions and render callbacks on the render threads. Each one holds
the Python GIL while it runs Python, through ``PythonGILLocker``
(``Engine/AppManager.h``). The main thread initializes Python, then releases
the GIL at once (``initializePython3()`` in ``Global/PythonUtils.cpp``), so the
main thread too takes it with a ``PythonGILLocker`` before it calls Python.

- **Lock order: a lock held while running Python comes before the GIL.** Some
  locks are held across code that may take the GIL: a render action, which may
  evaluate a Python expression, holds the render lock of its effect, the clip
  preferences lock (``preferencesLock``, for reading) and the OFX suite mutexes
  it locked. A thread that holds the GIL must not block on such a lock, nor
  wait for another thread (a render, the multi-thread suite, an OpenGL
  context): it would deadlock with a thread that holds the lock and waits for
  the GIL. Short locks that are never held while taking the GIL (e.g. the value
  of a knob) are fine. Release the GIL first with ``PythonGILUnlocker``, a
  no-op on threads that don't hold it, as in
  ``OfxClipInstance::getInputImageInternal()``, ``OfxHost::multiThread()``,
  ``OfxHost::mutexLock()``, ``OfxEffectInstance::onMetadataRefreshed()``,
  ``OpenGLActionContext``, ``AppInstance::startWritersRendering()`` (and the
  Python ``app.render()``), ``Project::quitAnyProcessingForAllNodes_blocking()``
  and ``NodeCollection::clearNodesBlocking()``. See `CP.21
  <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-lock>`_
  and `CP.22
  <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-unknown>`_.
- No Python API may be called while a ``PythonGILUnlocker`` exists, except
  through a ``PythonGILLocker``. Declare the unlocker before the lock it
  protects, so that the GIL is taken again after the lock is released.
- ``renderRoI`` releases the GIL only while it waits for an OpenGL context
  (``OpenGLActionContext``). **Known not to work**: a render started on a
  thread that holds the GIL waits for its render locks, its tiles and the
  pixels of other threads with the GIL held. The entry points above release
  it, but a render that a script starts on the main thread without going
  through one of them (the Viewer's current frame, rendered on the main thread
  when multi-threading is off) doesn't.
- Tests: ``Tests/OfxInstanceChangedGIL_Test.cpp`` holds the GIL as a script does
  while another thread needs it, with a watchdog that aborts on a deadlock;
  ``Tests/PythonGILUnlocker_Test.cpp`` tests the unlocker.

.. _maint-aborts:

Aborts
------

Because feedback must be immediate, any render in flight can be **aborted**.

- **The flag.** Each render request has an ``AbortableRenderInfo``
  (``AbortableRenderInfo.h``), created where the render starts (a writer's
  frames in ``OutputSchedulerThread.cpp``, the Viewer's with their render age
  in ``ViewerInstancePrivate.h``, a preview in ``Node.cpp``; the render args
  of an action get one that can't be aborted), and kept, as a weak pointer, in
  the :term:`ParallelRenderArgs` of the tree. ``setAborted()`` sets an atomic
  counter, and wakes the renders that wait for an OpenGL context
  (``GPUContextPool::wake()``).
- **Who aborts.** ``GenericSchedulerThread::abortThreadedTask()``, through
  ``RenderEngine::abortRenderingAutoRestart()`` or
  ``abortRenderingNoRestart()``. ``EffectInstance::abortAnyEvaluation()``
  aborts the renders of the output nodes downstream of a node: a significant
  knob change calls it (``onSignificantEvaluateAboutToBeCalled``), and so do
  the input changes (``NodeInputs.cpp``). The abort doesn't wait for the
  renders to end.
- **Who checks it.** ``EffectInstance::aborted()``, which reads the abort info
  of the thread (``AbortableThread::getAbortInfo()``) or, on another thread,
  of the node's thread-local render args; for playback and renders to disk it
  also checks ``isSequentialRenderBeingAborted()``, and a Viewer render is
  aborted when a sequential render of its Viewer starts. ``renderRoI`` checks
  it before and after the render action, ``waitForImageBeingRenderedElsewhere``
  in its wait loop (every 50 ms), ``ViewerInstance::renderViewer_internal``
  around its render, and the wait for an OpenGL context through its abort
  callback. OFX plug-ins check it with the ``abort`` function of the image
  effect suite (``OfxImageEffectInstance::abort()``).
- **A render that ignores it.** If a thread registered for the render
  (``AbortableRenderInfo::registerThreadForRender()``) still runs in an action
  of a node 5 s after the abort (``NATRON_ABORT_TIMEOUT_MS``), the
  aborted-render watchdog reports the node and the action it is stuck in
  (``AbortableRenderInfo::reportStalledThreads()``). ``setAborted()`` hands
  the render to the watchdog (``AbortedRenderWatchdog::watch()``), and the
  render leaves it when its last thread unregisters. Only the renders that
  are aborted are watched: ``setAborted()`` is called for those of the
  schedulers' render threads (renders to disk, playback) and for the
  Viewer's requests; the infos of the previews, the tracker and the actions
  are never aborted. The
  watchdog is one thread, owned by the ``AppManager``, that sleeps on a
  condition variable until the nearest deadline: it reports the renders of
  every thread, in GUI and background mode, without an event loop. The
  report is a dialog on the main thread (a queued call, which the watchdog
  doesn't wait for) for a render of the Viewer (its current frame, playback,
  a paint stroke: ``isInteractive()``) in GUI mode, unless a reader or a
  writer is stalled; it is an entry of the error log otherwise (renders to
  disk, and every render in background mode). While a dialog is shown, the
  other reports go to the error log, and so does the report of a render
  that ended before its dialog came up.
  The watchdog's mutex is a short data mutex, never held while it calls the
  render info; the report takes the render's ``threadsMutex``, then each
  thread's own mutex (``AbortableThread::getCurrentActionInfos()``). When you
  write a long-running loop in render code, check ``aborted()`` periodically:
  a render that ignores aborts makes the whole UI feel stuck.

.. _maint-threading-mistakes:

Common mistakes
---------------

These are the threading mistakes that recur in Natron's history, each with
the rule of this chapter that it breaks.

- **Reading the live state in render code.** A render that reads a node's
  inputs, hash or parameters from the node instead of its
  :term:`ParallelRenderArgs` sees a change made while it renders, and mixes
  two states in one frame (see :ref:`maint-thread-ownership`).
- **Editing the graph off the main thread.** Creating, connecting or deleting
  a node from a render thread or a render callback races with the renders
  that use it. Python raises for it (``raiseIfNotMainThread()``); C++ code
  must assert it, and queue the edit as the ``*Later()`` functions do.
- **Blocking the main thread on a thread that needs it.** A scheduler thread
  waits in ``requestExecutionOnMainThread()``, a render thread may wait for a
  dequeue, a save may wait for a dialog: the main thread waits for them only
  through a ``GenericSchedulerThreadWatcher``, or while serving its events
  (see :ref:`maint-main-thread-handoff`).
- **Waiting with the GIL.** A thread that holds the GIL and waits for a lock
  of the order or for another thread deadlocks with any thread that needs the
  GIL to get there, e.g. a render that evaluates a Python expression.
  Release it first (``PythonGILUnlocker``, see :ref:`maint-gil`).
- **Holding a short mutex across user code.** A data mutex held while calling
  an OFX action, Python, a callback, or while emitting a signal (a direct
  connection runs the slot on the spot, under the mutex) puts that code inside
  the lock: copy the data, unlock, then call.
- **Waiting with an OpenGL context held** for a render lock, pixels or work
  of another thread (see :ref:`maint-gpu-locks`).
- **A new thread that skips the thread-local storage rules.** A thread that
  renders and never calls ``AppTLS::cleanupTLSForThread()`` leaves its render
  args for its next job; a thread spawned for a render that doesn't copy the
  storage of its parent (``CopiedTLS_RAII``) finds no render args at all (see
  :ref:`maint-thread-pool`). A new thread that renders derives from
  ``AbortableThread``, as the schedulers, the render threads and the
  ``OfxThread``\ s do: it gets the render stack size and carries the abort
  info.
- **Relying on the event loop in background mode.** A queued signal, a
  ``deleteLater()`` or a timer posted to the main thread doesn't run during a
  command-line render, unless the script calls ``app.waitForRenders()`` (see
  :ref:`maint-event-loop`).
- **A ``QTimer`` or a ``QObject`` used from the wrong thread.** A timer is
  started and stopped in its own thread; an object created on a render thread
  has that thread's affinity, and its queued slots and timers never run: the
  render threads run no event loop. Create such objects on the main thread,
  or post to it.
- **A long loop that ignores aborts.** Render code that loops without
  checking ``aborted()`` keeps the renders that the user cancelled alive
  (see :ref:`maint-aborts`).
- **A ``std::recursive_mutex`` or ``std::shared_mutex`` member.** On the
  Windows GCC builds, it leaks a handle per object, or may fail to lock: use
  ``RecursiveMutex`` or ``SharedMutex`` (see :ref:`maint-mutex-types`).
- **An effect destroyed on a render thread.** The last reference to an
  effect may drop on any thread, for example in a tile that ends after its
  node was deleted. A new effect is owned with ``GPUContextPool::EffectDeleter``
  (as ``NodeMain.cpp``, ``OfxHost.cpp`` and the render clones do), which
  leaves its destruction to the main thread
  (``GPUContextPool::destroyDetached()``).

.. _maint-threading-checklist:

Checklist for a change
----------------------

- **Which thread runs it?** If it touches the project, a node, its inputs or
  its knobs, the main thread; on a render thread, only the render args, the
  knob values and the render inputs. Assert it
  (``assert( QThread::currentThread() == qApp->thread() )``) where it matters.
- **Which locks does it hold, and what does it wait for?** Check them against
  the lock order, counting a wait for another thread as taking its locks. No
  lock across user code (OFX actions, Python, callbacks) except the render
  locks; no wait for another thread with the GIL, with an OpenGL context, or
  with a short data mutex held.
- **Waits**: on a condition variable with a predicate, in a loop (`CP.42
  <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-wait>`_),
  and checking ``aborted()`` if the wait is in a render.
- **The main thread** never blocks on a thread that may need it: use the
  queued waits, or serve the events while waiting.
- **The GIL**: release it (``PythonGILUnlocker``) before any wait for a lock
  in the order or for another thread.
- **Spawned threads**: see :ref:`spawned threads <maint-spawned-threads>`.
- **A new Python API that edits the graph** raises off the main thread
  (``raiseIfNotMainThread()``) and gets a ``*Later()`` twin.
- **Document each mutex** where it is declared: what it protects and where it
  is in the order.

Debugging
---------

- **Tests.** ``Tests/TestUtils.h`` has a ``Watchdog``, which aborts the test
  binary if a test doesn't finish in 60 s, so that a deadlock fails the test
  instead of hanging it. The race and lock tests are ``RenderThreadsTest.*``,
  ``RenderThreadSafety.*``, ``OfxRenderLock.*`` and ``OfxRenderLockGPU.*``
  (the render locks, and with OpenGL), ``OpenGLRenderers.*``,
  ``OfxMultiThreadSuite.*``, ``OfxInstanceChangedGIL.*``,
  ``OfxInstanceChangedLock.*``, ``PythonGILUnlocker.*``, ``KnobLockOrder.*``,
  ``KnobQueuedValue.*``, the main-thread handoff of a value set on another
  thread (``KnobChangeOnAnotherThread.*``,
  ``OfxInstanceChangedTest.ValueSetOnAnotherThread``,
  ``OfxInstanceChangedTest.ValueSetByARenderCallbackInABlockingRender`` and
  ``KnobExpressionCacheTest.ResultIsClearedOnTheThreadThatSetTheValue``),
  ``GenericSchedulerThread.*`` and the cache tests
  (``ImageCacheTest.*``, ``DiskCacheTest.*``, ``ViewerCache.*``).
- **ThreadSanitizer.** Configure a Debug or RelWithDebInfo build with
  ``-DNATRON_SANITIZE=thread`` (see :ref:`maint-building`) and run the tests
  with the options of the weekly *ThreadSanitizer* workflow (``tsan.yml``,
  see :doc:`github-builds`): it reports data races even when they don't
  break a test. With Qt 5 it reports the lock-order inversions
  ("lock-order-inversion") of the standard library's mutexes only, not those
  of Qt's mutexes, which it sees only as an ordering.
- **Stuck-thread backtraces.** A render that stops with the CPU near zero is
  waiting: attach a debugger and dump the backtraces of all the threads (see
  :ref:`maint-debugging`). The *Render soak* workflow
  (``render_soak.yml``, see :doc:`github-builds`) renders for hours and saves
  the backtraces of all the threads of a render that stops making progress.
- **The GIL.** Define ``DEBUG_PYTHON_GIL`` (``AppManager.h``) to log each
  thread that takes or releases the GIL.
