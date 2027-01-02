.. _maint-planned-roto-suite:

OpenFX Roto suite
=================

TL;DR
-----

OpenFX gives a plug-in no way to create or edit the roto shapes of its host,
so a plug-in that builds an object's matte from roto shapes and tracks them
can only render its own matte or export a script. This section proposes an
optional host suite, ``OfxRotoSuiteV1``, through which a plug-in edits the
shapes of a Roto node connected to one of its clips, as one undo step
followed by one re-render. Natron would implement it over its roto engine,
and the suite would be proposed to the OpenFX standard.

Summary
-------

*Rotoscoping*, or roto, is the drawing of animated shapes over a moving
image, so that a compositor gets the matte of an object. An artist breaks the
object into several simple shapes that lie inside its silhouette and overlap,
each following one stretch of its edge, so that their union is the matte
(Bratt 2011, §13.2, pp. 192–195; the book is listed under References at the
end of this section). More and more of these shapes are proposed
by software, from a segmentation mask and the optical flow, and then refined
by an artist. The artist must get them as the host's own roto shapes, since
that is what they edit, re-time, and render with motion blur where the host
has it.

OpenFX cannot express that today: no parameter holds a shape, and nothing
gives a plug-in a handle to the host's roto data. The hosts that have a roto
API, such as Natron, Nuke and Silhouette, offer it to scripts or to their own
C++ SDK, not to OpenFX plug-ins.

The proposed suite is pure C and optional. A plug-in declares one of its
input clips as a *roto target*, gets from it the tree of layers and Bézier
shapes of the Roto node connected to it, and edits that tree inside an *edit
block*, one undo entry followed by one re-render. One call writes a whole
shape key; handles and feather points are offsets from their control point,
so that tracking a point keeps them; attributes and transforms are ordinary
OpenFX parameters. The host keeps owning, saving and rasterizing the shapes,
and the plug-in reads the matte back through the same clip. Without the
suite, the plug-in renders its own matte. Every design question is decided.

Introduction
------------

The section has two parts. Part 1 is short: why plug-ins need such a suite,
what it is, and which roto APIs the known hosts already have. Natron and
Nuke, the hosts with the richest public roto APIs, get their own paragraphs,
and a table compares them with the other hosts. Part 2 is the formal proposal,
in the form of the upstream project's standard change template, followed by
the specification of the suite, written like the suite reference pages of
the OpenFX documentation, and the decided points. The references close the
section.

A few terms recur. A *host* is the application that loads OpenFX plug-ins. A
*suite* is a C structure of function pointers that the host gives to the
plug-in through ``OfxHost::fetchSuite``. *Canonical coordinates* are OpenFX's
resolution-independent image coordinates (:ref:`maint-openfx`). The *feather*
of a shape is a soft band along its edge, and its *fall-off* the curve of that
transition. *Optical flow* is the apparent motion of every pixel between two
frames, stored as an image of motion vectors. Quotes of the OpenFX
specification come from `OpenFX 1.5.1
<https://github.com/AcademySoftwareFoundation/openfx/tree/OFX_Release_1.5.1>`__
and from the upstream ``main`` branch of `AcademySoftwareFoundation/openfx
<https://github.com/AcademySoftwareFoundation/openfx>`__, and each says which.

Part 1: why, what, and the roto APIs of known hosts
---------------------------------------------------

Why: plug-ins that build and track roto shapes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The plug-in that motivates this design creates the roto shapes of an object
and tracks them. On a frame that the user picks, it splits the object's mask,
for example from a segmentation network, into a few overlapping, roughly
convex parts, guided by its depth map, and fits a closed Bézier shape with
few points to each. It then
moves every point by the optical flow, forward and backward, flags the points
that fail a forward-backward check, pulls the outer points back onto the
object's edge, and writes each shape as a key. This follows roto practice:
shapes that each isolate one stretch of edge and overlap inside the object
(Bratt 2011, §13.2.1, pp. 197–200), few points per shape (ch. 6, p. 66), keys
that belong to the whole shape rather than to each point (ch. 9, p. 104),
tracks applied to layers (ch. 12, p. 139), and motion blur computed by the
host from the shape's animation (§10.1, pp. 113–119).

A commercial product shows that the workflow is real. Tokgan's Rotobot Next,
according to its public pages, "finds every person in the shot" and delivers
"editable roto shapes" that "open as each program's own roto shapes" in
After Effects, Nuke, Silhouette and Natron (`Tokgan, AI rotoscoping
<https://tokgan.com/ai-rotoscoping/>`__). Its documentation says that it draws
a dozen region shapes for a torso and separate ones for the limbs, keys every
point on every frame, and hides a shape that is not visible with a
visibility of 0. Its Natron output is a Python script that
creates one Roto node per person (`Tokgan, shapes
<https://tokgan.com/docs/shapes/>`__). It is a batch tool. With the suite, the
same work could run inside the host, with undo, and with the artist refining
the shapes between two tracking runs.

What: an optional host suite
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The suite connects three objects: the plug-in, a Roto node that owns the
shapes, and a clip that joins them. The user connects a Roto node to the
plug-in's roto-target clip, from which the plug-in gets an opaque handle to
the node's *roto context*, the tree of its layers and shapes. It edits the
tree from an action that the user triggers, such as a "Track forward"
button, and reads the rasterized shapes back through the same clip. The
mask, the depth map and the motion vectors are ordinary input clips.

.. mermaid::
   :alt: The plate goes into a Roto node and into an optical-flow node. The
         segmentation mask, the depth map and the motion vectors go into the
         tracking plug-in's optional clips. The Roto node's output goes into
         the plug-in's roto-target clip, from which the plug-in reads the
         matte as pixels. Through the Roto suite, the plug-in creates the
         shapes in the Roto node and writes their points and keys. The Roto
         node's output also goes to the rest of the compositing tree.
   :caption: The graph of the use case, and what the suite adds.

   flowchart LR
       Plate["Plate"] --> Roto["Roto node<br/>owns, saves, draws<br/>and rasterizes the shapes"]
       Plate --> Flow["Optical flow<br/>forward and backward"]
       Mask["Segmentation mask"] -->|"Mask clip"| Tracker["Tracking plug-in"]
       Depth["Depth map"] -->|"Depth clip"| Tracker
       Flow -->|"Motion clip"| Tracker
       Roto -->|"roto-target clip<br/>pixels, clipGetImage"| Tracker
       Tracker -. "OfxRotoSuiteV1<br/>create shapes,<br/>write points and keys" .-> Roto
       Roto --> Comp["Rest of the comp"]

The shapes stay the host's. They are saved with the Roto node, edited with
its tools and rendered by it, so that the plug-in adds an API to existing data
rather than a new kind of data, and the dependency stays visible in the node
graph: when the shapes change, the clip's input changes, and the host's
caching follows without a new rule. Plug-in-owned shapes, as a new parameter
type, would make a self-contained node, but the host would have to rasterize
them for the plug-in. Natron does this only for its bundled Roto plug-in
(``net.sf.openfx.RotoPlugin``, from openfx-misc), whose ``Roto`` clip receives
the rasterized shapes of the built-in Roto and RotoPaint nodes; it cannot
attach a roto context to any other OpenFX node.

Roto APIs in known hosts
~~~~~~~~~~~~~~~~~~~~~~~~

The suite's object model is the common ground of the roto APIs that hosts
already have. Natron is described here from its sources, and the other
hosts from their public documentation only, with black-box tests of Nuke's
Python API where its documentation is silent.

**Natron.** The Roto and RotoPaint nodes own a ``RotoContext``, a tree of
``RotoLayer`` items and drawables: ``Bezier`` shapes, closed or open, and
``RotoStrokeItem`` paint strokes (``Engine/RotoContext.h``,
``Engine/Bezier.h``). Each control point, a ``BezierCP``, stores its position
and two tangent handles as absolute positions, each an animation curve, and
has a matching ``FeatherPoint``. Each point also has a *broken* flag, which
is not animated: the tangents of a point that is not broken are realigned
with the point when they are read and rendered, so a cusp needs the flag
(``Bezier::setPointBroken``). The per-shape attributes are knobs of the
item: ``activated``, ``opacity``, ``feather`` (a distance in pixels),
``featherFallOff`` (the exponent of the fall-off), ``featherFallOffCurve``
(its profile: linear, ease in, ease out, smooth, or Natron 2.5's),
``operator``, ``color``, the lifetime, and a transform
with ``translate``, ``rotate``, ``scale``, ``uniform``, ``skewx``,
``skewy``, ``skewOrder``, ``center`` and an extra matrix
(``Engine/RotoContextPrivate.h``). Every shape has its own optional
transform, but layers have no parameters, so no transform, and no change is
planned there. Keys belong to the shape: ``Bezier::setKeyframe`` keys every
control and feather point, but the point setters follow the context's
auto-key and ripple-edit modes, and every setter must run on the main thread.
While the node renders, edits go to a second set of curves that is copied to
the render curves once the render ends. Item names are unique in the whole
context. Natron 2.6 motion blurs each shape with its own parameters (below),
or, in the node's Global mode, all its shapes together with the node's (the paint
strokes and the background stay at the frame).
The Python API exposes the same model to scripts: :ref:`Roto` creates
shapes and layers and finds items by name, :ref:`Layer` holds items, and
:ref:`BezierCurve` sets a point and its absolute handles at a time
(``setPointAtIndex(index, time, x, y, lx, ly, rx, ry)``), reads key times
and interpolations, and gives the attributes as parameters. Python is not
available to an OpenFX plug-in.

**Nuke.** Foundry Nuke has two interfaces to its roto data. Its Python
API, ``nuke.rotopaint`` (`Python developer guide, RotoPaint
<https://learn.foundry.com/nuke/developers/latest/pythondevguide/rotopaint.html>`__,
`module reference
<https://learn.foundry.com/nuke/developers/latest/pythondevguide/_autosummary/nuke.rotopaint.html>`__),
reaches the tree of a Roto node through its ``curves`` knob, which "holds the
tree of paint elements (Layers, Shapes and Strokes)", with paths such as
``'Layer1/Brush1'``. A ``Shape`` is a list of ``ShapeControlPoint`` objects,
each with a ``center``, a ``leftTangent`` and a ``rightTangent``, and a
``featherCenter`` with its own two tangents. The documentation gives the
tangents and the feather point as offsets: ``leftTangent`` holds "the left
tangent offsets, relative to the center point", and ``featherCenter`` "the
feather point offsets, relative to the center point", while its feather
tangents are relative to the feather point. In this API, keys
belong to each control point: ``addPositionKey(time, …)`` "adds a new key to
the control point's timeline". Black-box tests of the Python API, where its
documentation is silent, show that names are unique in the whole node (a
second shape ``A`` in another layer became ``A1``) and that elements have no
identifier attribute.

Its C++ SDK, the NDK (`NDK reference
<https://learn.foundry.com/nuke/developers/>`__), documents no API for roto
shapes in its developer guide, but ships the headers ``CurveKnobI.h``,
``ElementI.h`` and ``CurveI.h``. In them, ``CurveKnobI`` has
``rootElement()``, ``toElement(const char* curvePath)``, ``addElement``,
``removeElement`` and a ``beginUndo``/``endUndo`` bracket; ``ElementI`` has
children, a name and its own transform with keys (``ElementTransformI``);
and ``CurveI``, a Bézier, B-spline or other curve, has setters that write
"all the control points of the curve at the given context, including tangent
points if any", so that in this interface keys belong to the whole curve.
The headers do not say how a plug-in reaches another node's curve knob.

Nuke also gives every shape and every layer an optional transform of its
own: its Roto node's Transform tab applies a translation, rotation, scale,
skew, pivot and extra matrix to the selected shape or layer
(`Roto node reference <https://learn.foundry.com/nuke/content/reference_guide/draw_nodes/roto.html>`__); the Python API has
``Shape.getTransform()`` and ``Layer.getTransform()``, and the NDK's
``ElementI`` gives each element a transform with its own keys. The black-box
tests confirm that every element, layers included, has its own keyable
transform, each channel an animated curve; that the layer's matrix is kept
apart from its shapes'; and that the transforms are kept apart from the
points, which ``evaluate()`` returns unchanged. With a translation of
(10, 20) and a rotation of 90°, a shape's matrix is the translation times a
counter-clockwise rotation, the order Natron uses; scale, skew and a moved
pivot were not tested.

The table compares the roto APIs of the hosts whose documentation describes
one. Each cell states only what the documentation linked below says, or
Natron's sources for Natron, and "not documented" where it is silent.

.. list-table:: Roto APIs of known hosts
   :header-rows: 1
   :widths: 11 17 18 15 12 14 13

   * - Host
     - API and access
     - Model
     - Keys
     - Tangents
     - Feather
     - Transforms
   * - Natron
     - Python, in the application; C++ engine
     - context > layer > Bézier shape or paint stroke > control point and
       feather point
     - per shape (``setKeyframe``); the point setters follow auto-key
     - absolute positions
     - per point, and per shape (a distance in pixels)
     - per shape; none on layers
   * - Nuke
     - Python ``nuke.rotopaint``, in the application; NDK headers
     - ``curves`` knob > layer > shape or stroke > control point
     - per control point in Python (``addPositionKey``); per curve in the
       NDK's ``CurveI.h``
     - offsets "relative to the center point"
     - per point (offsets) and per shape
     - per shape and per layer
   * - Silhouette
     - Python ``fx``, in the application
     - layer > shape (Bézier, B-spline, X-spline) > path of point tuples
     - per shape (``setPath(path, frame)``)
     - not documented
     - per point, or legacy
     - per layer, with a corner pin to trackers
   * - Mocha Pro
     - Python ``mocha``, in the application or an external interpreter
     - layer or group > contour > control point
     - per control point (``set_point_data``)
     - "relative coordinates"
     - per point, a scalar width (``edge_width``)
     - per layer (track matrix)
   * - After Effects
     - C AEGP suites, for AEGP plug-ins; effects read paths
     - layer > mask > outline of vertices
     - per stream (the outline stream)
     - not documented
     - per mask, and feather points placed along segments
     - none per mask
   * - Fusion
     - FusionScript (Lua, Python), in the application or external
     - ``PolylineMask`` tool
     - per input (animation modifiers)
     - not documented
     - not documented
     - not documented
   * - Blender
     - Python ``bpy``, in the application
     - mask > layer > spline > point
     - per layer (a shape key holds all its points at a frame)
     - not documented
     - a weight per point, and feather points along segments
       (``feather_points``); fall-off per layer
     - none; points can be parented to a track

The sources are: for Silhouette, the `Scripting Guide
<https://documentation.borisfx.com/wiki/sfx/index.php?title=Scripting_Guide>`__
and its `Layer <https://documentation.borisfx.com/wiki/sfx/index.php?title=Layer>`__,
`Shape <https://documentation.borisfx.com/wiki/sfx/index.php?title=Shape>`__ and
`ShapePath <https://documentation.borisfx.com/wiki/sfx/index.php?title=ShapePath>`__
pages; for Mocha Pro, the `Python guide
<https://borisfx.com/documentation/mocha/2026.5.0/python-guide/>`__, the
`Python reference
<https://borisfx.com/documentation/mocha/2026.5.0/python-reference/>`__ and
its `BezierControlPoint
<https://borisfx.com/documentation/mocha/2026.5.0/python-reference/mocha/project/BezierControlPoint.html>`__
and `BezierControlPointData
<https://borisfx.com/documentation/mocha/2026.5.0/python-reference/mocha/project/BezierControlPointData.html>`__
pages, where the handles are "relative coordinates"; for
After Effects, the SDK's `AEGP suites
<https://ae-plugins.docsforadobe.dev/aegps/aegp-suites/>`__ and `Working with
paths <https://ae-plugins.docsforadobe.dev/effect-details/working-with-paths/>`__;
for Fusion, the `Fusion 8 Scripting Guide
<https://documents.blackmagicdesign.com/UserManuals/Fusion8_Scripting_Guide.pdf>`__;
for Blender, whose reference pages are generated from its open-source code,
the mask definitions `rna_mask.cc
<https://github.com/blender/blender/blob/main/source/blender/makesrna/intern/rna_mask.cc>`__
and `DNA_mask_types.h
<https://github.com/blender/blender/blob/main/source/blender/makesdna/DNA_mask_types.h>`__.
No public roto or mask API was found in the documentation of Autodesk Flame.
DaVinci Resolve's scripting documentation, which ships with it (the
``README.md`` and ``DaVinciResolveScript.pyi`` of its ``Developer/Scripting``
folder), documents no API for mask shapes of its own: a timeline item can
only create or regenerate a Magic Mask (``CreateMagicMask``). The API reaches
Fusion through ``Fusion()``, the "Starting point for Fusion scripts", and the
Fusion compositions of its timeline items through ``GetFusionCompByIndex``, so
the Fusion row applies to Resolve's Fusion page too.

Where the documentation describes the model, it is an ordered tree or list
of shapes, Bézier-like points with two handles, and keys. The APIs differ on
whether keys belong to the shape, to the layer or to each point, on whether
handles are absolute or relative, and on how feather is stored. The suite
takes keys per shape, relative handles and per-point feather offsets, and lets
a host without per-point feather say so.

Part 2: the proposal
--------------------

Summary
~~~~~~~

Add an optional host suite, ``OfxRotoSuiteV1`` in a new header
``ofxRoto.h``, that lets an image effect create, read and animate the layers
and Bézier shapes of a roto node connected to one of its input clips, inside
edit blocks that the host undoes as one step.

Motivation
~~~~~~~~~~

A plug-in that makes roto shapes, from segmentation masks, trackers or
optical flow, has no way to hand them to an OpenFX host, so it renders a
matte the artist cannot edit, or writes a script per host. The documented
roto models of the major hosts agree on layers, Bézier shapes with tangent
handles, feather and keys, so a common API is within reach.

Problem
~~~~~~~

OpenFX already has animated parameters and curves, but none of them can hold
the host's roto shapes:

- **Parametric parameters are one-dimensional functions.** A parametric
  parameter has a fixed number of curves that map a position to a value:
  ``parametricParamGetValue(param, curveIndex, time, parametricPosition,
  &returnValue)`` (``ofxParametricParam.h``, 1.5.1 and ``main``). That is a
  lookup curve, not a closed curve in the image plane, and the host neither
  draws it over the image nor rasterizes it.
- **Ordinary parameters are fixed when the plug-in is described.**
  ``paramDefine`` "does not actually create a parameter, it only says that one
  should exist in any subsequent instances" (``ofxParam.h``, 1.5.1 and
  ``main``), so the number of point parameters cannot follow the number of
  parts in a shot, and the curves would live in the plug-in, not in the
  host's roto tool.
- **Nothing gives a handle to the host's roto data.**
  ``kOfxImageClipPropIsMask`` "acts as a hint to hosts indicating that they
  could feed the effect from a rotoshape (or similar) rather than an
  'ordinary' clip" (``ofxImageEffect.h``, 1.5.1 and ``main``), but it gives the
  plug-in only pixels.

Impact
~~~~~~

This is a new feature, with no compatibility impact: a new optional suite in
a new header, with new clip, host and item properties. No existing suite,
structure or property changes, so the ABI of OpenFX is unchanged. The header
is pure C, and a plug-in built against it still loads on OpenFX 1.4 hosts,
provided that it sets ``kOfxRotoClipPropIsTarget`` only on a host that has
the suite (below).

Hosts and plug-ins negotiate it in the usual way. The plug-in calls
``fetchSuite(host, kOfxRotoSuite, 1)`` in ``kOfxActionLoad``, which returns
"NULL if the API is unknown (either the api or the version requested)"
(``ofxCore.h``, 1.5.1 and ``main``), and reads the host's capabilities from
the host descriptor. Then:

- **The host implements it and the plug-in does not:** nothing changes. The
  host never gives a context, since only a clip that the plug-in declares as
  a roto target gets one.
- **The plug-in implements it and the host does not:** ``fetchSuite`` returns
  ``NULL``. The plug-in then does not set ``kOfxRotoClipPropIsTarget``: a host
  without the suite does not know the property, so setting it fails, the
  Support library's ``propSetInt`` throws by default, and the plug-in's
  describe-in-context action fails, so the host does not offer the plug-in in
  that context. The plug-in keeps the shapes in a parameter of its own, for
  example a ``kOfxParamTypeCustom`` parameter holding the serialized shapes
  and their keys, renders their matte as its output, and may export them as a
  script that the host can import. It hides its "create in the Roto node"
  controls; if the user reaches one anyway, it posts a message and returns
  ``kOfxStatErrMissingHostFeature``, whose definition asks plug-ins to "post
  an appropriate error message stating what they are missing" (``ofxCore.h``,
  1.5.1 and ``main``). How much of the workflow survives depends on the host.
  Tracking from a button needs images fetched in
  ``kOfxActionInstanceChanged``; on a host where those are unreliable, such as
  DaVinci Resolve, whose images fetched there have the right bounds but not
  the right content, the fallback can only render the matte of shapes it
  already has. On a host without overlays, such as VEGAS Pro, it cannot show
  or edit the shapes either, and is render-only.
- **Both implement it, but the host lacks a capability:** per-point feather,
  layer transforms, an extra matrix or motion blur. The host properties say
  so, and the plug-in adapts, for example by using a uniform feather.

Documentation Impact
~~~~~~~~~~~~~~~~~~~~

A new reference page for the suite in the OpenFX documentation, next to the
other suites' pages, written once the suite is final, with the header's
Doxygen comments, a programming-guide page on roto targets and edit blocks,
the new properties in the property reference, and a release note. The
NatronGitHub fork's Support library gets C++ wrappers, ``OFX::RotoContext``
and ``OFX::RotoItem``, a subclass of ``OFX::ParamSet`` so that its typed
accessors, such as ``fetchDoubleParam("feather")``, work on items with no new
code; like any shared helper, they land in the openfx repository first.

For testing without Natron, openfx's Python host (``python -m
ofxhost.hostdemo``) gets an in-memory ``OfxRotoSuiteV1`` behind a flag, with
no rasterization, so that a plug-in repository's CI can test the suite path:
calls in the allowed actions, balanced edit blocks, points and keys that
read back as written, and the error codes; the same host without the flag
tests the fallback. Natron gets a test switch, the environment variable
``NATRON_OFX_DISABLE_ROTO_SUITE=1``, under which ``fetchSuite`` returns
``NULL`` and the roto host properties and ``kOfxRotoClipPropIsTarget`` are
absent, as on a host without the suite.

Stakeholders
~~~~~~~~~~~~

Plug-ins that generate or track mattes as shapes (machine-learning
segmentation, trackers, shape interpolation tools), and compositing hosts
with a roto tool. Plug-ins that only read a matte, such as a keyer's garbage
matte, need nothing new: a mask clip already does it.

Discussion
~~~~~~~~~~

The NatronGitHub fork of OpenFX ships the suite first, as
``include/ofxRoto.h`` with these neutral names, and Natron implements it. The
header waits until the names of Natron 2.6's roto motion-blur parameters are
final, since the suite recommends them. Proposing it upstream
before a Natron release ships it keeps the risk small that upstream adopts a
suite of the same name with other strings or semantics; the fork would then
have to carry both. The specification below is what the fork ships. The
template's acceptance requirements would be met with Natron as the host and
the tracking plug-in as the plug-in, both for the working code and in the
subcommittee of at least one host and one plug-in vendor.

Specification of OfxRotoSuiteV1
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The header
""""""""""

Every function returns an ``OfxStatus``, handles are opaque pointers, outputs
come last, and counts use the two-call pattern of the existing suites. Key
counts are ``unsigned int``, as in ``paramGetNumKeys``.

.. code-block:: c

   #define kOfxRotoSuite "OfxRotoSuite"

   typedef struct OfxRotoContextStruct *OfxRotoContextHandle;
   typedef struct OfxRotoItemStruct    *OfxRotoItemHandle;

   typedef struct OfxRotoPoint {
     OfxPointD point;  /* control point: its position P_i;
                          feather point: offset from P_i */
     OfxPointD left;   /* control point: incoming handle, offset from P_i;
                          feather point: added to the control point's left
                          offset, from the feather point */
     OfxPointD right;  /* control point: outgoing handle, offset from P_i;
                          feather point: added to the control point's right
                          offset, from the feather point */
   } OfxRotoPoint;

   typedef struct OfxRotoSuiteV1 {
     /* the context */
     OfxStatus (*contextGetFromClip)(OfxImageClipHandle clip, OfxRotoContextHandle *context);
     OfxStatus (*contextGetRootLayer)(OfxRotoContextHandle context, OfxRotoItemHandle *rootLayer);
     OfxStatus (*contextFindItem)(OfxRotoContextHandle context, const char *path,
                                  OfxRotoItemHandle *item);
     OfxStatus (*contextEditBegin)(OfxRotoContextHandle context, const char *undoLabel);
     OfxStatus (*contextEditEnd)(OfxRotoContextHandle context);

     /* items and the tree */
     OfxStatus (*itemGetPropertySet)(OfxRotoItemHandle item, OfxPropertySetHandle *propertySet);
     OfxStatus (*itemGetParamSet)(OfxRotoItemHandle item, OfxParamSetHandle *paramSet);
     OfxStatus (*itemGetParent)(OfxRotoItemHandle item, OfxRotoItemHandle *parentLayer);
     OfxStatus (*itemSetLabel)(OfxRotoItemHandle item, const char *label);
     OfxStatus (*layerGetNumChildren)(OfxRotoItemHandle layer, int *count);
     OfxStatus (*layerGetChild)(OfxRotoItemHandle layer, int index, OfxRotoItemHandle *child);
     OfxStatus (*itemCreate)(OfxRotoItemHandle parentLayer, const char *itemType, int index,
                             const char *name, OfxRotoItemHandle *item);
     OfxStatus (*itemDelete)(OfxRotoItemHandle item);
     OfxStatus (*itemMove)(OfxRotoItemHandle item, OfxRotoItemHandle newParentLayer, int index);
     OfxStatus (*itemGetTransformAtTime)(OfxRotoItemHandle item, OfxTime time, double matrix[9]);

     /* the extra matrix of a Bezier shape, and its keys */
     OfxStatus (*itemGetExtraMatrixAtTime)(OfxRotoItemHandle shape, OfxTime time, double matrix[9]);
     OfxStatus (*itemSetExtraMatrixAtTime)(OfxRotoItemHandle shape, OfxTime time,
                                           const double matrix[9]);
     OfxStatus (*itemGetExtraMatrixNumKeys)(OfxRotoItemHandle shape, unsigned int *count);
     OfxStatus (*itemGetExtraMatrixKeyTime)(OfxRotoItemHandle shape, unsigned int nthKey,
                                            OfxTime *time);
     OfxStatus (*itemDeleteExtraMatrixKey)(OfxRotoItemHandle shape, OfxTime time);

     /* Bezier geometry */
     OfxStatus (*bezierGetNumPoints)(OfxRotoItemHandle shape, int *count);
     OfxStatus (*bezierGetPointsAtTime)(OfxRotoItemHandle shape, OfxTime time, int count,
                                        OfxRotoPoint *points, OfxRotoPoint *featherPoints);
     OfxStatus (*bezierSetPointsAtTime)(OfxRotoItemHandle shape, OfxTime time, int count,
                                        const OfxRotoPoint *points,
                                        const OfxRotoPoint *featherPoints);
     OfxStatus (*bezierInsertPoint)(OfxRotoItemHandle shape, int segment, double u);
     OfxStatus (*bezierRemovePoint)(OfxRotoItemHandle shape, int index);

     /* Bezier shape keys */
     OfxStatus (*bezierGetNumKeys)(OfxRotoItemHandle shape, unsigned int *count);
     OfxStatus (*bezierGetKeyTime)(OfxRotoItemHandle shape, unsigned int nthKey, OfxTime *time);
     OfxStatus (*bezierDeleteKey)(OfxRotoItemHandle shape, OfxTime time);
     OfxStatus (*bezierGetKeyInterpolation)(OfxRotoItemHandle shape, OfxTime time,
                                            const char **interpolation);
     OfxStatus (*bezierSetKeyInterpolation)(OfxRotoItemHandle shape, OfxTime time,
                                            const char *interpolation);
   } OfxRotoSuiteV1;

The header also defines these names. Strings are the macro name without its
leading ``k``, as elsewhere in OpenFX.

- Item types: ``kOfxRotoItemTypeLayer``, ``kOfxRotoItemTypeBezier`` (a
  closed cubic Bézier shape) and ``kOfxRotoItemTypeOpenBezier`` (an open one,
  drawn as a stroke by hosts that support it). The object type of an item is
  ``kOfxTypeRotoItem``.
- Clip descriptor property: ``kOfxRotoClipPropIsTarget`` (int ×1, read/write
  on the descriptor and read only on the instance, default 0): when 1, the
  host gives the roto context of the node connected to this clip.
- Host properties, all read only: ``kOfxRotoHostPropItemTypes`` (string ×N,
  the types that ``itemCreate`` accepts, at least the layer and the closed
  Bézier); ``kOfxRotoHostPropSupportsFeatherPoints`` (int, 1 if the host
  stores a 2D feather point and its two handles per control point, and
  returns them as written, within rounding; a host whose feather is a scalar
  per point or lies along segments gives 0);
  ``kOfxRotoHostPropKeyInterpolations`` (string ×N, the values that
  ``bezierSetKeyInterpolation`` accepts);
  ``kOfxRotoHostPropSupportsLayerTransforms`` (int, 1 if layers have a
  writable transform; Natron 2.6 gives 0);
  ``kOfxRotoHostPropSupportsMotionBlur`` (int, 1 if the host motion-blurs
  roto shapes from their keys);
  ``kOfxRotoHostPropSupportsExtraMatrix`` (int, 1 if Bézier shapes have an
  extra matrix; layers: see ``kOfxRotoHostPropSupportsLayerTransforms``).
- Item properties, all read only: ``kOfxPropType`` (``kOfxTypeRotoItem``),
  ``kOfxRotoItemPropType`` (string ×1, the item type), ``kOfxPropName``
  (the name, unique in the context), ``kOfxRotoItemPropPath`` (string ×1),
  ``kOfxPropLabel`` (which ``itemSetLabel`` changes),
  ``kOfxRotoItemPropLocked`` (int ×1, 1 if the user locked the item) and
  ``kOfxRotoItemPropParamNames`` (string ×N, the names of the item's
  parameters, which the parameter suite cannot enumerate).
- Key interpolations: the ``kOfxParamInterpType…`` strings that upstream
  ``main`` added to ``ofxParam.h`` after 1.5.1,
  ``kOfxParamInterpTypeConstantStep``, ``kOfxParamInterpTypeLinear`` and
  ``kOfxParamInterpTypeSmooth`` ("some kind of smooth (bezier, hermite,
  cardinal, etc) interpolation", ``ofxParam.h``, ``main``), repeated in
  ``ofxRoto.h`` under ``#ifndef`` guards so that a plug-in can build against
  the 1.5.1 headers.

The object model
""""""""""""""""

The context is a tree. Its root is a layer that the host creates with the
context and that cannot be deleted. A layer holds an ordered list of child
items, layers or shapes, in drawing order: child 0 at the bottom. Each item
has a name, unique within the context, as in both Natron and Nuke, and a
path, the names from the root down separated by ``/``, the root's own name
left out. A host may report other items, such as paint strokes, with
its own type strings: a plug-in sees their name, path and parameters, and the
geometry functions reject them.

A Bézier shape that has been written has :math:`N \ge 2` control points
:math:`P_0, \dots, P_{N-1}` (a new one has none until its first write). Point
:math:`i` has tangent handles at :math:`P_i + l_i` and :math:`P_i + r_i`,
where the offsets :math:`l_i` and :math:`r_i` are the ``left`` and ``right``
fields. Segment :math:`i` goes from :math:`P_i` to :math:`P_{i+1}`, with
indices modulo :math:`N` for a closed shape, and is the cubic Bézier curve

.. math::

   B_i(u) = (1-u)^3 P_i + 3(1-u)^2 u\,(P_i + r_i)
            + 3(1-u)u^2\,(P_{i+1} + l_{i+1}) + u^3 P_{i+1},
   \qquad u \in [0, 1].

A closed shape has :math:`N` segments and an open one :math:`N-1`. Each
control point has a feather point, all of whose fields are offsets: the
feather point lies at :math:`F_i = P_i + \varphi_i`, and its handles at
:math:`F_i + l_i + \lambda_i` and :math:`F_i + r_i + \rho_i`, where
:math:`\varphi_i`, :math:`\lambda_i` and :math:`\rho_i` are its ``point``,
``left`` and ``right``. A feather point of zeros makes the feather curve the
shape's curve.

A point whose handles are at offsets :math:`a` and :math:`b` from it is
*smooth* when they point in opposite directions, whatever their lengths, to
within rounding:

.. math::

   |a_x b_y - a_y b_x| \le 10^{-9}\,\lVert a \rVert\,\lVert b \rVert
   \quad\text{and}\quad a \cdot b < 0,

and a *cusp* otherwise; a point with a zero handle is a cusp, on purpose.
For a control point, :math:`a = l_i` and
:math:`b = r_i`; for its feather point, :math:`a = l_i + \lambda_i` and
:math:`b = r_i + \rho_i`. The host renders and returns the offsets as
written, within rounding, so a cusp stays a cusp. Natron keeps one broken
flag per point, which is not animated, and realigns the handles of a point
that is not broken. Its implementation of the suite therefore marks a point,
or its feather point, broken (``setPointBroken``) when it is a cusp at any
key, and a write never clears the flag.
The host draws the feather between the shape's curve and the feather curve,
pushed outwards by the shape's uniform feather distance; with zero offsets and
a distance of 0, the shape has a hard edge. A plug-in can then feather a shape
in either of two ways: a uniform distance with zero offsets, keeping the inner
sides inside the neighbours, which is the common case (Bratt 2011, §10.1,
p. 115) and works on every host; or a distance of 0 with offsets on the outer
stretch only, which needs ``kOfxRotoHostPropSupportsFeatherPoints``. The
profile of the fall-off is the host's.

Each item has an ``OfxParamSetHandle``, used with the existing parameter
suite, which gives the attributes keys and interpolation with no new
function. Its parameters are valid as long as the item handle, carry the
instance properties that ``ofxParam.h`` defines for their type, read only (so
that the Support library's property validation accepts them), and belong to
the current edit block when written; ``paramEditBegin`` on them returns
``kOfxStatErrUnsupported``, and writes to them send no
``kOfxActionInstanceChanged`` to the plug-in. The suite names the parameters
a host provides when it has the attribute, with Natron's names:

.. list-table::
   :header-rows: 1
   :widths: 25 25 50

   * - Name
     - Type
     - Meaning
   * - ``activated``
     - boolean; a plug-in checks its ``kOfxParamPropAnimates`` before keying
       it
     - the shape is drawn at this time; how a plug-in hides a shape
   * - ``opacity``
     - double, 0 to 1
     - the shape's opacity
   * - ``feather``
     - double, canonical units
     - the uniform feather distance; negative inside the shape. Natron's
       knob is in pixels, and its implementation converts
   * - ``featherFallOff``
     - double
     - the exponent of the fall-off
   * - ``featherFallOffCurve``
     - choice
     - the profile of the fall-off, raised to that exponent; its options are
       the host's
   * - ``inverted``
     - boolean
     - the shape's matte is inverted; absent in Natron 2.6
   * - ``operator``
     - choice
     - the blending operator; its options are the host's
   * - ``color``
     - RGB
     - the shape's colour

The motion-blur settings are parameters of the item too, per shape, listed
in ``kOfxRotoItemPropParamNames`` when the host has them, as for the
transform. The recommended names and defaults are those of Natron 2.6:
``motionBlurOn`` (boolean, off), ``motionBlur`` (the samples, 1, displayed
from 0 to 4: the shape is rendered floor(20 × samples) times over the shutter,
or once at the current frame below 0.05; its ``kOfxParamPropMax`` is 100,
its ``kOfxParamPropDisplayMax`` 4), ``motionBlurShutter`` (0.5 frames),
``motionBlurShutterOffset`` (choice: centered, start, end, custom, as in the
Shutter Offset of the OpenFX transforms; centered) and
``motionBlurCustomShutterOffset`` (0). The host computes the blur from the
shape's keys. A host may also have a node-level mode that overrides them with
global settings, as Natron 2.6's Global mode does; the suite reports only the
per-shape parameters.

**The transform.** The suite represents transforms as an optional transform
per shape and per layer. Each item that has one carries it as keyable
parameters in its parameter set, written with ``paramSetValueAtTime`` inside
an edit block like the other attributes, and it maps the item's coordinates
to its parent layer's. The transforms compose down the layer tree, root
first (below). ``kOfxRotoHostPropSupportsLayerTransforms`` says whether
layers have one: 1 in a host such as Nuke, where every shape
and every layer has its own, and 0 in Natron, where only shapes do. Per item,
``kOfxRotoItemPropParamNames`` lists ``translate`` only on items that have a
transform. The parameters have these names:

.. list-table::
   :header-rows: 1
   :widths: 18 37 20 25

   * - Name
     - Type (``kOfxParamPropDoubleType``)
     - Default
     - Meaning
   * - ``translate``
     - double 2D, canonical units (``kOfxParamDoubleTypeXY``)
     - (0, 0)
     - the translation :math:`t`
   * - ``rotate``
     - double, degrees (``kOfxParamDoubleTypeAngle``)
     - 0
     - the rotation :math:`\theta`
   * - ``scale``
     - double 2D (``kOfxParamDoubleTypeScale``)
     - (1, 1)
     - the scale :math:`s`
   * - ``uniform``
     - boolean
     - true
     - the :math:`y` scale follows the :math:`x` scale; set false to write a
       non-uniform scale
   * - ``skewx``, ``skewy``
     - double
     - 0
     - the skews :math:`k_x` and :math:`k_y`
   * - ``skewOrder``
     - choice: 0 XY, 1 YX
     - XY
     - the order of the skews
   * - ``center``
     - double 2D, canonical units (``kOfxParamDoubleTypeXYAbsolute``)
     - host-defined
     - the pivot :math:`c`

They combine as in Natron's ``Transform::matTransformCanonical``, for a point
:math:`p` as a column vector:

.. math::

   M_{\text{item}} = T(c)\,T(t)\,R(\theta)\,K\,S(s)\,T(-c)\,E,
   \quad
   R(\theta) = \begin{pmatrix}\cos\theta & -\sin\theta\\
                              \sin\theta & \cos\theta\end{pmatrix},
   \quad
   K_{XY} = \begin{pmatrix}1 + k_x k_y & k_x\\ k_y & 1\end{pmatrix},
   \quad
   K_{YX} = \begin{pmatrix}1 & k_x\\ k_y & 1 + k_x k_y\end{pmatrix},

where :math:`T` is a translation, :math:`S(s) = \mathrm{diag}(s_x, s_y)`,
:math:`R` is counter-clockwise with :math:`y` up, as both Natron and
Nuke give, and :math:`E` is an extra matrix, the identity by
default, applied to the point first. OpenFX has no 3×3 matrix parameter, so
:math:`E` is not a parameter: a shape's :math:`E` has its own functions
(below), on a host with ``kOfxRotoHostPropSupportsExtraMatrix``. A host that
orders the
components differently converts, or reports its own names. The default of
``center`` is the host's: Nuke's is (0, 0); Natron sets it to the centre of
the shape's bounding box when a shape is finished, which Natron's
implementation of the suite is to do on the shape's first
``bezierSetPointsAtTime``. A plug-in that writes
``center`` therefore writes it after that first write.

**The extra matrix.** ``itemGetExtraMatrixAtTime`` and
``itemSetExtraMatrixAtTime`` read and write a shape's :math:`E` at a time, as
9 doubles in row-major order, like ``itemGetTransformAtTime``. :math:`E`
behaves like a keyable parameter, though it is not listed in
``kOfxRotoItemPropParamNames``: with no key, it has a static value, the
identity by default; after the last key is deleted, its value is the host's
(in Natron, the value the animation had), and a plug-in that wants the
identity back writes it. It may be projective, so that a corner pin or a
planar track drives a shape with a homography without rewriting the point
keys. A write
creates or replaces the key at that time, under the rules of the other
setters.
``itemGetExtraMatrixNumKeys``, ``itemGetExtraMatrixKeyTime`` and
``itemDeleteExtraMatrixKey`` mirror the shape-key functions, so that a
plug-in that re-tracks a range can delete the keys it wrote before; deleting
where there is no key returns ``kOfxStatErrBadIndex``. A host that keys the
nine coefficients separately reports the union of their key times. Between
keys, the host interpolates :math:`E` as it does its parameters, coefficient
by coefficient in Natron, so a plug-in writes :math:`E` normalized, with
:math:`E_{33} = 1` where it is not zero. On a layer, on an item that
is not a Bézier, or on a host without
``kOfxRotoHostPropSupportsExtraMatrix``, the five functions return
``kOfxStatErrUnsupported``. SupportExt's ``OFX::Matrix3x3`` and
``setHomographyFromFourPoints`` (``ofxsMatrix2D.h``) compute such a matrix
from four tracked corners.

**The composed transform.** ``itemGetTransformAtTime`` returns, as 9 doubles
in row-major order, the matrix :math:`M = M_{\text{root}} \cdots
M_{\text{layer}}\,M_{\text{item}}` that maps the item's own coordinates, in
which its points are read and written, to the canonical coordinates of the
context. Positions and offsets map differently. A plug-in converts the six
fields of a control point and its feather point to absolute positions
(:math:`P_i`, :math:`P_i + l_i`, :math:`P_i + r_i`, :math:`F_i`,
:math:`F_i + l_i + \lambda_i`, :math:`F_i + r_i + \rho_i`), maps each as
:math:`(x, y, 1)^T` by :math:`M`, dividing by the third homogeneous component
(1 when :math:`M` is affine), and converts back with the same definitions. It
maps by :math:`M^{-1}` the same way before it writes. For an affine
:math:`M`, this maps positions by :math:`M` and offsets by its linear part
only.

The rules
"""""""""

**Handles.** Context and item handles are valid only for the action in which
they were obtained, like image handles: an "image handle is only valid for the
duration of the action clipGetImage is called in" (``ofxImageEffect.h``, 1.5.1
and ``main``). A plug-in that needs a shape again later keeps its path. A path
changes when the user renames a shape or a layer, and a copied Roto node has
paths that name another node's shapes, so the plug-in checks that each
remembered path exists, in the context it expects, and asks the user when it
does not.

**The target.** ``contextGetFromClip`` returns the context of the node
connected to a clip declared with ``kOfxRotoClipPropIsTarget``, or
``kOfxStatFailed`` when there is none, and ``kOfxStatErrValue`` when the clip
is not declared. Whether it looks through pass-through nodes, such as
Natron's Dot, is the host's choice; it never looks through the plug-in. A
roto-target clip is usually also an optional mask clip, so that the plug-in
reads the matte from it. ``contextGetFromClip`` follows the node graph, not
the host's mask toggle: in Natron, a disabled mask input reports its clip as
not connected, but the plug-in can still edit the shapes of the Roto node
connected to it. A plug-in should not name it ``Roto``, the clip name
through which Natron's bundled Roto plug-in receives its shapes.

**The tree.** ``itemCreate`` creates an item of a listed type as child
``index`` of a layer (``-1`` on top). The host makes the requested name unique
and valid, and the plug-in reads the name it got. A new item is not selected
in the host's interface, so that the selected-item controls do not overwrite
it. A new Bézier has no points: its first ``bezierSetPointsAtTime`` sets
:math:`N`. ``itemDelete`` deletes an item and its children; ``itemMove`` moves
or reorders an item, and moving a layer into itself fails. ``itemGetParent``
on the root layer returns ``kOfxStatOK`` and ``NULL``; ``contextFindItem``
with the empty path returns the root layer; ``bezierGetNumPoints`` returns 0
before the first write.

**Keys.** ``bezierSetPointsAtTime(shape, t, …)`` writes all the points of the
shape, and optionally its feather points, and creates or replaces the shape
key at :math:`t`, and nothing else: auto-key, ripple edit, feather link and
similar modes do not apply. This is how Natron keys shapes, how Nuke's NDK
writes a curve, and how roto artists work: changing one point creates one key
for the whole spline (Bratt 2011, ch. 9, p. 104). When ``featherPoints`` is
``NULL``, each feather point keeps its offsets as interpolated at :math:`t`,
so that re-tracking keeps the feather an artist drew; a new shape gets zero
offsets. ``bezierGetPointsAtTime`` likewise skips the feather points when
``featherPoints`` is ``NULL``. The number of points is
the same at every key; ``bezierInsertPoint`` adds one at every key without
changing the curve (de Casteljau subdivision), and ``bezierRemovePoint``
removes one. ``bezierGetNumKeys``, ``bezierGetKeyTime`` and
``bezierDeleteKey`` mirror ``paramGetNumKeys``, ``paramGetKeyTime`` and
``paramDeleteKey``; deleting where there is no key returns
``kOfxStatErrBadIndex``, as ``paramDeleteKey`` does. A host reports a key
type outside the three as ``kOfxParamInterpTypeSmooth``. A host whose keys
belong to points reports a shape's key times as the union of its points' key
times; there, ``bezierSetKeyInterpolation`` sets every point's key at
:math:`t`, and ``bezierGetKeyInterpolation`` reports
``kOfxParamInterpTypeSmooth`` when they differ. A host whose keys belong to a
group of shapes, such as a layer, may add keys to the other shapes of the
group at their interpolated values, so a plug-in reads the key list back
after writing. The book's hold,
linear and ease types map to the three, and it recommends linear (Bratt 2011,
§9.1, pp. 105–106).

**Edit blocks.** ``contextEditBegin(context, undoLabel)`` and
``contextEditEnd(context)`` bracket a series of changes, including the writes
to the items' parameters. The host records them as one undo entry labelled
``undoLabel``, if it has undo, and re-renders the nodes that depend on the
context once, after the block. Blocks are counted per context and nest; a call
outside any block is its own block, and a block left open at the end of its
action is closed by the host. Tree changes (``itemCreate``, ``itemDelete``,
``itemMove``) are allowed inside a block, under the same rules as point
writes. The bracket is independent of ``paramEditBegin``, which "is used to
indicate the start of a set of a parameter changes that should be considered
part of a single undo/redo block" (``ofxParam.h``, 1.5.1 and ``main``) on the
plug-in's own parameters. A host should record a roto edit block and a
``paramEditBegin`` block that overlaps it as one undo entry where its undo
system allows it. A plug-in does not rely on that: it keeps its own parameter
edits outside the roto edit block, so that each undo entry is right on its
own. While a block is open, the host keeps the user from editing the context,
deleting its node or reconnecting the roto-target clip, since its event loop
may run during the action, for a progress bar. If it cannot, later calls on a
deleted item return ``kOfxStatErrBadHandle``.

.. mermaid::
   :alt: The user presses Track forward. The host calls
         kOfxActionInstanceChanged on the main thread. The plug-in gets the
         context from its roto-target clip and opens an edit block, and the
         host locks the context. For each frame, the plug-in reads the
         points, fetches the flow and mask images, carries the points on its
         worker threads, and writes the shapes at the next frame, which the
         host keys without re-rendering. At the end of the block, the host
         makes one undo entry, unlocks the context and re-renders once.
   :caption: One tracking run, from a button press.

   sequenceDiagram
       participant U as User
       participant H as Host
       participant P as Plug-in
       participant W as Plug-in threads
       U->>H: presses "Track forward"
       H->>P: kOfxActionInstanceChanged (main thread)
       P->>H: contextGetFromClip, contextEditBegin
       Note over H: locks the context against user edits
       loop each frame t
           P->>H: bezierGetPointsAtTime(t), clipGetImage(Motion, t)
           P->>W: carry the points by the flow
           W-->>P: points at t+1, flagged points
           P->>H: bezierSetPointsAtTime(t+1)
       end
       P->>H: contextEditEnd
       Note over H: one undo entry, unlock, one re-render

**Actions and threads.** The parameter suite says that "paramSetValue should
only be called from within a ::kOfxActionInstanceChanged or interact action"
(``ofxParam.h``, 1.5.1 and ``main``). The suite makes this stricter and gives
it an error code: every function that changes the context,
``contextEditBegin``, ``contextEditEnd`` and ``itemSetLabel`` included, and
the setters of an item's parameters, may be called only from
``kOfxActionInstanceChanged`` and from the pen and key interact actions, on
the thread of that action. A host may refuse them elsewhere, the render
actions included, and off its main thread, by returning ``kOfxStatFailed``.
The getters may be called from any action, render threads included. The host
then locks as the OpenFX reference documentation describes for parameters:
"the host may need to perform locking on the various function calls over the
API", and the locking should "be fine grained at the level of individual
function calls" (``ofxThreadSafety.rst``, 1.5.1 and ``main``). Per-call
locking is not enough for the third rule of "What a read sees" below: the host
also keeps an open block's writes from render threads, without blocking them:
a render thread reads the state from before the block. Natron calls
``kOfxActionInstanceChanged``, a button press included, and the interact
actions on its main thread; a parameter value set on another thread has its
change handled later on the main thread. A plug-in may spread pure computation
over its own threads or the multi-thread suite, but its suite calls stay on
the action's thread.

**What a read sees.** Three rules:

#. On the thread that edits, a getter sees every write made so far, inside an
   open block too.
#. Images fetched through the roto-target clip, or downstream of the Roto
   node, may show the shapes from before the open block until it closes. A
   plug-in that needs its uncommitted shapes as pixels rasterizes them itself
   from the points, with its own code: SupportExt has no Bézier rasterizer
   today.
#. On a render thread, a getter sees the state from before a block or after
   it, never part of it; this includes items created, deleted or moved in the
   block. It should also see the same state as the images that
   the same render fetched through the roto-target clip, but a host without a
   per-render snapshot, such as Natron, need not promise this.

**Synchronous runs.** Version 1 is synchronous: a plug-in tracks a range in
one action, with the progress suite, whose ``progressUpdate`` returns
``kOfxStatReplyNo`` when the user aborts. On abort, it closes its block, so
that what it tracked is one undo step. If a run is too long for the host, it
tracks in chunks, one block per chunk.

**Coordinates, time and views.** Points are in the item's own coordinates,
which :math:`M` maps to canonical coordinates; with the default identity
transform, they are canonical. A plug-in that finds parts in a mask converts
pixels with the formulas of the OpenFX coordinate-system page
(``ofxCoordSystem.rst``, 1.5.1 and ``main``),
:math:`X_c = X_p \cdot \mathrm{PAR} / S_X` and
:math:`Y_c = Y_p / (S_Y F_S)`, where :math:`\mathrm{PAR}` is the image's pixel
aspect ratio, :math:`(S_X, S_Y)` the render scale and :math:`F_S` the field
scale. The formula maps pixel corners: for the centre of pixel
:math:`X_p`, use :math:`X_p + 0.5`, as SupportExt's
``OFX::Coords::toCanonical`` and ``toCanonicalSub`` (``ofxsCoords.h``) do.
Motion vectors convert with the same factors and no offset. Times are OpenFX
times, in frames. Version 1 has one set of points per shape, shared by
all views: a host whose shapes differ per view applies the writes to the main
view, or to all views if the shape is not split, and the getters return the
main view's points.

**User edits.** The suite does not notify the plug-in of the artist's edits.
A host may send ``kOfxActionInstanceChanged`` with ``kOfxTypeClip`` and
``kOfxChangeUserEdited`` for a clip declared with
``kOfxRotoClipPropIsTarget`` after the user has edited the context, never for
another clip and never for the plug-in's own edit blocks; a plug-in does not
rely on it. To detect a changed matte, a plug-in compares the
``kOfxImagePropUniqueIdentifier`` of the images it fetches through the
roto-target clip: "If a user connects a different clip to the analysed
input, or the image has changed in some way then the plugin can detect this
via an identifier change" (``ofxImageEffect.h``, 1.5.1 and ``main``). To find
what changed, it compares the shapes with what it wrote when the user
presses one of its buttons.

**Rasterization.** The suite has no rasterizing function. The host renders
the shapes, with its own feather, blending and motion blur, and the plug-in
reads the result through a clip, so that what the plug-in sees is what the
compositor gets.

**Errors.**

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Code
     - When
   * - ``kOfxStatFailed``
     - no context behind the clip, an item locked by the user, a setter
       outside the allowed actions or off the host's main thread
   * - ``kOfxStatErrBadHandle``
     - a handle that is invalid or outlived its action, or whose item or node
       was deleted
   * - ``kOfxStatErrBadIndex``
     - an index out of range, or no key at that time
   * - ``kOfxStatErrValue``
     - a clip not declared as a roto target, a point count that is not
       :math:`N`, fewer than 2 points, a non-finite coordinate or matrix
       coefficient, :math:`u`
       outside :math:`(0, 1)`, deleting the root layer, moving a layer into
       itself
   * - ``kOfxStatErrUnknown``
     - an unknown item type or interpolation string, or a path that names no
       item (``contextFindItem``), as ofxCore.h defines it: "an operation on
       or request for an unknown object"
   * - ``kOfxStatErrUnsupported``
     - a known type or interpolation that the host does not support, a
       geometry call on an item that is not a Bézier, a layer call on an item
       that is not a layer, a non-zero feather
       offset on a host without per-point feather, ``paramEditBegin`` on an
       item's parameters, an extra-matrix call where there is no extra
       matrix
   * - ``kOfxStatErrMemory``
     - the host ran out of memory

The split between unknown and unsupported is the one of ``paramDefine``:
"kOfxStatErrUnknown - if the type is unknown" and "kOfxStatErrUnsupported -
if the type is known but unsupported" (``ofxParam.h``, 1.5.1 and ``main``).

**Versions and the fallback.** A later version is a new structure,
``OfxRotoSuiteV2``, fetched with version 2; ``OfxRotoSuiteV1`` never changes
once published. The fallback without the suite is described under Impact.

Decided
~~~~~~~

Every design question is decided; none is left open.

#. **Names.** Neutral ``kOfxRoto…`` names, so that upstream and the fork
   share one suite; the header ships once Natron 2.6's motion-blur names are
   final (Discussion).
#. **Relative handles.** Moving a point keeps its handles and feather; the
   feather handles differ from Nuke's so that a zero feather point gives the
   shape's curve (the object model).
#. **Synchronous version 1.** An asynchronous path concerns more than roto
   and is for the upstream project (Synchronous runs).
#. **A parameter set for attributes.** The parameter suite already keys and
   interpolates what the use case keys (``itemGetParamSet``).
#. **Writable transforms.** Tracking output is often a transform, applied to
   layers (Bratt 2011, ch. 12, p. 139; The transform); whether layers have one
   is known before any layer exists
   (``kOfxRotoHostPropSupportsLayerTransforms``).
#. **Motion blur.** Known before any shape exists, so that a plug-in can
   advise a downstream blur (``kOfxRotoHostPropSupportsMotionBlur``).
#. **Finding a shape again.** Unique names and no stable identifier, as in
   Nuke, which identifies elements by name only (Handles).
#. **Plug-in-owned shapes.** None, and none promised: the fallback's custom
   parameter covers them (Impact).
#. **Views.** No view argument until OpenFX has views (Coordinates, time and
   views).
#. **Feather across hosts.** Only a 2D feather point counts, which Mocha Pro,
   After Effects and Blender lack (``kOfxRotoHostPropSupportsFeatherPoints``).
#. **Combined undo.** Advised only, since per-node undo stacks such as
   Natron's cannot merge (Edit blocks).
#. **Notification of user edits.** The existing clip change and image
   identifier suffice (User edits).
#. **Other hosts' models.** The model fits, with two rules for per-point and
   per-layer keys (Keys).
#. **The extra matrix.** On shapes, because baking a planar track's
   homography into the points would rewrite the artist's keys (The extra
   matrix).
#. **Flagging points.** None: the plug-in's overlay shows them, and the only
   documented tag, Silhouette's ``Flag_Tagged`` ("The control point is
   tagged"), is read only to scripts.

References
----------

- Benjamin Bratt (Bratt 2011), *Rotoscoping: Techniques and Tools for the
  Aspiring Artist*, Focal Press, 2011, ISBN 9780240817040, print edition,
  cited in this section by chapter, section and page.
- The OpenFX specification: `OpenFX 1.5.1
  <https://github.com/AcademySoftwareFoundation/openfx/tree/OFX_Release_1.5.1>`__
  and the upstream `main branch
  <https://github.com/AcademySoftwareFoundation/openfx>`__.
- Nuke: the `NDK reference <https://learn.foundry.com/nuke/developers/>`__, the
  `Python developer guide, RotoPaint <https://learn.foundry.com/nuke/developers/latest/pythondevguide/rotopaint.html>`__
  and the `Roto node reference <https://learn.foundry.com/nuke/content/reference_guide/draw_nodes/roto.html>`__.
- Tokgan: `AI rotoscoping <https://tokgan.com/ai-rotoscoping/>`__ and
  `shapes <https://tokgan.com/docs/shapes/>`__.
