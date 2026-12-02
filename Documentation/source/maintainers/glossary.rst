.. _maint-glossary:

Glossary
========

The engine terms that the other chapters use, in one or two sentences each,
with the chapter that explains them.

.. glossary::
   :sorted:

   RoD
   region of definition
      The rectangle, in canonical coordinates, where an effect's output image
      is defined at a given time and view; generators may return an infinite
      one. It is computed by the ``getRegionOfDefinition`` action and is what
      a cached image covers. See :ref:`maint-rendering`.

   RoI
   region of interest
      The part of an image that is asked for: the rectangle a ``renderRoI``
      call must produce (a ``RectI`` in pixels at the requested
      :term:`mip-map level`), and, for each input, the region that an effect
      needs to render that output (the ``getRegionsOfInterest`` action). See
      :ref:`maint-rendering`.

   render scale
   mip-map level
      An effect renders at a power-of-two downscale of the full resolution:
      the mip-map level is the exponent (0 is full resolution, 1 half, 2 a
      quarter…) and the render scale the matching factor given to OFX
      plug-ins. A plug-in that doesn't support render scales renders at full
      resolution and Natron downscales the result. See
      :ref:`maint-rendering` and :ref:`maint-cache`.

   proxy
      A lower-resolution render chosen by the user: the Viewer's proxy level
      (2, 4, 8…), or the auto-proxy of the draft mode, sets a minimum
      :term:`mip-map level`, on top of the one the Viewer's zoom gives. See
      :ref:`maint-rendering`.

   view
   ViewIdx
      One of the project's views (left and right for stereo). Every view goes
      through the same graph: the render actions take a ``ViewIdx``, and the
      view is part of the cache key. ``ViewSpec`` (``Engine/ViewIdx.h``) can
      also mean "all views" or "the current view", for the knobs. See
      :ref:`maint-subsystems`.

   plane
   components
      An image plane (``ImagePlaneDesc``) is a layer of an image, such as
      the colour plane (RGBA), a motion-vector or a disparity plane, with its
      channels, the *components*. An effect can produce several planes in one
      render; the planes it doesn't produce come from its pass-through input.
      See :ref:`maint-rendering`.

   premultiplication
      Whether the colour channels of an image are multiplied by its alpha
      (``eImagePremultiplicationPremultiplied``), not
      (``eImagePremultiplicationUnPremultiplied``), or the image is opaque.
      It is part of an effect's metadata, and of the cached image's
      parameters. See :ref:`maint-cache`.

   identity
      An effect is identity for some arguments when its output is one of its
      inputs unchanged (a blur of size 0, a disabled node): ``isIdentity``
      says which input and time, and ``renderRoI`` renders that input instead
      of the effect. See :ref:`maint-renderroi-example`.

   render safety
   render thread safety
      How many threads may render an effect at once (``RenderSafetyEnum``):
      ``eRenderSafetyUnsafe`` (one render at a time for all the instances of
      the plug-in), ``eRenderSafetyInstanceSafe`` (one render action at a
      time per node: a thread that finds the main instance busy renders on a
      :term:`render clone`, but all the clones share the node's lock),
      ``eRenderSafetyFullySafe`` and ``eRenderSafetyFullySafeFrame`` (any
      number; the latter also renders the tiles of one frame in parallel).
      See step 10 of :ref:`maint-renderroi-example`.

   render clone
      A copy of an effect instance that renders while the main instance is
      busy (``EffectInstance::getOrCreateRenderInstance``). An instance-safe
      effect, or an OpenGL render of an effect without concurrent OpenGL
      renders, renders on a clone when the main instance is busy or attached
      to another context; the node's lock still serializes the render actions
      of an instance-safe effect. A ``renderRoI`` call on a clone is forwarded
      to the main instance. See
      :ref:`maint-renderroi-example`.

   knobs age
   node hash
      The knobs age of a node is a counter that every significant change of
      one of its knobs increments. The node hash (``Node::computeHashInternal``)
      combines it with the hashes of the node's inputs, so a change gives new
      hashes to the node and everything downstream: it is the cache key's
      main part, and how invalidation works. See :ref:`maint-cache` and
      :ref:`maint-knobs`.

   TLS
   ParallelRenderArgs
      The arguments of one frame render (frame, view, the node hashes taken
      when it started, abort flag, statistics) are a ``ParallelRenderArgs``
      in the thread-local storage (TLS) of each effect of the tree, installed
      by ``ParallelRenderArgsSetter``. Render code reads them there, never
      the live node state. See :ref:`maint-rendering`.

   request pass
      The walk of the tree that ``EffectInstance::computeRequestPass()`` does
      before a Viewer, writer or preview render: without rendering, it records
      for each node its :term:`RoD`, the :term:`RoI` of its inputs and the
      frames it needs, which ``renderRoI`` then reuses. See
      :ref:`maint-rendering`.

   bitmap
   trimap
      The per-pixel record of a cached image that says which pixels are
      already rendered, so that only the missing rectangles are rendered. As
      a trimap (``NATRON_ENABLE_TRIMAP``), it also marks the pixels being
      rendered by another thread, which this thread then waits for. See
      :ref:`maint-cache`.

   PyPlug
      A node group saved as a Python script, which Natron lists as a node of
      its own: creating it runs the script, which builds the group. Writing
      one is in the Developers Guide (:ref:`pyplugs`); the Python bindings are
      in :ref:`maint-python`.
