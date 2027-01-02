.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _compositing-caching:

Caching, memory and performance
===============================

Natron does not store the result of every node. When the Viewer needs a frame,
it asks the node connected to it for that frame, and that node asks its own
inputs for the images it needs, up to the Read nodes. Only the region shown in
the Viewer is computed, at the zoom level of the Viewer. This keeps memory use
low, but it would mean computing the same images again and again. Natron
avoids that by keeping images in **caches**: an image that was already
computed with the same parameters is taken from the cache instead of being
rendered again.

This page explains the caches, the settings that control their size, and what
you can do to keep a large script fast.


The caches
----------

Natron uses three caches. They are shared by all the projects open in the same
Natron session. The Viewer first looks for the frame in the playback cache;
each node asked for an image then looks for it in the per-node RAM cache, and
a DiskCache node in its files, before computing it:

.. mermaid::
   :alt: The Viewer needs a frame. If the frame is in the playback cache, it is displayed. Otherwise the Viewer asks the node connected to it. If that node's image is in the per-node RAM cache, or in the files of a DiskCache node, it is returned. Otherwise the node computes it, asking its own inputs in the same way, up to the Read nodes. The image is then displayed and kept in the playback cache.
   :caption: Where an image is looked for before it is computed.

   flowchart TD
       V["The Viewer needs a frame"] --> P{"In the playback cache?"}
       P -- yes --> D["Display it"]
       P -- no --> N["Ask the node connected to the Viewer"]
       N --> C{"In the per-node RAM cache,<br/>or in a DiskCache node's files?"}
       C -- yes --> U["Return the image to the Viewer"]
       C -- no --> R["Compute it, asking its inputs<br/>the same way, up to the Read nodes"]
       R --> U
       U --> K["Keep the frame in the playback cache"]
       K --> D

Per-node RAM cache
~~~~~~~~~~~~~~~~~~

This cache keeps images produced by the nodes of the Node Graph, in RAM only.
Natron does not cache the output of every node, because that would fill the
memory very quickly. A node's output is cached when it is likely to be needed
again, for example when:

- the node is connected to several other nodes, or it is the active input of a
  Viewer;
- the Properties panel of the node below it is open (you are probably
  editing that node, so its input is requested many times);
- the node has a preview in the Node Graph;
- the node's output does not change over time, or the node reads several
  frames of its input (a time blur, a retimer...);
- **Force caching** is checked in the **Node** tab of the node's Properties
  panel. On a Group node, this caches the output of the group;
- **Aggressive caching** is checked in the preferences (see below): then every
  node is cached.

When the cache is full, the images that were used least recently are removed
first.

Playback cache
~~~~~~~~~~~~~~

This cache keeps the frames displayed by the Viewer, so that playing a frame
range a second time is fast. It is stored in files in the disk cache folder
(see `Preferences`_ below), and the frames that are in use are also kept in
RAM.

The timeline under the Viewer shows which frames are in the playback cache:

- a **light green** line marks the frames that are cached in RAM;
- a **dark green** line marks the frames that are cached on disk only.

These colors can be changed in **Edit > Preferences > Appearance > Main
Window** (**Cached frame** and **Disk cached frame**).

A cached frame is only valid for what the Viewer showed when it was computed:
the node connected to the Viewer, the parameters of the nodes above it, the
zoom level, proxy mode and the other Viewer settings. When one of them
changes, the frames are computed again. The frames cached with the previous
settings stay in the cache until it is full, so going back to them is fast.

The playback cache is saved when Natron quits and restored the next time it
starts.

DiskCache node
~~~~~~~~~~~~~~

The :ref:`DiskCache <fr.inria.built-in.DiskCache>` node (in the **Other** menu of the
:doc:`toolbar <getstarted-environment-toolbar>`) stores the images coming from its input in the disk cache folder, in
full 32-bit floating point. When an image is found in the cache, the nodes
above the DiskCache are not computed. Like the playback cache, it is kept from
one session to the next.

Use it in a large script to "freeze" a branch you have finished working on:

1. Insert a DiskCache node below the last node of that branch.

   .. image:: _images/compositing-projects-caching_03.png

2. In its **Controls** tab, choose the **Frame range** to cache: the frame
   range of the input, the project frame range, or a manual range.
3. Click **Pre-cache**. The frames are rendered at full resolution (zoom
   100%), and the progress is shown in the Progress panel:

   .. image:: _images/compositing-projects-caching_02.png

Without **Pre-cache**, the DiskCache node only stores the images that go
through it, at the zoom level at which they were requested.

.. note:: The DiskCache node must stay in the Node Graph: the cached images
   are only used when they are requested through it. If you change a node
   above the DiskCache, the images that depend on it are computed again.

Make sure that the disk holding the disk cache folder has enough free space
for both the playback cache and the DiskCache nodes (see the size limits
below). A fast disk, such as an SSD, is recommended.


Preferences
-----------

The cache settings are in **Edit > Preferences > Caching**:

.. image:: _images/compositing-projects-caching_01.png

**Aggressive caching**
   Cache the output of every node, as if **Force caching** were checked on all
   of them. Interactive work becomes faster, but it needs a lot of RAM: at
   least 8 GiB, and 16 GiB or more is recommended. Off by default.

**Maximum amount of RAM memory used for caching (% of total RAM)**
   The size of the per-node RAM cache, as a percentage of the total RAM of the
   computer. The corresponding amount of memory (for example 15.49 GiB) is
   shown next to the field. Default: 50%.
   Below this size, the cache gives memory back only when the system is short
   of it. On macOS, on Windows, and on Linux with pressure stall information,
   Natron trims its RAM cache when the system reports memory pressure (to
   three quarters of its size, or to a quarter when the pressure is
   critical), the least recently used images first. The systems keep
   reporting pressure long after it started (macOS for hours), so after each
   trim the *System RAM to keep free* setting decides when the cache may grow
   again.

**System RAM to keep free (% of total RAM)**
   The amount of RAM that Natron leaves to the system and to the other
   applications. When the free RAM goes under this limit, Natron trims its
   RAM cache by a quarter at a time instead of using more memory, even if the
   cache has not reached its maximum size, and the cache grows again only
   once this much RAM plus 5% of the RAM is free. On macOS, the free RAM is
   the memory that macOS counts as available (neither wired nor compressed).
   The Linux distributions that turn pressure stall information off (Red Hat
   Enterprise Linux and Rocky Linux, unless booted with ``psi=1``) rely on
   this setting alone. A value that is too low can make the whole computer
   slow. Default: 10%.

**Maximum playback disk cache size (GiB)**
   The maximum size of the playback cache. Default: 5 GiB.

**Maximum DiskCache node disk usage (GiB)**
   The maximum size of the images stored by all the DiskCache nodes.
   Default: 10 GiB.

**Disk cache path**
   The folder where the playback cache and the DiskCache nodes store their
   files. Choose your fastest disk. The ``NATRON_DISK_CACHE_PATH``
   environment variable, if it is set, takes precedence over this field (see
   :doc:`../_environment`), and the ``--cache-dir`` command-line option over
   both (see :doc:`../devel/commandline`). When none of them is set, a
   default folder is used (its path is shown in the tooltip of the
   parameter). Changing this setting requires restarting Natron.

   All the Natron processes that use the same folder (for example Natron and
   a background render) share the caches. A Natron that starts while another
   one uses them starts with empty caches: it doesn't restore the cached
   images of the other one, nor delete its files, and **Wipe Disk Cache**
   only removes its own cache files. Each process applies the size limits
   to its own files, so with N processes the caches can take up to N times
   the limits on disk. The cached images are restored by the next Natron
   started alone, from the list of cache files written by the process that
   wrote it last (each process writes it when it saves a project and when it
   exits); the files of the other processes are then deleted.

   To know whether another process uses the caches, each process keeps a
   locked file in the ``Instances`` sub-folder. The cache files are never
   deleted when Natron can't tell: if this folder contains a file of another
   user, or if the file system doesn't support file locks, the clean-up at
   startup is disabled. On a network file system, a host that crashed while
   holding a lock keeps its file in use until the server releases the lock,
   or until the file is 2 hours old if the locks are local to each host
   (NFS mounted with ``nolock``).

**Wipe Disk Cache**
   Clears all the caches and deletes all the cache files in the disk cache
   folder. Use it if the disk cache seems to take more space than expected, or
   if Natron seems to show old images. It does not delete the auto-save
   files.

The full list of preferences is in the Reference Guide: :doc:`../_prefs`.

Threading
~~~~~~~~~

The settings in **Edit > Preferences > Threading** control how many processor
cores Natron uses:

**Number of render threads (0="guess")**
   The number of threads used to render. With 0 (the default), Natron uses one
   thread per processor core, but no more than one thread per 3.5 GiB of RAM,
   so that rendering does not run out of memory. -1 disables multithreading,
   which is only useful to investigate a problem.

**Number of parallel renders (0="guess")**
   How many frames are rendered at the same time during playback and when
   rendering to disk. Leave it at 0, so that Natron chooses it from the current
   CPU usage.

**Effects use the thread-pool**
   On by default. Uncheck it if a third-party plug-in crashes Natron (this is
   known to happen with The Foundry's Furnace plug-ins).

**Max threads usable per effect (0="guess")**
   The maximum number of threads that a single node may use. Leave it at 0.


The Cache menu
--------------

The **Cache** menu of the main window empties the caches. You don't need it
in normal use: Natron stops using cached images that are no longer valid by
itself. It helps to free memory or disk space, or to check whether a problem
comes from the cache.

**Clear Disk Cache**
   Empties the playback cache (in RAM and on disk) and the DiskCache node
   cache.

**Clear Playback Cache**
   Empties the whole playback cache (the frames rendered for the Viewers),
   in RAM and on disk: the frames are computed again when needed. The
   DiskCache node cache is kept.

**Clear Per-Node Cache**
   Empties the per-node RAM cache and the internal caches of the OpenFX
   plug-ins.

**Clear All Caches** (:kbd:`Ctrl+Shift+K`, :kbd:`Cmd+Shift+K` on macOS)
   Stops the Viewers, empties all the caches above, gives back the GPU memory
   that Natron keeps from the finished GPU renders, then renders the Viewers
   again. It does not delete the auto-save files: Natron deletes a project's
   auto-save when you save it, or when you close it with **Don't Save**. When
   you decline to restore the crash-recovery files at startup, Natron deletes
   all the auto-saves of untitled projects, including those of the other
   running Natron processes.

**Clear Plug-ins Load Cache**
   Natron keeps a list of the OpenFX plug-ins it found, so that it starts
   faster. This entry clears that list: the plug-ins are scanned again the
   next time Natron starts. Use it after installing or updating a plug-in
   that does not show up, or that shows an old version.

Only **Clear All Caches** has a default shortcut. You can give one to the
other entries in the Shortcut Editor
(**Edit > Preferences > User Interface > Shortcut Editor**).

To see how much memory and disk the caches use, right-click in the Node Graph
and check **View > Display Cache Memory Consumption**. The Node Graph then
shows the size of the memory caches and of the disk caches in its top left
corner.


Keeping a large script fast
---------------------------

- **Work in proxy mode.** Proxy mode (:kbd:`Ctrl+P` in the Viewer) renders
  images at a lower resolution, which is much faster and uses less memory.
  See :doc:`compositing-projects-proxy`. Zooming out in the Viewer also helps:
  Natron renders only what is needed at the current zoom level.
- **Read image sequences rather than video files.** Decoding a video file can
  be slow, especially with codecs that compress several frames together
  (H.264, H.265). See :doc:`compositing-projects-readers` for the reasons.
- **Freeze finished branches with a DiskCache node** (see above).
- **Limit the node previews.** Each preview in the Node Graph is a separate
  render. Uncheck **Preview** in the **Node** tab of the nodes whose preview
  you don't need (or select them and press :kbd:`Alt+P` in the Node Graph),
  or uncheck **View > Toggle Auto Previews** in the Node Graph
  right-click menu so that previews are not refreshed after every change.
- **Close the Properties panels** you don't use: the panel of an edited node
  makes Natron cache the images around that node.
- **Don't carry images larger than needed.** A node whose output is much
  larger than the project format (a large blur, a transform that moves the
  image outside the frame) makes the nodes below it work on more pixels. A
  Crop or a Reformat early in the tree can help. See
  :doc:`compositing-reformat`.
- **Give Natron enough RAM, but not all of it.** If the computer becomes slow
  when Natron renders, lower **Maximum amount of RAM memory used for caching**
  or raise **System RAM to keep free**. If you have a lot of RAM and a
  complex script, try **Aggressive caching**.
- **Find the slow nodes.** With **Render > Enable Render Statistics**
  (:kbd:`F2`) on, the **Render statistics** window shows how long each node
  took to render the frame shown in the Viewer.
- **GPU rendering.** Some plug-ins can render on the GPU, with Metal, CUDA,
  OpenCL or OpenGL. Two settings must allow it: **GPU Rendering** in
  **Edit > Preferences > GPU Rendering**, and **GPU Rendering** in the
  **Settings** tab of the project settings. Each can enable it, disable it,
  or disable it only when rendering with NatronRenderer. The GPU API is chosen
  by the :ref:`GPU API order <gpu-api-order>`. It only helps with
  the plug-ins that support it. Between two nodes that both render
  with OpenGL, the image stays on the GPU, also through the Dots, the disabled
  nodes and the nodes that change nothing between them. It is copied to RAM,
  which takes time, when the next node renders on the CPU or with another GPU
  API, and when the next node uses a mask, **Mix** or the channel boxes that
  Natron adds to it. A node that several nodes read, or whose **Force
  caching** is on, renders on the CPU, unless its plug-in can't. So to keep a
  long chain fast, don't put a node that renders on the CPU between nodes that
  render with OpenGL. With Metal, CUDA and OpenCL, the image is copied after each node. Natron keeps up to 512 MiB of memory on each
  GPU that rendered, between renders, so that the next renders don't
  allocate it again (with OpenGL, after **No. of OpenGL Contexts** is raised
  in the Preferences, less than three times that, until Natron restarts).
  With Metal, CUDA and OpenCL, it may also keep as much system memory for
  the copies of the images to and from the GPU. On Macs
  with Apple silicon and with integrated GPUs, the GPU memory is system RAM
  too, outside the RAM cache limit. With Metal, CUDA and OpenCL,
  **Clear All Caches**, and unchecking a device in the Preferences, give
  back the memory of the finished renders. Turning the API off in the
  Preferences gives it back too, and the memory of the renders still running
  when they end. Natron also gives it back when the system is short of
  memory, and after a GPU render that ran out of GPU memory. With OpenGL,
  **Clear All Caches**, unchecking a device or turning OpenGL off in the
  Preferences, and a system short of memory give back the memory of the
  OpenGL contexts that aren't rendering at that moment; a context that is
  rendering gives it back when it next renders, or, if it doesn't render
  again (OpenGL turned off, its device unchecked), at the next **Clear All
  Caches**, when the system is short of memory, or when Natron quits. A
  render that ran out of GPU memory gives back the memory of the OpenGL
  context it used.
