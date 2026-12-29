.. _maint-cache:

The Cache
=========

The cache is what makes real-time playback possible: once a frame (or an
intermediate result) is computed, it is kept so the next request is instant.
This chapter explains where images are cached, how they are found again, and
how the cache stays within its size limits. The render side (when
``renderRoI`` looks up and fills the cache) is in :ref:`maint-rendering`.

.. mermaid::
   :alt: renderRoI looks up the cache: first the RAM part, then the disk part,
         whose entries are mapped again and moved back to RAM. On a hit, the
         entry with the right mip-map level is picked, or one of a higher
         resolution is downscaled. On a miss, the output image is allocated:
         outside the cache if shouldCacheOutput says no, otherwise with
         getOrCreate, which evicts least-recently-used entries while the
         cache is more than 90 percent full (of its size, or of the smaller
         size it was trimmed to under memory pressure). When a node
         hash changes, the CacheCleanerThread removes the node entries that
         have another hash.
   :caption: Looking up and filling an image cache (Cache.h,
             EffectInstance.cpp).

   flowchart TD
       A["renderRoI: getImageFromCacheAndConvertIfNeeded()"] --> L["Cache::get(key)"]
       L --> D["entries with this hash<br/>in _memoryCache"] --> E{"entries with this hash<br/>in _diskCache?"}
       E -- yes --> F["map their files again,<br/>move them back to RAM"] --> Q
       E -- no --> Q{"any entry?"}
       Q -- yes --> H["pick the mip-map level,<br/>downscale or convert if needed"]
       Q -- no --> M["miss: allocate the output image"]
       M --> B{"shouldCacheOutput()?"}
       B -- no --> X["new Image, outside the cache"]
       B -- yes --> C["Cache::getOrCreate(key, params)<br/>→ createInternal()"]
       C --> G2{"cache more than 90% full?<br/>(of the pressure cap, if trimmed)"}
       G2 -- yes --> G3["evict the LRU entry: to the disk part,<br/>or delete it on the DeleterThread"] --> G2
       G2 -- no --> G4["new entry in _memoryCache"]
       N["node hash changed"] -.-> CL["CacheCleanerThread removes the node's<br/>entries that have another hash"]

The three caches
----------------

``AppManager`` owns three caches (``Engine/AppManagerPrivate.h``), created
in ``AppManager::loadInternalAfterInitGui()`` with sizes taken from the
preferences:

.. list-table::
   :header-rows: 1
   :widths: 18 22 60

   * - Member
     - Type and name
     - Contents
   * - ``_nodeCache``
     - ``Cache<Image>``, ``"NodeCache"``
     - The images rendered by the nodes. RAM only: its size is the
       *Maximum amount of RAM memory used for caching* preference (a
       percentage of the total RAM).
   * - ``_diskCache``
     - ``Cache<Image>``, ``"DiskCache"``
     - The images of the ``DiskCache`` node, on disk (memory-mapped files),
       up to *Maximum DiskCache node disk usage*.
   * - ``_viewerCache``
     - ``Cache<FrameEntry>``, ``"ViewerCache"``
     - The textures shown by the Viewer (8-bit or 32-bit float, already
       converted for display), on disk, up to *Maximum playback disk cache
       size*. This cache is *tiled*: its entries are tiles in a few large
       files (``TileCacheFile``, 2 GB each, ``NATRON_TILE_CACHE_FILE_SIZE_BYTES``
       in ``Cache.h``).

The preferences are documented in :doc:`../_prefs` ("Caching"), and the
setting objects are in ``Engine/Settings.cpp`` (``_maxRAMPercent``,
``_maxDiskCacheNodeGB``, ``_maxViewerDiskCacheGB``, ``_diskCachePath``).

The two disk caches survive a restart: ``AppManagerPrivate::saveCaches()``
writes their table of contents when Natron quits (the Viewer cache only in GUI
mode), and ``restoreCaches()`` reads it at startup. When
``NATRON_CACHE_VERSION`` (``Global/GlobalDefines.h``) differs from the version
stored in the settings, or when Natron is started with ``--clear-cache``, the
disk caches are wiped instead. Bump ``NATRON_CACHE_VERSION``
whenever you change the layout of a cache entry on disk, and also when the
contents cached by earlier builds could be wrong (e.g. viewer tiles that
held stale pixels outside the image: version 6).

The ``Cache`` template
----------------------

``Cache<EntryType>`` (``Engine/Cache.h``) is a thread-safe least-recently-used
cache with two parts: ``_memoryCache`` (entries in RAM) and ``_diskCache``
(entries backed by a memory-mapped file, ``MemoryFile``, whose RAM has been
released). Both are LRU hash tables (``LRUHashTable.h``) from a 64-bit hash
to a *list* of entries: several entries can share a hash and differ by their
parameters.

``get(key, &entries)``
    Returns the entries of the key in both parts. Those found on disk are
    mapped into memory again and moved back to the RAM part (which may push
    other entries out of RAM), except in the tiled viewer cache, whose entries
    stay in its disk part.

``getOrCreate(key, params, locker, &entry)``
    Returns the entry whose parameters match, or creates one. Before creating
    it, the cache makes room (``createInternal``): it evicts entries while
    the cache is more than 90% full
    (``NATRON_CACHE_LIMIT_PERCENT``) of its maximum size, or of the cap that a
    memory pressure trim set (see below), the least recently used first. An entry
    evicted from RAM that has a backing file goes to the disk part; others are
    deleted. The deletion itself happens on a background ``DeleterThread``,
    because freeing large buffers is slow.

An entry that is still used somewhere (another ``shared_ptr`` holds it) cannot
be evicted, so the cache can temporarily exceed its limit while a render holds
many images.

Keys, hashes and parameters
---------------------------

An image entry has a key (``ImageKey``, ``Engine/ImageKey.cpp``), which
gives the hash, and parameters (``ImageParams``), which are compared only
among the entries with the same hash.

The key hash (``ImageKey::fillHash``) combines:

- the **node hash** (see below);
- the time, but only if the node's output varies with time or is animated
  (otherwise one image serves all frames);
- the view, the pixel aspect ratio, the draft-mode flag, and whether the image
  was rendered at full scale from downscaled inputs.

The parameters (``ImageParams``) hold the region of definition, the
components, the bit depth, the mip-map level, the premultiplication state and
the fielding. ``EffectInstance::getImageFromCacheAndConvertIfNeeded`` takes the
entries with the right hash and picks one with the right mip-map level, or
downscales one of a higher resolution, and converts components and bit depth
if needed. The region of interest is not part of the key: an image covers its
region of definition, and its **bitmap** records which pixels have been
rendered (see the worked example in :ref:`maint-rendering`).

The node hash (``Node::computeHashInternal`` in ``Engine/Node.cpp``) is
computed from the node's :term:`knobs age`, the hashes of its inputs, its script
name, the project creation time and cache ID tag (see below), and the
project's conversion of alpha-only images to color
(``Project::getAlphaToColor()``, the "Natron 2.5 Alpha to Color" project
setting): two loads of the same project that differ only in that
setting have the same saved knobs ages. The knobs age is a counter, not a hash of
the knob values: every significant change of a knob increments it
(``Node::incrementKnobsAge``), so the node hash changes and every downstream
hash changes with it. This is how invalidation stays correct without explicit
dirty-tracking. A consequence: undoing a change does not bring back the old
hash, so the old image is not reused.

``Node::computeHash`` propagates a change downstream depth-first, in a fixed
order (``Node::computeHashDownstream``, iterative): each node's
outputs in turn, then the nodes of its RotoPaint tree. A node is visited once,
when the first path reaches it, and it stops the propagation if its hash
didn't change. When two paths from the changed node meet at a node (a merge
of two branches), that node's hash is computed with the old hash of the
other branch, which is visited later, and the merge node is not recomputed
when the second path reaches it. Any other order would give other hashes, so
it must be kept.

A change of the inputs of a node computes the hashes through
``Node::computeHashAfterInputChange``. While a node tree is created (a paste,
a clone, a PyPlug) the hashes wait until the tree is complete, and a project
load computes them from the saved knobs ages: see :ref:`maint-lifecycle-tree`
and :ref:`maint-lifecycle-load`.

The knobs age is saved in the project file, together with a per-node cache
ID, so that the disk caches still match after the project is reopened. The
cache ID identifies the owner of the node's cache entries: it is the node's
fully qualified name when it was created, after a prefix made from the
project's creation time and cache ID tag (``Project::getCacheIDPrefix``), so
that two projects whose nodes have the same names, opened one after the other,
don't remove each other's entries from the disk caches. Both are saved in the
project file, a *.ntp* file or a Python project
(``App.setProjectCreationTime()``). The projects that a process creates get
increasing creation times, in ms, also within one tick of the clock (about
15.6 ms on Windows),
and the tag is a random number that each process draws once, so that two
processes creating a project in the same ms give them different prefixes: the
disk caches keep the entries of a process for the next one, which may open the
project of the other process. No two live nodes of a process have
the same cache ID (``AppManager::reserveCacheID``). A saved cache ID without
the project's prefix (saved by Natron 2.5, or copied from another project) is
replaced when the node is loaded. Two loads of one project file, and two
copies of it (saved with *Save As*, or copied in a file manager), share
their cache IDs, as they share their image hashes: editing one can remove the
entries that the other saved in the disk caches, which then renders them
again. After a load, the first change replaces the age with a random 64-bit
value (``advanceKnobsAge``), so that two sessions that edit the same saved
project don't produce the same hashes for different images.

Removing stale entries
----------------------

When a node's hash changes, its old images can never be requested again.
``Node::computeHash`` then calls
``AppManager::removeAllImagesFromCacheWithMatchingIDAndDifferentKey``, which
queues a request on the cache's ``CacheCleanerThread`` (``Cache.h``): the
cleaner thread removes, in the background, the entries of that node (same
cache ID) whose hash differs from the new one. A node's hash often changes
several times in a row (an input is connected, then a parameter is set), and
the node may render with its latest hash before the cleaner thread gets to
the earlier requests. A request therefore keeps the entries of the latest
hash queued for the node, not those of the hash it was queued with, which
would remove the images just rendered. A node has at most one of these
requests waiting in each cache's queue.

The hash of an entry doesn't include its owner, so a node can find the
entries of another node with the same hash: an identical node (same plug-in,
parameters, inputs and script name), for example one created after a node was
destroyed. An entry that a node gets from the cache (``get`` or
``getOrCreate``) becomes that node's (``Cache::giveToHolderOfKey``), with the
cache lock held, as when the cleaner thread removes entries: the removal of
the destroyed node's entries, still queued, then keeps the entries that the
new node uses, and the removal of its own entries no longer misses them. An
entry has one owner, the last node that got it: two live identical nodes (the
same project file opened in two windows) hand their entries back and forth,
and an edit of one removes entries that the other then renders again.

Memory pressure
---------------

The only fixed limit of the node cache is its maximum size (the *Maximum
amount of RAM memory used for caching* preference). Below it, the cache
shrinks only when the operating system says that memory is short:
``MemoryPressureMonitor`` (``Engine/MemoryPressure.h``), owned by
``AppManager`` and started with the caches, reads a
``MemoryPressureSource`` once a second on its own thread:

- macOS: a ``DISPATCH_SOURCE_TYPE_MEMORYPRESSURE`` dispatch source, the
  notifications that ``memory_pressure`` reports (normal, warning, critical),
  starting from ``kern.memorystatus_vm_pressure_level`` (the same values);
- Linux: pressure stall information (PSI). Two triggers on
  ``/proc/pressure/memory`` (``some 150000 2000000`` for a warning, ``full
  150000 2000000`` for critical: a stall of 150 ms in 2 s); each level lasts
  two windows after the last event of its trigger (``psiTriggerLevel()``,
  ``kPSITriggerHold``), since the trigger fires every window or a little
  later during a stall and the monitor sees it at its next poll. A
  process without ``CAP_SYS_RESOURCE`` can create triggers only since Linux
  6.5, with a window that is a multiple of 2 s. Where it can't, the 10 s
  averages of the same file (7.5 % or more of stalls). PSI is off by default
  in the RHEL and Rocky Linux kernels (``psi=1`` turns it on): there, the
  file doesn't exist and the free-RAM rule applies alone;
- Windows: the low memory notification (``CreateMemoryResourceNotification``);
- elsewhere (BSD, Linux without PSI), or when the environment variable
  ``NATRON_MEMORY_PRESSURE_SOURCE`` is ``freeram`` (the render soak test sets
  it to stress the evictions): the free-RAM rule alone.

The free-RAM rule (``FreeRAMPressureSource``) compares the free RAM with the
*System RAM to keep free* preference: a warning at or below it, *steady* (no
trim, and the cache doesn't grow back) up to 5 % of the RAM above it, normal
above. On macOS, the free RAM is the memory that the kernel counts as
available (``machAvailablePages()`` in ``Engine/MemoryInfo.h``), the free
percentage of ``memory_pressure``.

The systems keep signalling pressure long after it started (macOS stays at
the warning level for hours, with much of the memory available; PSI events
come every window while the stalls last), and trimming at each of them would
empty the cache. So the signals go through ``NotifiedPressure``: each rise of
the signalled level to a warning or critical trims once, and the free-RAM
rule decides the rest of the time. On macOS, a notification of the normal
level is normal (the cache may grow up to its maximum). The level read when
Natron starts only sets the starting point, and a fall from critical to
warning doesn't trim.

On a warning, ``AppManager::trimNodeCache()`` trims the in-memory portion
to 75 % of its size (25 % when critical) with ``Cache::trimInMemoryPortion()``,
and caps it there: new entries evict older ones instead of growing the cache,
until the level is normal again (``Cache::allowGrowth()``). A trim of an
empty cache sets no cap; when entries in use stop a trim above its target,
the cap is what is left. A trim happens at most every 5 seconds, except a
critical trim right after a warning trim. Entries in use are never evicted.
The order is the same as when the cache is full: the least recently used
entries first (``Cache::tryEvictInMemoryEntry()``). The tests replace the
source with ``AppManager::setMemoryPressureSource()``
(``NatronTest::ScopedMemoryPressure``).

Which node outputs are cached
-----------------------------

Not every node output goes to the cache: caching everything would fill the RAM
with images that are used once. ``renderRoI`` asks
``EffectInstance::shouldCacheOutput``, which calls ``Node::shouldCacheOutput``.
The comment at the top of that function lists the cases where the output is
cached: the node has several outputs, its single output has its settings panel
open, *Force caching* is checked on the node (or on its group), the
*Aggressive caching* preference is on, the node is in a recursive action
(analysis), the plug-in accesses other frames, the node shows a preview, it is
a direct input of a Viewer, its output does not vary with time, it is a Roto
node being edited, or it does not support tiles. Images that are not cached
are still allocated through the same ``Image`` class, but outside the cache.

The Viewer cache is separate: ``ViewerInstance`` looks up its ``FrameEntry``
textures before it asks its input for an image
(``getRenderViewerArgsAndCheckCache``), which is why playing back a frame
range that was already viewed doesn't render anything.

Concurrency
-----------

Several threads can ask for the same image at once. ``getOrCreate`` holds the
cache lock while it looks up and creates the entry, and an ``ImageLocker``
keeps a freshly created image locked until its memory is allocated. Inside the
image, the bitmap is a *trimap* (``NATRON_ENABLE_TRIMAP`` in
``Global/Macros.h``): a pixel can be "not rendered", "rendered" or "being
rendered", so that a thread waits for another one instead of rendering the
same pixels again (``markImageAsBeingRendered``,
``waitForImageBeingRenderedElsewhere``; see :ref:`maint-rendering`).
