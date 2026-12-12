.. _maint-evol-render-engine:

Render engine: Natron 3.0 compared with 2.6
===========================================

TL;DR
-----

The unreleased Natron 3.0 replaced the recursive ``renderRoI`` of 2.x with a
render object per request (``TreeRender``), a request pass that builds a
dependency graph of per-node tasks (``FrameViewRequest``), a process-wide
queue that runs those tasks on the thread pool, render clones of every node
for each frame and view, and a cache of fixed-size tiles in memory-mapped
files. Nothing of it can be merged, but four of its ideas can be rebuilt on
2.x one at a time: a single render entry point, the dependency graph in
the request pass, cache keys hashed from values, and tile-granular caching.
The concurrent scheduler and the per-frame clones come last, if ever,
because they change the OFX threading contract, the knob model and the GPU
rules that 2.6 has since made strict.

Summary
-------

The 3.0 engine is a real redesign, not a refactor. In 2.6 a render is a deep
recursion: the output effect calls ``renderRoI`` on its input, which calls
``renderRoI`` on its own inputs, and so on, all on the calling thread, with
the per-frame context in thread-local storage (``ParallelRenderArgs``). In
3.0 the same work is split in two passes. The request pass walks the tree
once, creates one task per node, frame, view, scale and plane, and links each
task to the tasks it needs. A scheduler thread then runs every task whose
inputs are ready on the global thread pool, so independent branches of the
graph render at the same time, and several renders share the threads.

Most 2.6 concepts have a 3.0 counterpart, but few map one to one. The
request pass and its ``FrameViewRequest`` exist in both; in 3.0 the request
pass drives the render instead of only feeding it. Render clones exist in
both, with different meanings: a pool of spare instances used when the main
one is busy in 2.6, a shallow copy of every node for each frame, view and
render in 3.0. The three caches of 2.6 (node images, DiskCache, Viewer
textures) became one tile cache plus a cache of action results, and the
cache key became a hash of the parameter values instead of a change counter.

The 3.0 code also has gaps that a port must not inherit. Its cache was
designed to be shared between Natron processes, but that mode has been
compiled out since 2017: a second process falls back on a private cache.
Its instance-safe lock lives in each render clone, so, as written, two
clones of one node at different frames can call the render action of the
same OpenFX instance at once, which the OpenFX specification does not
allow. And it predates everything 2.6 added to rendering: the four GPU APIs
on openfx HostSupport, the per-frame OpenGL lease, sequential renders in
frame order, the transform-edge clamp and the depth guards.

The recommendation is to port ideas, in this order: one ``TreeRender``-like
entry point in front of ``renderRoI``; the request pass extended into a
dependency graph; value-based hashes per frame and view; a tiled image cache
inside one process. Each step keeps the 2.6 output and can be tested on its
own. The dependency-driven scheduler and the per-frame render clones are a
second stage for a later branch. The interprocess cache is not worth
porting. New 2.x work can keep that path open at little cost, by following
the rules at the end of this document.

Introduction
------------

This document opens the guide's section on the potential evolutions of Natron
(:ref:`maint-evolutions`), and the other documents of the section refer to it
whenever a design depends on the engine. It compares the render engine of the
``master`` branch, which holds the 3.0 work of 2016 to 2018, with that of
RB-2.6. It first describes the 3.0 engine: its components, its threads, its
cache and its GPU dispatch, and then follows one render request through it,
because the components only make sense together. It then describes the 2.6
engine, checking the chapters :ref:`maint-rendering`, :ref:`maint-engine`,
:ref:`maint-cache` and :ref:`maint-threading` against the code, so that the
two engines can be compared on facts. The comparison itself is a table that
maps each 2.6 concept to its 3.0 counterpart. The next two sections use that
table: the first splits a port into pieces, orders them by their dependencies
and lists the risks; the second says what new 2.x features should do now so
that such a port stays possible. The document ends with the decisions for the
maintainer.

Code references point to fixed commits: ``c53d0febc0`` for ``master`` and
``4ff1d0c1fc`` for RB-2.6. The 3.0 code still builds with qmake, Qt 4,
Python 2 and ``boost::shared_ptr``, and its Engine and Gui directories
differ from RB-2.6 by more than 200,000 added and as many removed lines, so
every port described here is a rewrite on the RB-2.6 code, in C++17 with
Qt 5 and C++20 with Qt 6.

The 3.0 render engine
---------------------

The engine has five parts. A *provider* asks for an image; a ``TreeRender``
holds that request; its request pass creates render clones and their tasks;
the ``TreeRenderQueueManager`` runs the tasks; and the caches keep what the
tasks produce. The diagram shows how they connect, and the sections below
take them in the same order.

.. mermaid::
   :alt: Providers (the Viewer playback scheduler, the writers' scheduler,
         the current-frame scheduler, previews, the tracker, the histogram,
         and getImagePlane inside a render) create a TreeRender and give it
         to the TreeRenderQueueManager. A LaunchRenderRunnable on the thread
         pool creates the render's main execution, whose request pass calls
         requestRender on the tree root. requestRender creates a render clone
         of each node for the render's frame and view, and a FrameViewRequest
         per scale and plane, linked to the requests it depends on. Requests
         without pending dependencies go into the execution's dependency-free
         set. The manager thread takes them from there and starts a
         FrameViewRenderRunnable for each on the thread pool, which calls
         launchNodeRender on the clone. The clone reads and writes tiles
         through an ImageCacheEntry in the tile cache, keeps action results
         in the general-purpose cache, and renders on the CPU, OpenGL or
         OSMesa with the contexts of the TreeRender. When a task ends, its
         listeners may become dependency-free and the manager is notified.
         When the root's request ends, the provider gets the render back.
   :caption: The components of the 3.0 render engine (TreeRender.cpp,
             TreeRenderQueueManager.cpp, EffectInstanceRenderRoI.cpp,
             Cache.cpp).

   flowchart TD
       subgraph prov ["Providers (TreeRenderQueueProvider)"]
           VDS["ViewerDisplayScheduler<br/>playback"]
           DRS["DefaultScheduler<br/>writers"]
           CFS["CurrentFrameRequestScheduler<br/>current frame"]
           OTH["previews, tracker, histogram,<br/>getImagePlane"]
       end
       QM["TreeRenderQueueManager<br/>one thread per process"]
       EX["TreeRenderExecutionData<br/>dependency-free set"]
       RC["render clones, one per node,<br/>frame, view and render"]
       FVR["FrameViewRequest per scale<br/>and plane, with its links"]
       TP["global QThreadPool<br/>FrameViewRenderRunnable::run()"]
       ICE["ImageCacheEntry<br/>tile states"]
       TC["tile cache<br/>256 buckets, 1 GiB tile files"]
       GPC["general-purpose cache<br/>action results"]
       GL["the TreeRender's<br/>OpenGL and OSMesa contexts"]
       prov -->|"TreeRender::create()<br/>launchRender()"| QM
       QM -->|"LaunchRenderRunnable"| EX
       EX -->|"request pass:<br/>requestRender()"| RC
       RC --> FVR
       FVR -->|"addTaskToRender()"| EX
       QM -->|"executeAvailableTasks()"| TP
       TP -->|"launchNodeRender()"| RC
       TP -->|"onTaskFinished()"| QM
       RC --> ICE
       ICE --> TC
       RC --> GPC
       RC -->|"CPU, OpenGL<br/>or OSMesa"| GL
       QM -->|"waitForRenderFinished()"| prov

TreeRender: one object per request
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Every render in 3.0 starts by filling a ``TreeRender::CtorArgs`` and calling
``TreeRender::create()`` (`TreeRender.h <m-treerender-h_>`_). The arguments
name the tree root, the frame and view, the region of interest in canonical
coordinates (empty means the whole region of definition), the plane, the
proxy scale and mipmap level, and flags for draft, playback, cache bypass and
paint strokes. They also list *extra nodes to sample*: the Viewer asks for
the image of the node under the colour picker, which is upstream of the root,
in the same render.

The ``TreeRender`` is the shared state of the render. It holds the abort
flag (an atomic, read by every task), the statistics, the preferences read
once at the start (NaN handling, transform concatenation) and the two OpenGL
contexts of the render, one on the GPU and one OSMesa, taken from the
context pool in ``create()`` but not yet attached to a thread
(`fetchOpenGLContext <m-fetchgl_>`_). It also keeps the list of render
clones created for it, which it removes when the provider has waited for it
(``cleanupRenderClones()``).

A ``TreeRender`` may run several *executions* (``TreeRenderExecutionData``).
The main one renders the root. Others are created later, in the same render
and with the same clones: one per extra node to sample whose image the main
execution did not produce, and one each time a render action fetches an
input image that the request pass did not foresee (``getImagePlane()`` calls
``launchSubRender()``, `EffectInstance.cpp <m-getimageplane_>`_).

.. _maint-evol-render-engine-clones:

Render clones per frame and view
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The request pass works on copies of the nodes. For each node it visits,
``requestRender()`` calls ``KnobHolder::createRenderClone()`` with the key
(frame, view, ``TreeRender``) and reuses the clone if one exists for that
key (`Knob.cpp <m-createclone_>`_, `requestRender <m-requestrender_>`_). The
code says why: most knob functions take a frame and a view, and a clone per
frame and view lets them find both locally, "to avoid the use of thread
local storage".

A clone is shallow. Its knobs are render-clone knobs that share the value
data of the main knobs, plus a cache of the values read during the render,
keyed by dimension, frame and view, so that a value stays the same for the
whole render even if the user edits it (`Knob.h <m-valuescache_>`_). The
clone freezes its inputs too: ``createRenderCopy()`` copies the main
instance's input pointers and creates the input clones for the same key
(`EffectInstance.cpp <m-createcopy_>`_), so the graph cannot change under
the render. Each clone has its own ``RenderCloneData``: its requests, its
frozen inputs, cached frame range and metadata, and the instance-safe mutex
(`EffectInstancePrivate.h <m-clonedata_>`_). A ``NodeGroup`` is never cloned,
because it does not render.

For OpenFX nodes the clone shares the main instance's OpenFX image effect
(``_imp->common``, `OfxEffectInstance.cpp <m-ofxclone_>`_): the plug-in sees
one instance handle. The parameter suite finds the knob of the right clone
through a thread-local "current OFX effect"
(`resolveRenderKnob <m-resolveknob_>`_), and ``EffectInstanceTLSData`` still
holds the arguments of the current action for ``clipGetImage`` and the clip
region of definition (`EffectInstanceTLSData.h <m-tlsdata_>`_). So 3.0 did
not remove thread-local storage; it moved it from the whole render to the
OpenFX boundary.

The request pass: a graph of FrameViewRequest
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Within one clone, a ``FrameViewRequest`` identifies what is left of the
render arguments: mipmap level, proxy scale and plane
(`FrameViewRequest.h <m-fvr-h_>`_). It holds the merged region of interest of
all its requesters, the results of the actions for this frame and view
(region of definition at each mipmap level, frames needed, planes produced
and needed, distortion), the cache policy, the render device, the output
images, and a status: not rendered, pass-through, pending or rendered. It
also holds two lists per execution: its *dependencies* (the requests it must
wait for) and its *listeners* (the requests that wait for it).

``requestRender()`` builds this graph from the root
(`requestRenderInternal <m-requestinternal_>`_). For each node it rounds the
time to an integer if the effect cannot render at fractional times, gets
the region of definition at each mipmap level up to the requested one, then
handles, in order, the planes that pass through to an input, the identity
case and the concatenation of transforms; each of these may end the visit
with the status "pass-through" after recursing on the input that really
renders. It then rounds the region of interest to the tile grid (see the
cache below), merges it into the request's region, chooses the cache policy
and the render device, and looks up the tiles already in the cache. Only if
some tiles are left to render does it recurse into the frames needed of each
input (``handleUpstreamFramesNeeded()``), adding each input request as a
dependency. Each request then goes to ``addTaskToRender()``, which puts it
in the execution's dependency-free set if it has no dependency left.

The number of listeners is the 3.0 form of 2.6's "visits count": a node
whose output is read by several requests is cached even if it would not be
otherwise, and an OpenGL render that would be read twice falls back on the
CPU, because OpenGL results are never cached
(`shouldRenderUseCache <m-shouldcache_>`_, `resolveRenderBackend
<m-resolvebackend_>`_).

The scheduler and the threads
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``TreeRenderQueueManager`` is one ``QThread`` for the whole process
(`TreeRenderQueueManager.h <m-qm-h_>`_). ``launchRender()`` queues the render
under its provider and starts a ``LaunchRenderRunnable`` on the global thread
pool, which runs the request pass and appends the execution to the queue.
The manager thread loops in ``launchMoreTasks()``
(`TreeRenderQueueManager.cpp <m-launchmore_>`_): it starts every
dependency-free task of the oldest execution, then at most one task of each
later execution while threads are free, and, during playback, asks the
provider for more frames when threads are still idle. Each task is a
``FrameViewRenderRunnable`` that calls ``launchNodeRender()`` on its clone,
then ``onTaskFinished()``, which removes the task from the dependencies of
its listeners and wakes the manager (`TreeRender.cpp <m-taskfinished_>`_). A
pass-through task is run inline instead of on the pool.

A thread that must wait gives its slot back to the pool. ``launchSubRender()``
releases the thread while it waits for the sub-execution, and the
``ReleaseTPThread_RAII`` guard does the same around the plug-in and
instance-safe locks, using ``QThreadPool::releaseThread()`` and
``reserveThread()``. Without this, a full pool of threads that all wait for
sub-renders would deadlock.

Inside one task there are two more levels of parallelism. A plug-in that is
``eRenderSafetyFullySafeFrame`` on the CPU gets its render window split
across threads by ``HostFrameThreadingRenderProcessor``, and the OpenFX
multi-thread suite uses the same ``MultiThread`` code
(`MultiThread.h <m-multithread_>`_). Because two threads of a host
frame-threaded render may reach ``getImagePlane()`` on the same input
request, a sub-render that would have to write into an image read by others
runs in a new, isolated ``TreeRender`` instead
(``launchIsolatedRender()``; the long comment in
`FrameViewRequest.h <m-fvr-h_>`_ explains the trade-off).

Above the manager, the output schedulers of 2.6 survive with new insides.
``OutputSchedulerThread`` is still a ``GenericSchedulerThread`` that orders
the frames of a playback or of a render on disk, but it is now a
``TreeRenderQueueProvider``: each frame is one or more ``TreeRender`` objects
(``createFrameRenderResults()``), and there are no ``RenderThreadTask``
threads any more (`OutputSchedulerThread.h <m-ost-h_>`_). The Viewer's
current-frame scheduler became ``CurrentFrameRequestScheduler``, and a new
``ProcessFrameThread`` uploads finished frames to the Viewer texture, on the
main thread or while holding its OpenGL context. The Viewer itself became a
group (``ViewerNode``, `ViewerNode.h <m-viewernode_>`_) whose internal
``ViewerInstance`` nodes, one per input A and B, are the roots of the
renders (`ViewerDisplayScheduler.cpp <m-viewerargs_>`_); the
:ref:`maint-evol-ocio-display` document describes what 3.0 built on that
group for colour management.

.. _maint-evol-render-engine-tile-cache:

The tile cache
~~~~~~~~~~~~~~

3.0 has two caches, both instances of ``Cache<persistent>``
(`AppManager.cpp <m-cachecreate_>`_). The *general-purpose* cache lives in
RAM only and keeps the results of the actions (region of definition,
identity, frames needed, frame range, metadata, planes,
``EffectInstanceActionResults.h``); a thread that finds an entry being
computed by another thread waits for it (``CacheEntryLocker``). The *tile
cache* keeps the images. Its memory is a set of fixed-size tiles of one
channel each, 16 KiB, so the tile size in pixels depends on the bit depth
:math:`b` in bytes per sample (`Cache.h <m-tilesize_>`_):

.. math::

   t_w \, t_h \, b = 16\,384,
   \qquad
   (t_w, t_h) =
   \begin{cases}
   (128, 128) & b = 1 \text{ (8 bits)} \\
   (128, 64)  & b = 2 \text{ (16 bits, half)} \\
   (64, 64)   & b = 4 \text{ (float)}
   \end{cases}

The request pass rounds every region of interest :math:`(x_1, y_1, x_2,
y_2)` that it renders to this grid, then clips it to the region of
definition at the same scale, :math:`D` (``RectI::roundToTileSize()``):

.. math::

   R' = \left( t_w \left\lfloor \frac{x_1}{t_w} \right\rfloor,\;
               t_h \left\lfloor \frac{y_1}{t_h} \right\rfloor,\;
               t_w \left\lceil  \frac{x_2}{t_w} \right\rceil,\;
               t_h \left\lceil  \frac{y_2}{t_h} \right\rceil \right)
        \cap D

so the render windows that plug-ins see are larger than in 2.6 and aligned
on the tiles, except on the edges of :math:`D`. A plane of :math:`c`
channels over :math:`R'` takes

.. math::

   n = c \cdot \frac{x_2' - x_1'}{t_w} \cdot \frac{y_2' - y_1'}{t_h}

tiles. An RGBA float HD frame, :math:`1920 \times 1080`, takes
:math:`4 \cdot 30 \cdot 17 = 2040` tiles, or 31.9 MiB for 31.6 MiB of pixels.
For small regions the rounding costs more: a 20-pixel tracker pattern still
reads and renders whole 64-pixel tiles.

The tiles live in memory-mapped files of exactly 1 GiB, 256 tiles for each of
256 buckets (:math:`256 \cdot 256 \cdot 16\,\text{KiB}`,
`Cache.cpp <m-filesize_>`_). A cache entry belongs to the bucket given by the
first two hexadecimal digits of its hash, and each bucket has its own lock,
its own list of free tiles and its own table of contents, a
``boost::interprocess`` managed buffer over a memory-mapped file. Because
the tiles and the tables are files in the cache directory, the cache
*persists* between runs of Natron.

An image does not point into the tiles. ``ImageCacheEntry``
(`ImageCacheEntry.h <m-ice-h_>`_) sits between an image and the cache: it
keeps a state per tile and mipmap level (not rendered, pending, rendered,
``ImageTilesState.h``), copies the cached tiles into the image's own buffer
(``fetchCachedTilesAndUpdateStatus()``), marks the missing ones as pending
for this thread, and after the render copies the new tiles back and marks
them rendered (``markCacheTilesAsRendered()``), or clears them on abort.
Another thread that needs a pending tile waits for it
(``waitForPendingTiles()``). This tile state plays the role of 2.6's
per-pixel bitmap and its "being rendered elsewhere" trimap, at the
granularity of a tile. The image buffer itself is RAM or an OpenGL texture
(``RAMImageStorage``, ``GLImageStorage``, `ImageStorage.h <m-storage_>`_), in
a packed or one-buffer-per-channel layout.

The cache key is a hash of content, not of history. Every object that affects
an image derives from ``HashableObject`` (`HashableObject.h <m-hashable_>`_)
and caches its hash per frame and view; the hash of an effect combines its
plug-in ID, the project's hash, the hashes of its knobs and the hashes of
its inputs at the frames it needs
(`appendToHash <m-appendhash_>`_). Undoing a change gives back the old hash,
so the old image is found again; in 2.6 it is not (see :ref:`maint-cache`).

The cache was also meant to be shared between Natron processes and to
survive the crash of one of them, with 256 interprocess mutexes in a shared
memory segment, a file lock, two named semaphores and timeouts to detect an
abandoned mutex (the algorithm is in the comments of `Cache.cpp
<m-robust_>`_). That mode was enabled in May 2017
(`1143d96 <c-robust-on_>`_) and removed again in August 2017, "locking is
much faster this way" (`2700e16 <c-robust-off_>`_). At ``c53d0febc0``,
``NATRON_CACHE_INTERPROCESS_ROBUST`` is commented out
(`Cache.cpp <m-robustdef_>`_): the first process
takes the persistent cache, and any other one prints "Another Natron process
is active" and uses a private cache (`Cache.cpp <m-busy_>`_,
`AppManager.cpp <m-cachecreate_>`_).

OpenGL and CPU dispatch
~~~~~~~~~~~~~~~~~~~~~~~

The render device is chosen per request, once, during the request pass
(`resolveRenderBackend <m-resolvebackend_>`_), among three back ends: the
CPU, OpenGL on the GPU, and OpenGL on OSMesa. A plug-in whose OpenGL support
is "needed" renders with OpenGL if the render has a GPU context, and is never
cached. A plug-in whose support is "true" renders with OpenGL only if its
result would not be cached, if a single request reads it, and if the render
window fits in the maximum texture size; otherwise it renders on the CPU. A
plug-in that renders on the CPU but can use OSMesa gets the OSMesa context
when the window fits. If none of this works for a plug-in that needs OpenGL,
the request fails with a persistent message. A failed render can retry with a
fallback device stored in the request.

The contexts belong to the ``TreeRender``, not to the frame or the thread:
``launchRenderForSafetyAndBackend()`` attaches the render's context to the
task's thread with ``OSGLContextAttacher``, calls the plug-in's
``attachOpenGLContext`` action, renders, and detaches if the plug-in does not
support concurrent OpenGL renders
(`EffectInstanceRenderRoI.cpp <m-safety_>`_). The same function takes the
plug-in lock for unsafe effects and the clone's instance-safe mutex for
instance-safe ones. Images between nodes may stay OpenGL textures; the
reader converts them with ``getImagePlane()`` when its device differs. The
contexts themselves are 3.0's own ``OSGLContext`` classes for GLX, WGL, CGL
and OSMesa, which 2.x later replaced with openfx HostSupport.

The life of one render request in 3.0
-------------------------------------

The components above are easier to follow on one request. Suppose the user
changes a parameter of a Blur that sits between a Read and the Viewer. The
current-frame scheduler creates a ``TreeRender`` whose root is the
``ViewerInstance`` of input A, with the visible region as its region of
interest.

.. mermaid::
   :alt: The provider creates a TreeRender and launches it. On a pool thread,
         the manager's LaunchRenderRunnable creates the main execution, which
         clones the Viewer process node and calls requestRender on it. The
         request pass goes up through the Blur clone to the Read clone; each
         gets its region of definition, rounds its region of interest to
         tiles and looks up its tiles in the cache, marking the missing ones
         pending. The Read has no dependency and becomes dependency-free; the
         Blur waits for the Read and the Viewer process for the Blur. The
         manager starts the Read task on the pool; its render action fills
         the tiles, which are copied to the cache. When it finishes, the Blur
         becomes dependency-free and is started; its render action gets the
         Read's image from the existing request. Then the Viewer process
         renders the same way. When the root request ends, the provider's
         wait returns, the render clones are removed, and the frame goes to
         the Viewer texture.
   :caption: One render request in 3.0 (TreeRender.cpp,
             TreeRenderQueueManager.cpp, EffectInstanceRenderRoI.cpp,
             EffectInstance.cpp).

   sequenceDiagram
       autonumber
       participant P as Provider
       participant Q as TreeRenderQueueManager
       participant X as Main execution
       participant V as ViewerInstance clone
       participant B as Blur clone
       participant R as Read clone
       participant C as Tile cache
       P->>P: TreeRender::create(): OpenGL contexts
       P->>Q: launchRender()
       Q->>X: LaunchRenderRunnable: createMainExecutionData()
       X->>V: createRenderClone(frame, view), requestRender()
       V->>V: RoD, pass-through planes, identity, concatenation
       V->>C: RoI rounded to tiles, lookupCachedImage()
       V->>B: requestRender(RoI of the input)
       B->>C: lookupCachedImage(): missing tiles marked pending
       B->>R: requestRender(RoI of the input)
       R->>C: lookupCachedImage(): missing tiles marked pending
       R-->>X: addTaskToRender(): no dependency
       B-->>X: addTaskToRender(): waits for the Read
       V-->>X: addTaskToRender(): waits for the Blur
       Q->>R: FrameViewRenderRunnable: launchNodeRender()
       R->>C: render action, markCacheTilesAsRendered()
       R-->>Q: onTaskFinished(): the Blur is dependency-free
       Q->>B: FrameViewRenderRunnable: launchNodeRender()
       B->>R: getImagePlane(): the Read's request, already rendered
       B-->>Q: onTaskFinished(): the ViewerInstance is dependency-free
       Q->>V: FrameViewRenderRunnable: launchNodeRender()
       V-->>Q: onTaskFinished(): the root request is done
       Q-->>P: waitForRenderFinished(), cleanupRenderClones()

1. **Create and launch.** The provider fills ``CtorArgs`` and calls
   ``TreeRender::create()``, which reads the preferences and takes the OpenGL
   contexts, then ``launchRender()``. The manager queues the render and starts
   a ``LaunchRenderRunnable`` (`createExecutionDataInternal
   <m-createexec_>`_).

2. **Request pass.** On that pool thread, the execution clones the root for
   the frame and view, resolves the plane and the region of interest if the
   caller gave none, and calls ``requestRender()`` on the root. The recursion
   reaches the Read through the Blur. Each node computes what it can without
   rendering, finds which tiles the cache already has, marks the others as
   pending, so that a concurrent render of the same image waits instead of
   computing it twice, and recurses only if something is missing. When the
   Blur's tiles are all cached, the pass stops at the Blur and the Read is
   never visited.

3. **Scheduling.** The pass leaves the Read in the dependency-free set. The
   manager thread starts it. If the Blur had two inputs on different
   branches, both reads would start at once on two threads; in 2.6 they
   render one after the other on the thread of the Blur.

4. **Rendering a node.** ``launchNodeRender()`` allocates the image, works
   out which rectangles are still missing, takes the lock that the effect's
   thread safety asks for, attaches the OpenGL context if the device is
   OpenGL or OSMesa, and calls the render action, split across threads if
   the plug-in allows host frame threading
   (`launchRenderInternal <m-launchinternal_>`_).
   The new tiles go to the cache, and threads that waited for them wake up.

5. **Inputs during a render.** When the Blur's render action asks for the
   Read's image (``clipGetImage``), ``getImagePlane()`` calls
   ``launchSubRender()`` for the same frame, view and region. The
   sub-execution finds the Read's request already rendered in the same
   clone and returns its image at no cost. A request for a frame that the
   request pass did not see creates the missing requests and renders them
   then.

6. **Completion.** When the root's request finishes, the execution is done.
   If the Viewer asked for the colour picker's node and the main execution
   did not produce it, the manager runs one more execution for it. The
   provider's ``waitForRenderFinished()`` returns, the clones are removed
   from their main instances, and ``ProcessFrameThread`` uploads the image
   to the Viewer.

The 2.6 render engine
---------------------

To compare the two engines, the 2.6 one has to be described as precisely.
The chapters of this guide that describe it were checked against
``4ff1d0c1fc`` for this document. What follows is a summary of them, with
the corrections found.

``EffectInstance::renderRoI`` (`EffectInstanceRenderRoI.cpp
<r-renderroi_>`_) is still the centre. ``RenderRoIArgs`` gives the frame,
view, mipmap level, region of interest, planes and bit depth;
``renderRoI`` computes the region of definition, handles pass-through
planes, identity and transform concatenation, looks up the cache, finds what
is left to render, renders its inputs by calling ``renderRoI`` on them
(``renderInputImagesForRoI()`` and ``treeRecurseFunctor()``,
`ParallelRenderArgs.cpp <r-treerecurse_>`_), and calls the render action on
each rectangle (``renderRoIInternal()``). The inputs of a node, and the
frames each needs, are rendered one after the other, on the calling thread.
The worked example in :ref:`maint-renderroi-example` follows this order
exactly.

The per-frame context is ``ParallelRenderArgs``
(`ParallelRenderArgs.h <r-pra_>`_), stored in the thread-local storage of
each effect by ``ParallelRenderArgsSetter`` for the duration of a frame. It
holds the frame and view, the node hash captured at the start, the abort
information, the statistics, the request-pass results for the node, the
frame's OpenGL lease, the "upstream needs a GPU" flag, the current thread
safety and OpenGL support, the alpha-to-color setting and the
frame-order state of sequential renders. Render threads that split a
render window into rectangles, or run the OpenFX multi-thread suite, copy this storage to the helper
threads.

The request pass, ``EffectInstance::computeRequestPass()``
(`ParallelRenderArgs.cpp <r-requestpass_>`_), runs before the Viewer, writer
and preview renders. It walks the tree without rendering and stores, per
node and per frame and view, a ``FrameViewRequest`` with the region of
definition, the identity data, the transforms to fold, the frames needed and
the union of the regions of interest (`ParallelRenderArgs.h
<r-fvr_>`_). ``renderRoI`` reads it back instead of calling the actions
again. It is the ancestor of the 3.0 request pass, and the 3.0
``FrameViewRequest`` grew out of this structure: both existed at the split.
But it records no dependencies, it has no status, and it does not drive the
render.

A *render clone* in 2.6 is a spare instance, used only when the main one is
busy (`getOrCreateRenderInstance <r-getrenderinstance_>`_). An instance-safe
effect, or an OpenGL render of an effect without concurrent OpenGL renders,
takes the main instance if it is free, else an idle clone from the node's
pool, else a new clone; the node's ``getRenderInstancesSharedMutex()``
serializes the render actions of all of them. For OpenFX, a clone is a
second OpenFX instance: ``OfxEffectInstance::createRenderClone()`` runs
``kOfxActionCreateInstance`` again and shares the parameter and clip
instances, and plug-ins flagged ``kOfxImageEffectPluginPropSingleInstance``
get no clone (`OfxEffectInstance.cpp <r-ofxclone_>`_).

The caches are described in :ref:`maint-cache` and match the code: three
``Cache`` instances (node images in RAM, the DiskCache node's images, and the
Viewer textures, ``FrameEntry``, which is the only tiled one), keys that
combine the node hash with the frame when the node varies with time, and a
node hash built from the *knobs age*, a counter that every significant knob
change increments (`Node.cpp <r-nodehash_>`_). An image covers its region of
definition; its **bitmap** records, per pixel, which pixels are rendered or
being rendered by another thread (`Image.h <r-bitmap_>`_).

One statement of :ref:`maint-engine` is wrong: it calls ``Image`` "the tiled
floating-point image buffer". A 2.6 ``Image`` is one contiguous buffer over
its bounds, of any bit depth (byte, short, half or float), with a per-pixel
bitmap; only the Viewer cache is made of tiles. The 3.0 images are not tiled
either; it is the 3.0 cache that is.

The threads are listed in :ref:`maint-threads`. Playback and renders on
disk run on ``OutputSchedulerThread`` subclasses (``DefaultScheduler`` for
writers, ``ViewerDisplayScheduler`` for the Viewer), which start
``RenderThreadTask`` threads that each pick a frame and render it whole
(`RenderThreadTask::run <r-renderthreadtask_>`_):
``DefaultRenderFrameRunnable`` calls ``renderRoI`` on the writer
(`OutputSchedulerThread.cpp <r-defaultrunnable_>`_);
``ViewerRenderFrameRunnable`` calls ``ViewerInstance::renderViewer()``,
whose ``renderViewer_internal()`` installs a
``ViewerParallelRenderArgsSetter``, runs the request pass and calls
``renderRoI`` on the Viewer's input, then converts the result into a
``FrameEntry`` texture (`ViewerInstance.cpp <r-renderviewer_>`_). The
current frame goes through ``ViewerCurrentFrameRequestScheduler``, which
coalesces requests. Parallelism comes from frames rendered at the same time
during playback, from the rectangles of ``eRenderSafetyFullySafeFrame``
effects (``QtConcurrent::mapped``), and from the OpenFX multi-thread suite.
About ten call sites set up a render this way (writers, the Viewer, the
previews, the tracker and the analysis actions).

GPU rendering is where 2.6 has moved furthest from the split
(:ref:`maint-gpu-contexts`). The contexts are openfx HostSupport's; four GPU
APIs (Metal, CUDA, OpenCL, OpenGL) are chosen per action in a fixed order;
an ``OpenGLFrameLease`` reserves a device for a frame without holding a
context; an OpenGL action takes a context only for its own duration, last in
the lock order; and only the frame's own thread renders on a GPU, so the
rectangles of a split render window and the thread functions render on the
CPU. Images between nodes are always in
RAM, and GPU results are never cached. Several other features have no 3.0
counterpart either: the graph depth guards (:ref:`maint-deep-graphs`), the
renders in frame order for sequential plug-ins (``FrameOrderRender``), the
clamp of transform regions of interest to the source edges, and the
alpha-to-color conversion fixed at the start of a render.

What maps to what
-----------------

With both engines described, the mapping can be read concept by concept.
"Split" means that one 2.6 concept became several in 3.0, "merged" the
reverse, and "changed" that the name stayed but the meaning did not.

.. list-table:: 2.6 concepts and their 3.0 counterparts
   :header-rows: 1
   :widths: 28 30 12 30

   * - 2.6
     - 3.0
     - Kind
     - Notes
   * - ``EffectInstance::renderRoI`` (one recursive call renders the tree)
     - ``requestRender()`` (request pass) and ``launchNodeRender()`` (one
       node)
     - split
     - The recursion stays in the request pass only.
   * - ``RenderRoIArgs``
     - ``TreeRender::CtorArgs`` for the tree, ``FrameViewRequest`` per node
     - split
     - Per-node arguments are scale and plane; frame and view are in the
       clone.
   * - ``ParallelRenderArgsSetter``
     - ``TreeRender::create()`` and ``launchRender()``
     - renamed
     - One object per render instead of a scope per thread.
   * - ``ParallelRenderArgs`` in TLS
     - ``TreeRender``, the clone's ``RenderCloneData``, ``FrameViewRequest``
     - split
     - TLS remains for the OpenFX action arguments only.
   * - ``computeRequestPass()``, ``NodeFrameRequest``, ``FrameViewRequest``
       (a struct)
     - ``requestRender()``, ``FrameViewRequest`` (a class with status,
       dependencies, listeners and images)
     - changed
     - Same origin; in 3.0 it drives the render.
   * - Render clones: a pool used when the main instance is busy
     - Render clones of every node per frame, view and render
       (``createRenderClone()``)
     - changed
     - OpenFX clones share one plug-in instance in 3.0, not in 2.6.
   * - Plug-in lock, node's shared render mutex
     - Plug-in lock, per-clone ``instanceSafeRenderMutex``
     - changed
     - See the OpenFX risks below.
   * - ``AbortableRenderInfo``
     - ``TreeRender::isRenderAborted()``
     - renamed
     -
   * - Node hash from the knobs age
     - ``HashableObject`` hashes per frame and view, from values
     - changed
     - Undo finds the old images again.
   * - ``ActionsCache`` per effect
     - General-purpose ``Cache`` entries (``EffectInstanceActionResults``)
     - moved
     -
   * - Node cache, DiskCache cache, Viewer ``FrameEntry`` cache
     - One persistent tile cache
     - merged
     - The Viewer's output is a cached image like any other.
   * - ``Image`` with its per-pixel bitmap and trimap
     - ``Image`` over ``ImageStorage``, tile states in ``ImageCacheEntry``
     - split
     - Same role, per tile instead of per pixel.
   * - ``RenderThreadTask`` per frame
     - Frames as ``TreeRender`` objects queued by a provider
     - removed
     -
   * - Recursive rendering of the inputs on one thread
     - ``TreeRenderQueueManager``, concurrent independent branches
     - new
     - Several renders share the pool.
   * - ``ViewerCurrentFrameRequestScheduler``
     - ``CurrentFrameRequestScheduler``
     - renamed
     -
   * - ``ViewerDisplayScheduler::processFrame()``
     - ``ProcessFrameThread``
     - new
     - Texture upload off the scheduler thread.
   * - ``ViewerInstance``
     - ``ViewerNode`` (a group) with one ``ViewerInstance`` per input
     - split
     - The display process is a node tree.
   * - Rectangles of fully safe effects (``QtConcurrent::mapped``), OFX
       multi-thread suite
     - ``MultiThread``, ``HostFrameThreadingRenderProcessor``
     - merged
     -
   * - ``GPUContextPool``, ``OpenGLFrameLease``, Metal, CUDA, OpenCL
     - Two ``OSGLContext`` per ``TreeRender``; no buffer APIs
     - 2.6 only
     - 3.0 predates openfx HostSupport's contexts.
   * - ``GraphDepthGuard``, ``FrameOrderRender``, transform-edge clamp
     - None
     - 2.6 only
     -
   * - None
     - Extra results for the colour picker, isolated renders
     - new
     -

The table shows that the 2.6 engine is not a subset of the 3.0 one: each has
features the other lacks. A port is therefore not a copy in either direction
but a merge of designs, which the next section breaks into pieces.

.. _maint-evol-render-engine-port:

Porting the 3.0 engine to 2.x
-----------------------------

Six pieces can be told apart. They are ordered so that each one keeps the
2.6 output and can be tested before the next one starts; the diagram shows
which piece needs which. The effort figures are rough estimates for one
maintainer who knows the 2.6 engine, without the review and test cycles.

.. mermaid::
   :alt: The single render entry point and value-based hashes have no
         prerequisite. The dependency graph in the request pass needs the
         single entry point. The tiled cache in one process needs the
         value-based hashes only to survive undo and restarts; it can come
         without them. The dependency-driven scheduler needs the dependency
         graph and the tiled cache's tile states. Per-render clones per frame
         and view need the scheduler. A persistent cache shared between
         processes would need the hashes and the tiled cache, and is not
         recommended.
   :caption: The pieces of a port and what each needs.

   flowchart LR
       E["1. single render<br/>entry point"]
       G["2. dependency graph<br/>in the request pass"]
       H["3. value-based hashes<br/>per frame and view"]
       T["4. tiled cache<br/>in one process"]
       S["5. dependency-driven<br/>scheduler"]
       C["6. render clones<br/>per frame and view"]
       I["interprocess cache<br/>not recommended"]
       E --> G
       H -.->|"undo, restarts"| T
       G --> S
       T --> S
       S --> C
       H --> I
       T --> I

**1. A single render entry point.** Every 2.6 render that sets up a frame
repeats the same three steps: a ``ParallelRenderArgsSetter``, the request
pass, and ``renderRoI`` on the root, and :ref:`maint-rendering` warns that a
new entry point must "mirror an existing one exactly". A ``TreeRender``-like
object that takes the 3.0 ``CtorArgs`` and does the three steps would
replace about ten call sites with one, and give later pieces a place to
change the engine without touching the callers. It changes no output. This
can come alone, early, on RB-2.6 as an Engine pull request. Effort: one to
two weeks.

**2. A dependency graph in the request pass.** ``computeRequestPass()``
already visits each node once per frame and view and merges the regions of
interest. Recording, for each ``FrameViewRequest``, its dependencies and its
listeners, and computing a topological order of the tasks, turns it into the
3.0 graph without using it yet. Two uses come for free: the listener count
replaces the ``visitsCount`` heuristics for caching and for the GPU choice,
and the graph can be checked in tests (a request pass that misses a frame
needed shows up as a dependency created during the render). This needs piece
1, so that every render has a request pass, which today the tracker and the
analysis actions skip. Effort: two to three weeks.

**3. Value-based hashes per frame and view.** Replacing the knobs age by a
hash of the knob values at the frame and view (curves, expressions,
string animation, the planes and the project settings included) makes the
cache find images again after an undo, and makes keys comparable between
sessions. It touches every knob type and every input that affects an image,
and the cost of hashing must stay below that of the render: 3.0 caches each
hash per frame and view and invalidates it downstream. It needs no other
piece, but it changes which images are cached, so the render regression
suite must run before and after. Effort: three to five weeks.

**4. A tiled cache in one process.** Replacing the node cache's whole-image
entries and per-pixel bitmaps by tiles with a per-tile state, and the Viewer
cache by the same tiles, is the largest gain in memory use: an image is
cached only where it was rendered, and the entries of one node at several
regions of interest share tiles. It can come behind ``renderRoI`` without
the scheduler, because the tile states give the same "being rendered
elsewhere" protocol as the trimap. It needs a decision about the render
windows: rounding them to tiles changes what plug-ins are asked to render,
which the OpenFX specification allows but which changes the results of
plug-ins that are not tile-invariant. Persistence across restarts needs
piece 3; the DiskCache node and the Viewer cache already persist in 2.6, so
it must not lose that. Effort: six to ten weeks, plus two to four for
persistence.

**5. A dependency-driven scheduler.** Running dependency-free tasks on the
pool, with independent branches in parallel and several renders sharing the
threads, is the 3.0 feature that users would feel most on wide graphs. It
needs pieces 2 and 4 and replaces the recursion of ``renderRoI`` and the
``RenderThreadTask`` threads. It is also where the 2.6 rules collide with the
3.0 design. In 2.6 only the frame's thread renders on a GPU and a thread that
holds a context waits for nothing that may wait for a context; in 3.0 any
pool thread renders any node, with the context of the render. The lock order
of :ref:`maint-lock-order`, the frame-order renders and the GIL hand-offs
(:ref:`maint-gil`) all have to be restated for tasks. This belongs on RB-2.7
or later. Effort: eight to twelve weeks, and as much again to stabilize.

**6. Render clones per frame and view.** Copying every node for each frame,
view and render, with knob value caches, removes the thread-local
``ParallelRenderArgs``. It is the deepest change: it touches the knob model,
every built-in effect that keeps state during a render, the OpenFX parameter
suite and the Python expressions, and its cost grows with the number of
knobs times the number of frames in flight. It only pays off with piece 5,
where many tasks of different frames run at once. This is a later branch's
work, if any. Effort: three months or more.

Pieces 1 and 2 could go to RB-2.6, since they change no output and no
interface; pieces 3 and 4 change caching behaviour and belong on RB-2.7;
pieces 5 and 6 belong to a later major version. The interprocess cache is
left out: 3.0 itself turned it off, its crash recovery depends on named
semaphores and on timeouts, and a render farm of several processes on one
machine gains little that a per-process cache with a shared disk cache does
not give.

The risks, by area
~~~~~~~~~~~~~~~~~~

**OpenFX host semantics.** The specification says that with
``kOfxImageEffectRenderInstanceSafe`` "any instance can have a single
'render' call at any one time" (``ofxImageEffect.h``, OFX 1.5.1 and
upstream ``main``). In 3.0 the instance-safe mutex is in each clone's
``RenderCloneData`` (`EffectInstancePrivate.h <m-clonedata_>`_), and all the
clones of an OpenFX node share one plug-in instance, so, as written, two
renders at different frames can enter the same instance's render action at
once; a comment in `EffectInstanceRenderRoI.cpp <m-safety_>`_ even says the
lock "should be shared between all clones". A port must keep 2.6's node-wide
mutex. The rounding of render windows to tiles is allowed ("a host can ask
an effect to render an arbitrary window of pixels", in the Rendering chapter
of the specification), but it changes what plug-ins compute. Sequential
plug-ins (``kOfxImageEffectInstancePropSequentialRender``) need the
frame-order renders of 2.6, which 3.0 lacks. Plug-ins flagged
single-instance must not get a second instance, which 2.6 handles and 3.0's
shared instance also avoids. The 3.0 distortion concatenation relies on
``kOfxImageEffectPropCanDistort`` and an inverse-distortion action, which are
not in the specification and were removed from Natron's openfx; a port keeps
2.6's transform matrices and edge clamp.

**Python API.** The public API does not expose the engine: ``app.render()``,
``app.waitForRenders()``, the render callbacks and the parameter API stay as
they are. The risk is in expressions. 2.6 evaluates Python expressions on
the render threads under the GIL, at the time asked; with per-frame clones
and value caches (piece 6) an expression is evaluated at most once per
render, frame and view, so expressions with side effects or that read live
state see fewer calls. Pieces 1 to 5 leave this unchanged. The ExprTk
expressions of :ref:`maint-evol-exprtk` would ease this risk: they are
evaluated without the GIL, and their dependencies are known exactly.

**Project compatibility.** The engine writes nothing into project files.
What it does store is the cache on disk, which a new layout invalidates
(bump ``NATRON_CACHE_VERSION``), and the cache preferences, whose meaning
would change if the three caches become one; the old preference values must
map onto the new sizes. Value-based hashes do not change projects, but they
do change which old cached images are found.

**Qt 5 and Qt 6.** The 3.0 code uses ``QThreadPool::releaseThread()`` and
``reserveThread()``, which exist in Qt 5.15 and Qt 6, and keeps the runnables
alive itself because of a Qt bug that leaks them; a port has to reconcile
both with 2.6's thread pool, which uses ``AbortableThread`` when Qt is built
with ``QT_CUSTOM_THREADPOOL``. Recursive ``QMutex`` becomes
``QRecursiveMutex`` in Qt 6, as elsewhere in 2.6. The tile cache would add
``boost::interprocess``, which 2.6 does not use today. It is header-only,
but its shared memory and named semaphores are native on Linux and macOS and
emulated with files on Windows, which is one more reason not to port the
interprocess mode. RB-2.6
must stay fully Qt 5, so any piece that needs a Qt 6-only facility goes to
RB-2.7.

.. _maint-evol-render-engine-rules:

What new 2.x features should do now
-----------------------------------

A port is years away, if it happens, but some habits make it cheaper and cost
little today. They follow from the pieces above, in the same order.

- **Use the existing render entry points.** A new feature that renders an
  image goes through an existing setter and the request pass, copied from a
  similar caller, so that piece 1 has no new caller to catch up with.
- **Put per-frame data in the request pass.** Anything that ``renderRoI``
  needs per node and per frame (a region, a transform, a frame list) is
  computed in ``computeRequestPass()`` and stored in its
  ``FrameViewRequest``, not recomputed in the render. That is the structure
  piece 2 extends.
- **Keep actions pure.** An action's result depends only on its arguments
  (frame, view, scale) and on the knob values at that frame: no member of the
  effect written during a render, no live node state read. 3.0 needs this for
  its clones, and 2.6 already needs it for the request pass and the cache.
- **Do not assume the main instance renders.** Render state is never kept on
  the ``EffectInstance`` itself, and nothing depends on which instance, the
  main one or a clone, runs an action.
- **Make every input of an image part of the hash.** A new setting that
  changes pixels goes into ``Node::computeHashInternal`` (as the project's
  alpha-to-color setting did), so that a value-based hash (piece 3) only has
  to change the way each part is hashed, not find them.
- **Access pixels through the Image API.** Code reads and writes images with
  the ``Image`` accessors and the bitmap functions, not by assuming one
  contiguous buffer over the image's bounds, so that tiled storage
  (piece 4) changes one class.
- **State the thread a GPU action runs on.** GPU code keeps to the 2.6 rule
  that the frame's thread renders on the GPU, and says so where it relies on
  it; piece 5 will have to restate that rule, and it can only restate what is
  written down.
- **Keep traversals iterative.** Every graph walk follows
  :ref:`maint-deep-graphs`; a task scheduler needs the same walks without
  recursion.
- **Test the engine, not only the images.** Unit tests of cache hits and
  misses, of aborts, and of two threads that render the same image are what
  will tell a later port that it kept the 2.6 behaviour.

Decisions for the maintainer
----------------------------

The port is a series of choices rather than one, and four of them are the
maintainer's. First, whether pieces 1 and 2, which change no output, go to
RB-2.6 now or wait for RB-2.7 with the rest. Second, for piece 4, whether
render windows may be rounded to the tile grid, which the OpenFX
specification allows but which changes the output of plug-ins that are not
tile-invariant, or whether the tiled cache must keep today's render
windows. Third, whether the interprocess cache is left out for good, as
recommended. Fourth, whether the rules of the previous section become
Project Guidelines for new engine code, or stay advice in this document.

.. Code references (3.0 at c53d0febc0, RB-2.6 at 4ff1d0c1fc)

.. _m-treerender-h:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/TreeRender.h#L152
.. _m-fetchgl:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/TreeRender.cpp#L359
.. _m-createexec:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/TreeRender.cpp#L793
.. _m-taskfinished:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/TreeRender.cpp#L684
.. _m-getimageplane:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstance.cpp#L750
.. _m-createcopy:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstance.cpp#L150
.. _m-appendhash:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstance.cpp#L205
.. _m-createclone:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/Knob.cpp#L5271
.. _m-valuescache:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/Knob.h#L2179
.. _m-requestrender:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstanceRenderRoI.cpp#L1048
.. _m-requestinternal:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstanceRenderRoI.cpp#L1149
.. _m-launchinternal:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstanceRenderRoI.cpp#L1618
.. _m-safety:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstanceRenderRoI.cpp#L786
.. _m-clonedata:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstancePrivate.h#L274
.. _m-resolvebackend:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstancePrivate.cpp#L139
.. _m-shouldcache:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstancePrivate.cpp#L209
.. _m-ofxclone:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/OfxEffectInstance.cpp#L180
.. _m-resolveknob:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/OfxParamInstance.cpp#L683
.. _m-tlsdata:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/EffectInstanceTLSData.h#L121
.. _m-fvr-h:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/FrameViewRequest.h#L179
.. _m-qm-h:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/TreeRenderQueueManager.h#L49
.. _m-launchmore:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/TreeRenderQueueManager.cpp#L658
.. _m-multithread:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/MultiThread.h#L65
.. _m-ost-h:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/OutputSchedulerThread.h#L211
.. _m-viewernode:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/ViewerNode.h#L108
.. _m-viewerargs:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/ViewerDisplayScheduler.cpp#L276
.. _m-cachecreate:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/AppManager.cpp#L982
.. _m-tilesize:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/Cache.h#L56
.. _m-filesize:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/Cache.cpp#L122
.. _m-robust:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/Cache.cpp#L155
.. _m-robustdef:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/Cache.cpp#L105
.. _m-busy:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/Cache.cpp#L3126
.. _m-ice-h:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/ImageCacheEntry.h#L44
.. _m-storage:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/ImageStorage.h#L70
.. _m-hashable:
   https://github.com/NatronGitHub/Natron/blob/
   c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/
   Engine/HashableObject.h#L47
.. _c-robust-on:
   https://github.com/NatronGitHub/Natron/commit/
   1143d961957460ceacf5a594a7f6c7906530f522
.. _c-robust-off:
   https://github.com/NatronGitHub/Natron/commit/
   2700e16438cb2bc3c1810d6f742b44eade659d76
.. _r-renderroi:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/EffectInstanceRenderRoI.cpp#L655
.. _r-treerecurse:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/ParallelRenderArgs.cpp#L57
.. _r-requestpass:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/ParallelRenderArgs.cpp#L581
.. _r-pra:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/ParallelRenderArgs.h#L92
.. _r-fvr:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/ParallelRenderArgs.h#L281
.. _r-getrenderinstance:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/EffectInstance.cpp#L4242
.. _r-ofxclone:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/OfxEffectInstance.cpp#L1102
.. _r-nodehash:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/Node.cpp#L985
.. _r-bitmap:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/Image.h#L68
.. _r-renderthreadtask:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/OutputSchedulerThread.cpp#L1966
.. _r-defaultrunnable:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/OutputSchedulerThread.cpp#L2064
.. _r-renderviewer:
   https://github.com/NatronGitHub/Natron/blob/
   4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/
   Engine/ViewerInstance.cpp#L1286
