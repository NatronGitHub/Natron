.. _maint-planned-features:

Planned Features
================

This chapter describes designs that are proposed but not implemented yet, for
the maintainer to decide on. Each section gives the context (what the code
does today and what goes wrong), the proposals with their trade-offs, and the
questions still open. Once a design is chosen and implemented, its description
moves to the chapter of its subsystem. The features of the unreleased Natron
3.0 that could be rebuilt on 2.x are studied separately, in
:ref:`maint-evolutions`. Larger designs have a page of their own:

.. toctree::
    :maxdepth: 1

    planned-features/roto-suite

The GPU renders of the bundled plug-ins (openfx-misc), and the host changes
they call for, such as keeping images on the GPU between consecutive GPU
nodes, have a chapter of their own, which also covers HIP and oneAPI, a later
option that would need an OFX extension:
:ref:`maint-gpu-plugins` says which plug-ins render on the GPU, what is left,
the gains, and the questions still open.

.. _maint-planned-cache-eviction:

Node cache eviction
-------------------

When the node cache is full, or the system is short of memory, Natron must
choose which images to drop. Today it drops the least recently used ones
(LRU). This section proposes an order that knows which images the Viewer
needs. The cache itself is described in :ref:`maint-cache`.

What the caches hold
~~~~~~~~~~~~~~~~~~~~

Natron has three caches:

- the **node cache**, in RAM, up to *Maximum amount of RAM memory used for
  caching* (50 % of the RAM by default). It holds the images rendered by the
  nodes, but only for some nodes (``Node::shouldCacheOutput()``): a node with
  several outputs, a direct input of a Viewer, a node whose output doesn't
  change with time, a node whose single output has its settings panel open,
  and a few other cases;
- the **DiskCache node's cache**, on disk (10 GB by default), for the
  ``DiskCache`` node only;
- the **Viewer cache**, on disk (5 GB by default), which holds the textures
  that the Viewer displayed, already converted for display, per frame,
  mipmap level of the zoom (1, 1/2, 1/4…), displayed region, display
  settings and input. It serves a replay or a scrub at the same zoom level
  and display settings; another mipmap level, or a pan that shows another
  region, misses it.

An image in the node cache is identified by its node (the node hash), its
frame (only when the node's output changes with time), its view and a few
flags. Its mipmap level (the render scale: 1, 1/2, 1/4…) is not part of
that identity: the levels of one (node, frame, view) are kept together, and
are evicted in the order of the most recent use of any of them.

.. mermaid::
   :alt: The node cache, in RAM, holds the images of the cached nodes: per
         node, frame and view, one LRU slot with the images at one or more
         mipmap levels. The DiskCache node's cache holds that node's images
         on disk. The Viewer cache holds display textures on disk, per frame,
         mipmap level, displayed region, display settings and input. A render
         first looks in the Viewer cache, then asks the Viewer's input, whose
         render looks in the node cache.
   :caption: The three caches, and what a Viewer render reads.

   flowchart LR
       V["Viewer render"] --> VC["Viewer cache (disk)<br/>display textures per frame,<br/>mipmap level, region,<br/>settings, input"]
       V -- "texture missing" --> IN["Viewer's input node"]
       IN --> NC["node cache (RAM)<br/>one LRU slot per node, frame, view<br/>holding 1 or more mipmap levels"]
       IN -. "upstream nodes, recursively" .-> NC
       DC["DiskCache node"] --> DCC["DiskCache cache (disk)"]

A render at a scale below 1 (the Viewer zoomed out, or proxy mode) reuses a
finer image of the same frame if one is cached, in RAM or in the DiskCache
node's cache, by downscaling it; a coarser image that lacks pixels is
completed from a finer one. So after a playback at 100 %, a zoom-out needs
only the image of the Viewer's input: the images of the nodes above it are
not read at all.

How eviction works today
~~~~~~~~~~~~~~~~~~~~~~~~

Two things evict node cache images, both in LRU order, and both skip the
images that a render is using:

- **the size limit:** before a new image goes into the cache, the least
  recently used images are evicted while the cache is above 90 % of its
  maximum;
- **memory pressure:** when the system reports that memory is short, or the
  free RAM falls below *System RAM to keep free* (10 % by default; the only
  trigger on BSD and on Linux without pressure stall information), the cache
  is trimmed to 75 % of its size (25 % when the pressure is critical) and
  capped there until the pressure ends (see :ref:`maint-cache`).

Independently, when a node changes, the cache cleaner thread removes its
images that have the old hash, since they can never be requested again.

.. mermaid::
   :alt: A new cache entry runs the size check: while the cache is above 90
         percent of its maximum, or of the cap set by a trim, the least
         recently used image that no render holds is evicted. A memory
         pressure warning trims the cache to 75 percent, a critical one to
         25 percent, in the same LRU order, and caps it until the pressure
         ends. A node change makes the cleaner thread remove the node's
         images with the old hash.
   :caption: Eviction today: one LRU order for every trigger.

   flowchart TD
       NEW["new image to cache"] --> FULL{"cache above 90 %<br/>of its maximum or cap?"}
       FULL -- yes --> LRU["evict the least recently used image<br/>that no render holds"]
       LRU --> FULL
       FULL -- no --> STORE["store the new image"]
       PRESS["memory pressure:<br/>warning or critical"] --> TLRU["evict the least recently used image<br/>that no render holds"]
       TLRU --> TDONE{"at 75 % or 25 %<br/>of the size?"}
       TDONE -- no --> TLRU
       TDONE -- yes --> CAP["cap the cache there"]
       EDIT["node changed"] --> CLEAN["cleaner thread removes<br/>the node's old images"]

Why LRU misbehaves
~~~~~~~~~~~~~~~~~~

A playback renders every cached image of frame *t* before frame *t+1*, so
LRU keeps the last frames whole, every node included, and nothing of the
earlier frames. That is the wrong way round for two reasons:

- **Most upstream images are worth nothing while the image below them is
  cached.** A zoom-out, a pan or a channel change re-renders the Viewer from
  its input's image alone. The images above it are needed only after the
  Viewer's input is evicted or changed.
- **An image's value depends on the rest of the cache.** Evicting an image
  makes the images below it dearer to rebuild, and makes the images above it
  useful again. LRU sees none of this.

What users see:

- **Zoom-out, or scrub back at another zoom level or display setting, after
  a long playback** re-renders the whole graph for the first frames, although
  the Viewer needed one image per frame.
- **Switching the Viewer to another input and back** keeps or loses the
  previous input's images by chance, depending on what was rendered since.
- **A node with several outputs can be rendered several times in one
  frame.** Between two of its consumers, only the cache holds its image, so a
  trim during the frame can evict it, and the next consumer renders it again.
  Before the trims replaced the free-RAM loop, which evicted before every new
  entry until 20 % of the RAM was free, this happened all the time: in a
  50-frame test project, a Read node with several consumers rendered 698
  times, and a zoom-out after playback took 140 s and rendered all 72 nodes,
  against 3.4 s and the Viewer alone with no eviction. Today it happens only
  when a trim reaches the frame being rendered.

Proposals
~~~~~~~~~

**1. Classes by relation to the Viewers (recommended).** Images are evicted
by class, the lowest class first, and in LRU order within a class:

0. the images of nodes that are upstream of no displayed or recently viewed
   input;
1. the images of nodes upstream of a displayed or recently viewed input
   (but not those inputs);
2. the Viewer inputs viewed recently, the least recently viewed first;
3. the inputs that the Viewers display now: input A, and input B only when a
   wipe or compare mode is on.

"Recently viewed" is the last *K* nodes displayed in each Viewer (*K* = 10, as
many as a Viewer has inputs, the keys 1 to 0), whatever the time since.
Class 2 may hold at most half of the cache; beyond that its oldest-viewed
inputs count as class 1. The same order serves the size limit and the
memory-pressure trims. With several Viewers, an image takes the highest class
that any Viewer gives it.

.. mermaid::
   :alt: With the proposed order, an eviction takes the least recently used
         image of class 0, images that no displayed or recently viewed input
         needs; when class 0 is empty, class 1, the images upstream of those
         inputs; then class
         2, the recently viewed inputs, least recently viewed first; and
         class 3, the displayed inputs, last. Images held by a render are
         never evicted.
   :caption: Proposed: the same triggers, an order by class; each class
             evicts its least recently used image first.

   flowchart LR
       NEED["an image must go<br/>(size limit or trim)"] --> C0["class 0<br/>needed by no displayed<br/>or recently viewed input"]
       C0 -- "empty" --> C1["class 1<br/>upstream of a displayed<br/>or recently viewed input"]
       C1 -- "empty" --> C2["class 2<br/>recently viewed inputs,<br/>least recently viewed first"]
       C2 -- "empty" --> C3["class 3<br/>displayed inputs"]

How it would work:

- **No graph walks under the cache lock.** On the main thread, whenever the
  graph, a Viewer's A or B input, its compositing mode or its activation
  changes, one pass upstream from the displayed and recently viewed inputs
  gives each node's class, published as an immutable table with a version
  number. Today these changes reach the Engine through different paths: the
  keys 1 to 0 through the node's input change, the A/B menus and the Python
  setters through ``InspectorNode::setInputA/B`` directly; all of them must
  refresh the table.
- **Lazy re-filing.** Each class has its own LRU list, and each image records
  its class and the table version. An image whose version is old is moved to
  its new class when it is next used, or when it reaches the head of a list
  during an eviction. A Viewer switch moves nothing at once, and each
  eviction stays O(1) on average.
- **Groups, PyPlugs and RotoPaint.** The images belong to the nodes inside a
  group, and the pass enters and leaves groups through the node inputs by
  itself. A RotoPaint's inner nodes (a few per stroke) and its stroke masks
  are not its inputs: the pass adds them, with the class of the RotoPaint's
  input. A node missing from the table counts as class 1, never 0.

Trade-offs: it fixes the zoom-out, the scrub back and the switch back without
measuring anything, and costs one graph pass per Viewer change. It ignores
how expensive each image is to rebuild. Painting with a RotoPaint's panel
open caches every stroke's images, which all land in class 1 and can flush
it; the Viewer inputs stay protected.

**2. Two classes (the fallback).** The displayed inputs last, everything else
in LRU order. Simpler, and it already fixes the zoom-out and the scrub back.
Switching back to a previous input is left to LRU, as today.

**3. Keep a branch point's image for the whole frame.** Independently of the
order: the frame's render request (``FrameViewRequest``, one per node, frame
and view) keeps a reference to the image of a node with several consumers
until the frame is rendered or aborted. No eviction can take an image that is
referenced, so the node renders once per frame, even under a deep trim. The
cost is the branch-point images of the frames being rendered, which is small
next to the cache. Releasing it when the last consumer has read it would free
it sooner, but would have to match the real reads through disabled nodes,
identities and other-frame reads.

**4. Cost-aware eviction (later).** Keep the images that are expensive to
rebuild, for example with GreedyDual-Size (each image's priority is its
rebuild cost per byte, aged by the evictions) or with a sampled score in the
style of `Dynamic Tensor Rematerialization
<https://arxiv.org/abs/2006.09616>`_ (score a few of the oldest images by
rebuild cost, need and age, and evict the lowest). The difficulty is the
rebuild cost itself: a node's own render time is a lower bound (true when its
inputs are cached), and the time from scratch, all its upstream included, is
an upper bound; the real cost changes with every eviction. These rules
depend on tuning that can't be checked on one project, so the proposal is to
measure first:

- record each node's own render time per pixel (stored, not used);
- record a trace of the render requests (``NATRON_CACHE_TRACE``, off by
  default);
- replay the traces in a simulator, with the classes above, the cost-aware
  rules, and the best possible order as a bound, on a few real projects and
  budgets;
- adopt a cost-aware rule only if it saves a clear share of the re-render
  time (about 20 %) over the classes.

**Considered and not proposed:**

- the number of nodes between an image and a Viewer input: after an edit
  upstream, the only valid images are the farthest ones, which it evicts
  first; groups and long RotoPaints count as far for no reason;
- the render cost of the nodes below an image: it measures the work that the
  image doesn't save;
- a class for the nodes whose panel is open: LRU already keeps the image that
  the next edit needs, and panels stay open long after editing;
- the distance from the playhead within the displayed inputs: no better than
  LRU for scrubbing, and wrong for looped playback (the Viewer cache serves
  replays anyway).

Decided so far
~~~~~~~~~~~~~~

- The memory-pressure trigger came first, with LRU kept (done).
- The size limit and the memory-pressure trims use the same order.
- A render below scale 1 reuses a finer cached image of the same frame, and
  no extra copies are kept for the Viewer (done).
- The order protects the displayed and recently viewed Viewer inputs first
  (by class, not by node count).

Open questions
~~~~~~~~~~~~~~

1. Four classes (proposal 1) or two (proposal 2)?
2. *K* = 10 recently viewed inputs per Viewer, and at most half of the cache
   for them: are these defaults right, fixed, with no setting in the
   Preferences?
3. Only the displayed inputs count as displayed (A, and B only in wipe or
   compare modes): agreed?
4. A RotoPaint's inner nodes take the class of the RotoPaint: agreed, or
   should they count as nodes of their own?
5. The branch-point images are kept until the end of the frame rather than
   until their last consumer: agreed?
6. Cost-aware eviction waits for the measurements, the trace and the
   simulator (about a week of work): agreed, and in which release?
