.. _maint-engine:

The Engine Module
=================

``Engine`` is the core library: everything except the GUI. This chapter is a
functional reference to its main subsystems and the files that implement them.

Nodes and the graph
-------------------

- ``Node`` (``Node.cpp`` — the largest file in the project, with
  ``NodeInputs.cpp``, ``NodeName.cpp``, ``NodeMain.cpp``, ``NodeOverlay.cpp``,
  ``NodePrivate.h``): the graph vertex. Owns inputs/outputs, name/label,
  knobs container, the ``NodeGuiI`` back-pointer, and the ``EffectInstance``.
  How a node is created, connected and deleted is in :ref:`maint-lifecycle`.
- ``NodeCollection`` and ``NodeGroup`` (``NodeGroup.cpp``): containers of nodes.
  ``NodeGroup`` is both an effect and a collection, giving Natron recursive
  sub-graphs and :term:`PyPlugs <PyPlug>`. ``GroupInput``/``GroupOutput`` are the group's I/O
  proxies.
- ``Project`` (``Project.cpp``, ``ProjectPrivate.*``): the document root, a
  ``NodeCollection`` and a ``KnobHolder``. Owns project format, frame range,
  frame rate, views and color settings, plus autosave.

Effects
-------

- ``EffectInstance`` (``EffectInstance.cpp``, ``EffectInstanceRenderRoI.cpp``,
  ``EffectInstancePrivate.*``): the abstract behavior of a node and the entry
  point to rendering (:ref:`maint-rendering`). Defines the *actions* an effect
  supports — :term:`region of definition`, :term:`region of interest`, frames needed, get
  metadata, and render.
- ``OutputEffectInstance``: base for effects that can *drive* a render (it
  owns a ``RenderEngine``). Despite the name, it is the base of most effects.
- OpenFX effects: ``OfxEffectInstance`` wraps a plug-in; see
  :ref:`maint-openfx`.
- Built-in effects: ``ViewerInstance``, ``ReadNode`` and ``WriteNode`` (which
  embed an OFX reader or writer plug-in), ``RotoPaint``, ``TrackerNode``,
  ``NodeGroup``, ``Dot``, ``Backdrop``, ``PrecompNode``, … Which class derives
  from which is in :ref:`maint-effect-hierarchy`. They are registered in
  ``AppManager::loadBuiltinNodePlugins()``; see :ref:`maint-builtin-node` to
  add one.

Parameters: the Knob system
---------------------------

Knobs are Natron's animated, expression-driven parameters. The hierarchy is:

- ``KnobI`` (``Knob.h``) — the interface. It derives from ``OverlaySupport``
  and ``std::enable_shared_from_this<KnobI>``.
- ``KnobHelper`` — the base implementation (animation curves, expressions,
  links, listeners).
- ``Knob<T>`` (``Knob.h``, implemented in ``KnobImpl.h``) — the class template
  that stores the values of type ``T``, with the typedefs ``KnobIntBase``,
  ``KnobDoubleBase``, ``KnobBoolBase`` and ``KnobStringBase``.
- Concrete knobs (``KnobTypes.h``/``KnobTypes.cpp``, ``KnobFile.*``):
  ``KnobInt``, ``KnobDouble``, ``KnobBool``, ``KnobChoice``, ``KnobColor``,
  ``KnobString``, ``KnobPath``, ``KnobFile``, ``KnobOutputFile``, ``KnobGroup``,
  ``KnobPage``, ``KnobButton``, ``KnobSeparator``, ``KnobParametric``,
  ``KnobTable``, ``KnobLayers``.
- ``KnobHolder`` (a ``QObject``) — anything that owns knobs (every
  ``EffectInstance``, the ``Project`` and the ``Settings``). ``KnobFactory``
  (``KnobFactory.cpp``) constructs them.
- ``KnobSignalSlotHandler`` — the ``QObject`` companion that emits a knob's
  signals.
- Related: ``Curve`` (``Curve.cpp``) and ``KeyFrame`` for animation;
  ``Interpolation.cpp`` for keyframe interpolation.
- ``StringAnimationManager`` animates string values (``AnimatingKnobStringHelper``).
  The curve value of a string keyframe is the id of its string in a table of
  interned strings, which is only valid inside one Natron process. Projects store
  the string of each keyframe at its exact time, one map per dimension
  (``KeyframeStrings``, the element in which a Choice saves the option ID of each
  keyframe), and the keyframe indices as curve values. Projects of older versions,
  such as 2.5, have the strings of the first dimension by integer time
  (``StringsAnimation``): a keyframe at a fractional time gets the string saved at
  the integer part of its time.
  Never expose or persist the ids: ``Curve::getValueAt()`` and
  ``Curve::getKeyFramesForDisplay_mt_safe()`` return keyframe indices for string curves.

How values, animation, links and expressions interact is explained in
:ref:`maint-knobs`.

Rendering, scheduling and caching
---------------------------------

Covered in depth in :ref:`maint-rendering`; the threads and the lock order
are in :ref:`maint-threading`. Key files: ``EffectInstanceRenderRoI.cpp``,
``ParallelRenderArgs.*``, ``OutputSchedulerThread.*``, ``GenericSchedulerThread.*``,
``ThreadPool.*``, ``AbortableRenderInfo.*``, ``RenderStats.*``, and the cache
(``Cache.h``, ``CacheEntry.h``, ``LRUHashTable.h``, ``MemoryFile.*``,
``FrameEntry.*`` for the viewer texture cache; see :ref:`maint-cache`).

Images and color
----------------

- ``Image`` (``Image.cpp``, ``ImageConvert.cpp``, ``ImageCopyChannels.cpp``,
  ``ImageMaskMix.cpp``): the image buffer, the fundamental data the pipeline
  moves around. An image is one contiguous buffer over its bounds, which
  can be smaller than its region of definition and grow when a later render
  needs more (``Image::ensureBounds``). Its bit depth is byte, short or
  float: ``ImageBitDepthEnum`` also lists half, but 2.6 does not implement
  it, and the OpenFX host does not offer it to plug-ins. An image has an
  optional per-pixel bitmap of the pixels already rendered; it is not
  tiled. Only the viewer texture
  cache (``FrameEntry``) is made of tiles. ``ImageParams``, ``ImageKey`` and
  ``ImagePlaneDesc`` describe an image and its layer/channel layout.
- ``RectI`` / ``RectD``: integer and double rectangles (regions).
- Color management: ``Lut.cpp`` (color-space lookup tables) and the
  ``Color::Lut`` API. Natron does not link OpenColorIO: it puts the
  configuration chosen in the preferences in the ``OCIO`` environment
  variable, which the OCIO plug-ins of openfx-io read
  (``Settings::tryLoadOpenColorIOConfig``).
- ``Texture`` / ``TextureRect``: GL textures for the viewer.

Roto and paint
--------------

Vector shapes and paint strokes: ``RotoContext`` (``RotoContext.cpp``),
``RotoItem``/``RotoLayer``/``RotoDrawableItem``, ``Bezier``/``BezierCP`` (cubic
Bézier shapes and control points), ``RotoStrokeItem`` (paint strokes),
``RotoPaint`` (the effect), ``RotoPaintInteract`` (viewer interaction),
``RotoSmear``, ``FeatherPoint`` and ``CoonsRegularization`` (feathering).
Rasterization uses **cairo**. ``RotoUndoCommand`` implements undo for roto edits.

Tracking
--------

The planar/point tracker: ``TrackerContext`` (``TrackerContext.cpp``,
``TrackerContextPrivate.*``), ``TrackMarker``, ``TrackerNode`` +
``TrackerNodeInteract`` (the built-in node and its overlay), and
``TrackerFrameAccessor`` (feeds pixels to the solver). The tracking itself is
done by the bundled **libmv** (``mv::AutoTrack``) and **ceres** libraries. The
Transform and CornerPin models are fitted to the tracks by Natron's PROSAC
robust estimator (namespace ``Robust``, Eigen only): ``Prosac.h`` (the
estimator), ``ProsacKernelAdaptor.h`` (normalization, scoring, M-estimator and
least squares), ``RobustSolvers.h`` (the translation, similarity, homography
and fundamental-matrix solvers), ``RobustSampling.h`` and
``RobustEstimationTypes.h``. The model search is tested by ``ModelSearch.*`` in
``Tests/Tracker_Test.cpp``.

Application services
--------------------

- ``AppManager`` (``AppManager.cpp``, ``AppManagerPrivate.*``): the singleton;
  plug-in discovery/registry, OFX host, caches, settings, factories, and the
  startup sequence (see :ref:`maint-startup`).
- ``AppInstance`` (``AppInstance.cpp``): one document/session.
- ``Settings`` (``Settings.cpp`` — very large): the user preferences, themselves
  modeled as a ``KnobHolder`` so the preferences panel is built from knobs.
- ``Plugin`` / ``LibraryBinary``: plug-in metadata and dynamic loading.
- ``CLArgs`` (``CLArgs.cpp``): command-line parsing shared by both executables.
- ``TimeLine``: the current-frame model.
- ``StandardPaths``, ``ProcInfo``, ``MemoryInfo``, ``Log``: environment,
  process and logging utilities.
- ``GPUContextPool`` (``GPUContextPool.h``): the off-screen OpenGL contexts
  of the renders. The contexts themselves are openfx HostSupport's
  (``ofxhOpenGLContext.h``). The pool lists the renderers and the devices of
  the Preferences, and gives an OpenGL render action its context and an
  instance its OpenGL render; see :ref:`maint-gpu-contexts`.

The Python API
--------------

The classes prefixed ``Py`` (``PyNode``, ``PyParameter``, ``PyRoto``,
``PyTracker``, ``PyAppInstance``, ``PyNodeGroup``, ``PyGlobalFunctions``,
``PyExprUtils``) are the C++ side of Natron's Python API. They are thin,
scripting-friendly facades over the engine objects, exposed to Python through
Shiboken using ``typesystem_engine.xml``. See :ref:`maint-python`.

More on the Engine
------------------

The following chapters go deeper into the knob system, the project file format,
and how to add a built-in node.

.. toctree::
   :maxdepth: 1

   knobs
   serialization
   builtin-node
