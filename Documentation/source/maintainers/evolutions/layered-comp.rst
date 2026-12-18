.. _maint-evol-layered-comp:

A layer-stack compositing node for Natron 2.x
=============================================

TL;DR
-----

Natron 3.0's LayeredComp is a hidden graph of Merge and
TimeOffset nodes inside a group, driven by a table of layers. Natron 2.x can
have the same node without 3.0's engine. It would be a C++ group node whose
layers are stored as ordinary parameters and whose hidden graph is rebuilt
from them, with a table in its properties panel. Because 3.0 renders its
LayeredComp the same way, as an internal graph of ordinary nodes, a later
move of 2.x towards 3.0's engine would change only the code that builds the
graph.

Summary
-------

In 3.0, LayeredComp is a variant of RotoPaint. Each row of its table is a
"comp item" with a source, a mask, an operator, a mix, a lifetime, a time
offset, and visible and solo switches. Each row expands to a TimeOffset node
and a Merge node inside the group, and the Merges are chained from the bottom
layer to the top one. The table is a generic *KnobItemsTable*, and the graph
is rebuilt from the rows whenever a row changes. The node was written in about
ten days in November 2016 and never finished. It has no documentation and no
tests. Its internal graph can be seen only in a build where a commented-out
macro is turned back on. It also has a mistake in its input numbering: 11
sources and 9 masks instead of 10 of each.

RB-2.6 already has almost everything such a node needs. Its groups are
transparent to rendering: a node below a group reads the node connected to
the group's Output, so a group's internal graph renders, caches and computes
its regions like any other part of the graph, with no extra code. The Merge
plug-in from openfx-misc does all the compositing operators, masks and mix,
and is exactly the identity on its B input when its mix is 0. The Switch,
TimeOffset and Constant plug-ins cover the rest. The tracker already shows how
a node keeps a list of rows with their own parameters and shows them in a
table (``TrackMarker``, ``TrackerPanel`` and the generic ``TableView``). The
Python API can create nodes in a group, connect them, create and remove
parameters, and group all of that into one undo step.

This document compares four ways to build the node: a pure-Python PyPlug, a
C++ group whose hidden graph is rebuilt from a layer model, a native effect
that composites its inputs itself, and a port of 3.0's RotoPaint-based design.
It recommends the C++ group. The layer model is stored in user parameters of
the node, so projects need no new file format and no ``BOOST_CLASS_VERSION``
bump, and each layer's values can be animated, linked and set from Python like
any other parameter. The node keeps three parts apart: the model, the graph
builder and the panel. On 3.0's engine, only the builder's calls to the node
API would change, since 3.0's own LayeredComp renders through the same kind of
graph. The work is about two to three months for one maintainer, in four
phases. It is Qt5-safe and could go to RB-2.6, but whether a new node should
enter 2.6 at this stage is the maintainer's decision.

Introduction
------------

The document first describes 3.0's LayeredComp: what the user sees, how it is
built and rendered, and what was left unfinished. This tells us what to
reproduce and what to avoid. It then lists what RB-2.6 already provides, since
the design should reuse those parts rather than port 3.0's. With both pictures
in hand, it compares the possible designs and recommends one, then describes
the recommended design in detail: the compositing math, the data model and its
serialization, the internal graph, the inputs, rendering, the panel, undo, the
Python API and Qt. A section then maps each part to its 3.0 counterpart, to
show how the render side could later be swapped, should 2.x take up the
pieces of 3.0's engine described in :ref:`maint-evol-render-engine`. The
document ends with the work plan and the decisions for the maintainer.

Code references point to fixed commits: ``c53d0febc0`` for ``master``, which
holds the 3.0 work, ``4ff1d0c1fc`` for RB-2.6, and ``e7b2e4c5a7`` for the
openfx-misc plug-ins.

3.0's LayeredComp
-----------------

The node to rebuild is best understood from the outside in: first what the
user sees, then how 3.0 builds it from RotoPaint's code, how it renders, and
what was left unfinished, which is what a 2.x version must not copy.

What the user sees
~~~~~~~~~~~~~~~~~~

LayeredComp is in the Merge menu. Its description in
`LayeredCompNode::createPlugin`_ says it "emulates a layered composition":
each item in the table is a layer blended over the layers below it, with a
source and an optional mask, each chosen among the nodes connected to the
node's Source and Mask inputs. The properties panel has the R, G, B and A
output checkboxes, the lifetime and mix controls of the selected layer, two
buttons ("New Comp Layer" and "Remove"), and the table. The table's columns
are set in `RotoPaint::initializeKnobs`_:

.. list-table::
   :header-rows: 1
   :widths: 20 80

   * - Column
     - Meaning
   * - Label
     - The layer's name.
   * - Visible
     - Turns the layer on and off.
   * - Solo
     - When any layer is solo, only the solo layers are composited
       (`RotoPaint::isAmongstSoloItems`_).
   * - Operator
     - The Merge operator used to blend the layer onto the layers below.
   * - Mix
     - From 0 (the layers below) to 1 (the full effect).
   * - Lifetime
     - All frames, a single frame, from the start, to the end, or a custom
       animated on/off switch (`RotoPaint.h, lifetime types`_).
   * - Time offset
     - An offset applied to the source before it is blended.
   * - Source
     - None (the layer passes through), or one of the Source inputs.
   * - Invert
     - Inverts the mask.
   * - Mask
     - None, or one of the Mask inputs.

Connecting a node to a Source input that no layer uses adds a layer for it at
the top of the stack (`RotoPaint::onInputChanged`_). The node has 20 inputs;
the node graph draws the sources on the left of the node and the masks on its
right (`NodeGui::initializeInputsLayeredComp`_). The internal graph is hidden.

How it is built
~~~~~~~~~~~~~~~

3.0's RotoPaint is a ``NodeGroup``, and ``LayeredCompNode`` is a RotoPaint of
type ``eRotoPaintTypeComp`` (`RotoPaint.h, LayeredCompNode`_). Most of the
code is shared with Roto and RotoPaint and branches on that type:
RotoPaint.cpp tests ``eRotoPaintTypeComp`` 16 times.

The rows live in a ``KnobItemsTable`` (`KnobItemsTable.h`_). Each row is a
``KnobTableItem``, a ``NamedKnobHolder`` with its own parameters. Some of
these are "per-item masters": a parameter shown in the panel (the mix, the
lifetime) that edits the selected rows
(`KnobItemsTable::addPerItemKnobMaster`_). Each column of the table shows one
parameter of the row (`RotoDrawableItem.cpp, columns`_). A LayeredComp row is
a ``CompNodeItem``, a ``RotoDrawableItem`` whose brush type is
``eRotoStrokeTypeComp`` and which has no shape. The table is saved with the
node, and each row is read back through ``createItemFromSerialization``, which
recognises the comp layer tag.

When a row is created, `RotoDrawableItem::createNodes`_ creates its internal
nodes: a TimeOffset whose offset is linked to the row's time offset, and a
Merge whose operator, mix and mask inversion are linked to the row's
parameters, and whose output channels are linked to the node's RGBA
checkboxes. A RotoPaint stroke would also get an effect node, a frame hold
and a mask renderer; a comp row gets none of them. The internal nodes are
*volatile*: they are not saved, and are recreated from the rows when a
project is loaded. They have no node-graph item unless
``ROTO_PAINT_NODE_GRAPH_VISIBLE`` is defined.

`RotoPaint::refreshRotoPaintTree`_ then rebuilds the connections from the
rows, in render order, from the bottom layer up. For each row,
`RotoDrawableItem::refreshNodesConnections`_ connects the Merge's B input to
the previous row's Merge (or, for the bottom row, to a "background" node),
its A input to the TimeOffset fed by the chosen Source input, and its mask
input to the chosen Mask input. A row without a source makes its Merge a
pass-through of B. The last Merge feeds the group's Output. The background is
a TimeOffset node with no input, which renders transparent black; every row
creates one, and only the bottom row's is used.

.. mermaid::
   :alt: The internal graph of a 3.0 LayeredComp with two layers. Source1
         goes through TimeOffset1 into the A input of Merge1, whose B input is
         the background node. Source2 goes through TimeOffset2 into the A
         input of Merge2, whose B input is Merge1. Mask1 goes to the mask
         input of Merge2. Merge2 goes to the Output.
   :caption: 3.0: the internal graph of a LayeredComp with two layers.

   flowchart TB
       S1["Input: Source"] --> T1["TimeOffset (layer 1)"]
       S2["Input: Source2"] --> T2["TimeOffset (layer 2)"]
       K1["Input: Mask"]
       BG["background<br/>(TimeOffset, no input)"]
       BG -- B --> M1["Merge (layer 1)"]
       T1 -- A --> M1
       M1 -- B --> M2["Merge (layer 2)"]
       T2 -- A --> M2
       K1 -- Mask --> M2
       M2 --> O["Output"]

A row's parameters trigger a rebuild when they change the graph: the
operator, mix, source, mask, lifetime, and the visible and solo switches
(`RotoDrawableItem::onKnobValueChanged`_). When every row uses "over", has no
mask, no inversion, and a mix of exactly 1, the rebuild *concatenates* the
stack: the A sides of all the rows go into the A, A2, A3… inputs of one
"global" Merge, and more global Merges are chained when one has no free input
left (`RotoPaintPrivate::isRotoPaintTreeConcatenatableInternal`_,
`RotoPaintPrivate::getOrCreateGlobalMergeNode`_).

How it renders on 3.0's engine
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

LayeredComp has no render code of its own. As in 2.x, a node below a group
reads the node connected to the group's Output (`3.0 NodeInputs.cpp`_), so the
internal Merges and TimeOffsets render through 3.0's tree renderer
(:ref:`maint-evol-render-engine`) like any other nodes, with their own regions
of definition, regions of interest and cache entries. Visibility, solo and
lifetime are not graph changes: each internal node knows the row it belongs
to, and `EffectInstance::isNodeDisabledForFrame`_ disables it at the frames
where its row is not active. A disabled Merge passes its B input through, so
an inactive layer disappears from the composite. The group's "GPU rendering"
setting is linked into each global Merge.

What is unfinished
~~~~~~~~~~~~~~~~~~

The node was written between `bc375de013`_ (2016-11-17, "implement comp
node") and `b3e08d4748`_ (2016-11-26), and 3.0's development stopped soon
after. Several things were left undone:

- There is no documentation: no page in the user guide, and no LayeredComp
  in ``Documentation/`` on ``master``.
- There are no tests: nothing under ``Tests/`` mentions it.
- The internal graph can be shown only by uncommenting
  ``ROTO_PAINT_NODE_GRAPH_VISIBLE`` in `RotoPaintPrivate.h`_. The macro is
  inside ``#ifdef DEBUG`` but commented out, so even debug builds hide the
  graph.
- The input counts are wrong. `RotoPaint.h, input counts`_ says "same
  number of masks than of sources" and defines 10 of each, but the first
  mask index is ``LAYERED_COMP_MAX_SOURCE_COUNT + 1`` = 11 out of 20 inputs,
  so the node has 11 Source inputs and 9 Mask inputs.
- Every row creates its own background node, but only the bottom row's is
  used.
- The layers are bound to the inputs by input index. The source and mask
  menus show the labels of the connected nodes, but they store the index.
- It is entangled with RotoPaint: the shared code makes both harder to
  read, and porting the LayeredComp would mean porting 3.0's RotoPaint and
  KnobItemsTable.

What RB-2.6 already has
-----------------------

Since 3.0's code cannot be moved to 2.x, the question is which 2.6 parts can
play the roles of KnobItemsTable, of the comp items and of the internal graph.
This section goes through them in that order of need: first how a group
renders, then the nodes the graph would use, then the existing row models and
tables, and finally the Python API.

Groups and PyPlugs
~~~~~~~~~~~~~~~~~~

A 2.6 ``NodeGroup`` is both an effect and a collection of nodes. Its inputs
are the ``GroupInput`` nodes inside it: creating one adds an input to the
group (`NodeGroup::notifyNodeActivated`_), and the ``optional`` and ``mask``
parameters of a GroupInput decide how the input is shown. The group itself
never renders: `Node::getInputInternal`_ applies
`applyNodeRedirectionsUpstream`_, so a node connected below a group reads the
node connected to the group's Output, and a GroupInput reads the node
connected to the group's input. Everything inside a group, its regions,
caching and identity checks included, is handled by the ordinary render code
described in :ref:`maint-rendering`.

A group is saved with its children: `NodeSerialization.cpp, children`_ saves
every child that is part of the project. A group can hide its graph, as
``TrackerNode`` and ``WriteNode`` do with ``isSubGraphUserVisible()``
(`TrackerNode.h`_), and a group has a "Convert to Group" button that turns a
PyPlug into a plain, editable group. A PyPlug is a group saved as a Python
script that recreates its nodes and parameters.

The Merge node and the other openfx-misc plug-ins
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The Merge plug-in (``net.sf.openfx.MergePlugin``, ``PLUGINID_OFX_MERGE`` in
2.6) has the inputs B, A, Mask, then A2 to A64 (`Merge.cpp, inputs`_). It
composites the A inputs one after the other onto B with one operator, then
applies the mask and the mix to the result (`Merge.cpp, processing`_). Two of
its properties matter for a layer stack. When the mix is 0, it is the identity
on B (`MergePlugin::isIdentity`_), whatever the operator, and transparent
black when B is not connected; its region of definition is then B's
(`MergePlugin::getRegionOfDefinition`_). And a disabled node passes its
preferred input through, which for a Merge is B when B is connected, A
otherwise (`Node::getPreferredInputInternal`_): a disabled Merge is therefore
*not* a safe way to switch off a layer at the bottom of a stack with no
background. The Merge plug-in declares no OpenGL support, so it renders on the
CPU.

The other nodes a stack needs are all in openfx-misc: TimeOffset
(``net.sf.openfx.timeOffset``, "frame f from the input will be at
f+offset"), Switch (``net.sf.openfx.switchPlugin``, always the identity on
the input chosen by its animatable ``which`` parameter), FrameRange and
Constant. The Natron tests already use Merge when openfx-misc is available
(``NatronTest::requirePlugins`` in ``Tests/MultiInputLinks_Test.cpp``).

Every 2.6 node also has a lifetime range on its Node page
(`Node.cpp, lifetime`_). Outside that range the node counts as disabled
(`Node::isNodeDisabled`_), with the same pass-through as above. The range is
not animatable, and neither is the "disable" switch.

RotoPaint's layers and its item tree
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

2.6's RotoPaint is close to what 3.0 did, but it is not a group. Its
``RotoContext`` keeps a tree of ``RotoLayer`` and ``RotoDrawableItem``
objects, each item with its own internal nodes, and
`RotoContext::refreshRotoPaintTree`_ connects them, with the same
concatenation into global Merges as 3.0. These internal nodes are outside
the project and outside any group. RotoPaint is a native effect that renders
the bottom Merge of its tree itself, in `RotoPaint::render`_, by calling
``renderRoI`` on it, and declares that Merge as a region-of-interest
dependency (`RotoPaint::getRegionsOfInterest`_). To make that work, the
render setup has special code that gives the internal nodes their
per-render data (`ParallelRenderArgs.cpp, roto nodes`_).

The user sees the items in ``RotoPanel``, a ``QTreeWidget`` with the columns
label, visible, locked, operator, overlay colour, colour and inverted
(`RotoPanel.cpp, columns`_), with drag and drop to reorder. It is the closest
thing in 2.6 to 3.0's layer table, but it is tied to the RotoContext item
classes, and the RotoContext is saved with its own serialization class
(``RotoContextSerialization`` with ``ROTO_CTX_VERSION``).

Tables of rows with parameters
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

2.6 has two kinds of tables, and neither is 3.0's KnobItemsTable.

``KnobTable`` (`KnobTypes.h, KnobTable`_) is a string parameter that holds a
table of strings, with a fixed number of columns, shown by ``KnobGuiTable``.
``KnobLayers`` (the project's default planes) and ``KnobPath`` (search paths)
derive from it. It cannot be animated, so it could hold a list of layer
identifiers but not their mix.

The tracker is the real precedent. Each track is a ``TrackMarker``, a
``NamedKnobHolder`` with its own parameters (`TrackMarker.h`_), kept in order
by the ``TrackerContext``, saved in a ``TrackerContextSerialization`` inside
the node's serialization, and exposed to Python as ``Tracker`` and ``Track``.
``TrackerPanel`` shows the tracks in a ``TableView``, the generic table of
``Gui/TableModelView`` (`TableModelView.h`_), which already has its own drag
and drop (`TableView::dropEvent`_) and Qt6 guards. It is embedded in the
properties panel the way ``RotoPanel`` is (`NodeSettingsPanel.cpp`_). The
tracker's model has a cost that a layer stack should avoid: its own
serialization class in the node's format.

The Python API
~~~~~~~~~~~~~~

The 2.6 Python API can do everything a layer stack needs to change its graph
and parameters. ``app.createNode(pluginID, -1, group)`` creates a node inside
a group, ``Effect.connectInput`` and ``disconnectInput`` connect it, and
``Effect.createIntParam``, ``createDoubleParam``, ``createChoiceParam`` and
the others create user parameters, which ``removeParam`` removes
(`PyNode.h, parameters`_). ``Param.slaveTo`` and ``setExpression`` link
parameters. ``App.beginUndoGroup`` and ``endUndoGroup`` make the parameter
changes, node creations, deletions and connections between them one undo step
(`PyAppInstance.h, undo groups`_). What Python cannot do is add a widget to a
node's properties panel: a PyPlug can only show parameters, not a table.

Design options
--------------

With those parts known, four designs are possible. They differ in where the
layers are stored, who builds the graph, and who renders.

**A. A PyPlug.** A Python group whose layers are pages or group parameters of
user parameters (``L1_mix``, ``L1_operator``…), with callbacks that rebuild
the internal Merge chain. It needs no C++ and would work in Natron 2.5 as
well. But it cannot have a table, its callbacks run in Python on every
change, and the graph would be visible and editable like any PyPlug's.

**B. A C++ group with a layer model.** A built-in ``NodeGroup`` subclass, like
``TrackerNode``, with a hidden internal graph rebuilt from a layer model, and
a table panel in C++. The layers are stored in user parameters, as in A, so
they need no new serialization. Rendering is the ordinary group rendering.

**C. A native effect.** A C++ ``EffectInstance`` with N source and N mask
inputs that composites them itself in ``render()``, using the merging
functions of openfx-supportext. It would have one node, one cache entry and
full control. But it would have to reimplement the region of definition, the
regions of interest and the frames needed of every layer with its time
offset, the identity cases, the channel handling of Merge, and OpenGL, and any
change to any layer would re-render the whole stack.

**D. 3.0's design on 2.6's RotoPaint.** Add a "comp" item type to 2.6's
``RotoContext`` and a LayeredComp variant of RotoPaint, as 3.0 did. It would
reuse ``RotoPanel`` and the tree refresh. But it ties the stack to the
RotoContext serialization (a version bump), to RotoPaint's special render
setup, and to stroke code it does not need, which is exactly the
entanglement that makes 3.0's version hard to maintain.

.. list-table::
   :header-rows: 1
   :widths: 22 19 20 20 19

   * -
     - A. PyPlug
     - B. C++ group
     - C. Native effect
     - D. RotoPaint variant
   * - Table in the panel
     - no
     - yes
     - yes
     - yes (RotoPanel)
   * - Render code to write
     - none
     - none
     - all of it
     - none, but more special cases
   * - File format change
     - none
     - none
     - none
     - RotoContext version
   * - Partial re-render after an edit
     - yes
     - yes, if the inner Merges are cached
     - no
     - yes
   * - All Merge operators and options
     - yes
     - yes
     - to reimplement
     - yes
   * - Hidden graph
     - no
     - yes
     - no graph
     - yes
   * - Move to 3.0's engine
     - Python, unchanged
     - rewrite the builder's node calls
     - rewrite the render
     - rewrite all (3.0's RotoPaint differs)
   * - Rough effort
     - 2–3 weeks
     - 2–3 months
     - 3–4 months
     - 2–3 months, harder to review

**Recommendation: B.** It is the only option that gives the table and the
hidden graph without new render code or a format change, and it has the same
structure as 3.0's LayeredComp, which makes the later move easy. Option A is
worth keeping as a throw-away prototype of the graph builder (phase 0 below),
because it can be written in days and tried by users of 2.5. Option C would
be justified only if profiling showed that a chain of Merges is too slow,
which nobody has measured.

The recommended design
----------------------

The node is called LayeredComp, with the plug-in ID
``fr.inria.built-in.LayeredComp`` that 3.0 uses
(``PLUGINID_NATRON_LAYEREDCOMP`` in 3.0's ``Engine/EffectInstance.h``). It is
a ``NodeGroup`` subclass with three parts that do not know about each other's
internals: the *layer model*, the *graph builder* and the *panel*. The model
is plain C++ with no node and no Qt widget. The builder reads the model and
makes the internal graph match it. The panel shows the model and edits it
through undoable commands. The node class only connects them.

The compositing math
~~~~~~~~~~~~~~~~~~~~

The layers are numbered from the bottom, :math:`i = 1, \dots, n`. Layer
:math:`i` has a source image :math:`S_i`, a time offset :math:`\delta_i`, an
operator :math:`\mathrm{op}_i`, a mix :math:`\mu_i(t)`, an optional mask
:math:`M_i` that may be inverted, and an activity :math:`v_i(t) \in \{0, 1\}`.
The composite starts from the background :math:`C_0`, the Bg input if it is
connected, transparent black otherwise. Each layer is blended onto the result
of the layers below it:

.. math::

   A_i(t) = S_i(t - \delta_i)

.. math::

   k_i(x, t) = \mu_i(t)\, v_i(t)\, m_i(x, t), \qquad
   m_i = \begin{cases}
     1 & \text{no mask} \\
     \alpha_{M_i} & \text{mask} \\
     1 - \alpha_{M_i} & \text{inverted mask}
   \end{cases}

.. math::

   C_i = C_{i-1} + k_i \left( \mathrm{op}_i(A_i, C_{i-1}) - C_{i-1} \right)
       = (1 - k_i)\, C_{i-1} + k_i\, \mathrm{op}_i(A_i, C_{i-1})

and the output is :math:`C_n`. This is what the Merge plug-in computes, with
B = :math:`C_{i-1}`: it applies the operator, then mixes the result with B by
the mix times the mask. For the default operator, "over", with premultiplied
colours,

.. math::

   \mathrm{over}(A, B) = A + (1 - \alpha_A)\, B .

The activity combines the layer's switches and its lifetime:

.. math::

   v_i(t) = e_i \, \sigma_i \, \ell_i(t), \qquad
   \sigma_i = \begin{cases}
     1 & \text{if no layer is solo, or layer } i \text{ is solo} \\
     0 & \text{otherwise}
   \end{cases}

where :math:`e_i` is 1 when the layer is visible, and :math:`\ell_i(t)` is 1
inside the layer's lifetime. A layer with :math:`k_i = 0` leaves
:math:`C_{i-1}` unchanged whatever its operator. This is why the activity has
to act like a mix of 0, and not like making :math:`A_i` transparent: with
"multiply", for instance, a transparent A turns the result black.

The data model
~~~~~~~~~~~~~~

The model is an ordered list of layers. Each layer has a stable integer
identifier, given when it is created and never reused, and the fields below.
They are the same as 3.0's columns, except that sources and masks are named,
not numbered.

.. list-table::
   :header-rows: 1
   :widths: 18 18 64

   * - Field
     - Type
     - Notes
   * - label
     - string
     - Shown in the table; defaults to the source's label.
   * - visible
     - bool
     - :math:`e_i`. Not animated.
   * - solo
     - bool
     - Part of :math:`\sigma_i`. Not animated.
   * - source
     - string
     - The script name of a Source input, or empty (the layer passes the
       layers below through). Names survive the reordering of inputs.
   * - mask, invertMask
     - string, bool
     - The script name of a Mask input, or empty; and its inversion.
   * - operator
     - choice
     - The options of Merge's ``operation``; default "over".
   * - mix
     - double, animatable
     - :math:`\mu_i(t)`, from 0 to 1; default 1.
   * - timeOffset
     - int, animatable
     - :math:`\delta_i`, in frames.
   * - lifetime
     - choice + int range + bool
     - All, single frame, from a frame, up to a frame, or custom; the range;
       and, for custom, an animatable on/off switch, as in 3.0.

**Storage.** The model is stored in user parameters of the node, on a hidden
page. A layer with identifier 7 has the parameters ``L7_label``,
``L7_visible``, ``L7_source``, ``L7_mix`` and so on, and two node parameters
hold the order (``layerOrder``, a string such as ``"3,7,1"`` from the bottom
up) and the next identifier. User parameters are saved with the node and
recreated when it is loaded (``restoreUserKnobs`` in `Node.cpp, user knobs`_),
so a LayeredComp needs no new serialization class and no
``BOOST_CLASS_VERSION`` bump, and "Save as Python" writes them like any other.
Because they are real parameters, a layer's mix can be animated, linked to
another node with ``slaveTo`` or an expression, and shown in the Curve Editor
and the Dope Sheet. The model class reads and writes these parameters; it is
the only code that knows their names. A ``layerStackVersion`` parameter gives
the model's own version, so that later changes to the fields can convert old
projects.

**The internal graph is a cache.** The internal nodes are saved with the
group like any child, so a project opens even if the builder later changes.
But the model is the reference: after a project is loaded, the builder
compares the internal graph with the model and fixes it. A user who edits the
hidden graph by hand (through Python) has those edits undone at the next
rebuild.

The internal graph
~~~~~~~~~~~~~~~~~~

The builder gives every internal node a name derived from its layer, so that
it can find the nodes of a layer again: ``L7_TimeOffset``, ``L7_Merge``,
``L7_Switch``. For each layer, from the bottom up, it makes sure that:

- the layer's source input feeds a TimeOffset whose offset is linked to
  ``L7_timeOffset``, created only when the offset is not 0 or is animated;
- the TimeOffset (or the source) feeds the A input of a Merge whose operator,
  mix and mask inversion are linked to the layer's parameters, whose output
  channels are linked to the node's RGBA checkboxes, and whose B input is the
  result of the layers below;
- the mask input, if any, feeds the Merge's mask input;
- when the layer's activity can change from frame to frame (a lifetime other
  than "all", or a custom one), a Switch chooses between the result of the
  layers below (input 0) and the Merge (input 1). The builder writes the
  Switch's ``which`` curve from the lifetime, with constant keyframes at its
  limits, or copies the keys of the custom switch, so that
  :math:`\ell_i(t)` is exact.

A layer that is hidden, or not solo while another one is, is left out of the
chain: :math:`v_i` is then 0 at every frame, so skipping it gives the same
result. Hiding a layer is thus a graph change, but a cheap one, and
switching a layer off with the mix would give the same image. The bottom of
the chain is the Bg input when it is connected, and nothing otherwise: the
Merge reads an unconnected B as transparent black. The top of the chain feeds
the Output. A layer with no source is left out too.

.. mermaid::
   :alt: The internal graph of a 2.x LayeredComp with three layers. Layer 1
         takes Source1 into the A input of its Merge, whose B input is Bg.
         Layer 2 takes Source2 through a TimeOffset into its Merge's A input,
         its B input is Layer 1's Merge, and Mask1 is its mask. Layer 3 takes
         Source1 into its Merge, whose B is Layer 2's Merge; a Switch chooses
         between Layer 2's Merge and Layer 3's Merge, according to the
         lifetime of Layer 3. The Switch feeds the Output.
   :caption: 2.x: the graph built for three layers. Layer 2 has a time
             offset and a mask; layer 3 has a lifetime; layers 1 and 3
             share a source.

   flowchart TB
       BG["Input: Bg (optional)"]
       S1["Input: Source1"]
       S2["Input: Source2"]
       K1["Input: Mask1"]
       BG -- B --> M1["L1_Merge"]
       S1 -- A --> M1
       S2 --> T2["L2_TimeOffset"]
       T2 -- A --> M2["L2_Merge"]
       M1 -- B --> M2
       K1 -- Mask --> M2
       M2 -- B --> M3["L3_Merge"]
       S1 -- A --> M3
       M2 -- "0" --> W3["L3_Switch<br/>which = lifetime(t)"]
       M3 -- "1" --> W3
       W3 --> O["Output"]

The rebuild is a diff, not a teardown. It creates the nodes that are missing,
deletes those whose layer is gone, and changes only the connections that
differ, between ``Node::beginInputEdition`` and ``endInputEdition`` (which 2.6
has, as 3.0 does), so that each internal node's edits trigger at most one
render. Changing a mix or an operator never rebuilds, since those are links.
Only the order, the sources, the masks, the visibility, solo and the lifetime
type change the graph. The builder runs on the main thread, as every graph
edit must (see :ref:`maint-lifecycle`), and never during a project load; it
runs once at the end.

3.0's concatenation of all-"over" stacks into one multi-input Merge is left
out. It saves nodes but makes every edit re-render the whole stack, and there
is no measurement showing it is needed. It can be added later inside the
builder alone.

The inputs
~~~~~~~~~~

The node's inputs are its GroupInput nodes, so their number can change. The
node starts with Bg, Source1 and Mask1. Whenever the last Source input is
connected, the builder adds the next one, and the same for the masks, so that
there is always one free input of each kind, as the node graph does for
Merge's A inputs. An input that is no longer connected and that no layer uses
is removed from the end. The mask inputs are GroupInputs with their ``mask``
parameter set, so the node graph draws them as masks. Inputs are created and
removed only by the node, never by the user.

As in 3.0, connecting a new source with no layer using it adds a layer on top
of the stack, with that source and default values. Disconnecting a source
does not delete its layers: they pass the layers below through until the
input is connected again.

How it renders
~~~~~~~~~~~~~~

There is no render code in the node: the internal nodes render as part of the
graph, through the group redirection described above. The region of
definition of the output is that of the top Merge, the union of the layers'
regions under the Merge's default "union" setting; each Merge asks its inputs
for the regions it needs, and the TimeOffsets shift the frames. A Switch
whose ``which`` is 0 at a frame makes the layer disappear from the regions
too. Since the Merge plug-in renders on the CPU, so does the stack.

Caching needs one change. Each internal Merge has its own cache entries and
hash, so an edit to layer :math:`i` changes the hash of the Merges from
:math:`i` up and leaves the lower ones valid. But 2.6 caches the output of a
node with one output only in some cases, for instance when the panel of its
output node is open (`Node::shouldCacheOutput`_), and the internal Merges'
outputs are other internal Merges, whose panels are never open. Without a
change, editing the top layer would re-render the whole stack. The node
should therefore make its internal Merges cache their output while its own
panel is open, the case where the user is editing the stack. This is a small
Engine change in ``Node::shouldCacheOutput``. The alternative, checking the
Merges' "force caching" parameter, would keep every intermediate image in the
cache all the time.

The panel
~~~~~~~~~

The panel has the RGBA checkboxes, the buttons "Add Layer", "Duplicate" and
"Remove", and a table, built on ``TableView`` and ``TableModel`` like the
tracker's. The table shows the layers from the top of the stack down, as in
3.0 and in compositing programs. Its columns are those of the model: the
label, visible and solo as icons, the operator, the mix, the lifetime, the
time offset, the source, the invert switch and the mask. Each cell edits the
matching parameter, so that a cell behaves like the parameter's own widget:
the operator, source and mask are menus, the mix a spin box, and the cells
show whether their parameter is animated, as the tracker's cells do. The
source and mask menus list the inputs with the labels of the nodes connected
to them. Rows are reordered by drag and drop, or with "Move Up" and "Move
Down". The selected layer's parameters, its lifetime range and its custom
switch included, are shown below the table.

The internal graph is hidden: the node returns ``false`` from
``isSubGraphUserVisible()``. To see it, a developer runs a debug build, where
the node returns ``true``; this time the switch is a plain ``#ifdef DEBUG``,
not a commented-out macro. Users who want to edit the graph get a "Convert to
Group" button, which turns the node into a plain group with the same graph and
the same user parameters, and no way back.

Undo and redo
~~~~~~~~~~~~~

Every action of the panel is one undo step. Editing a cell goes through the
parameter's ordinary undo, as for any parameter. Adding, removing, duplicating
and moving layers are commands of their own, derived from ``UndoCommand`` and
pushed with ``EffectInstance::pushUndoCommand``, as the Roto commands of
``Engine/RotoUndoCommand.h`` are. A command
records the model, not the graph: "remove" keeps the serialization of the
layer's parameters, animation included, and its position; undoing it
recreates the parameters and the order, and the builder rebuilds the graph.
Because the graph is derived from the model, the internal node creations and
connections never enter the undo stack: the builder creates its nodes without
undo, and it runs after the command, not inside it.

From Python, the same commands run inside ``App.beginUndoGroup`` and
``endUndoGroup``, so that a script that adds three layers can be undone in one
step. How these commands join an open Python undo group is to be settled
during phase 2 (see the decisions for the maintainer).

The Python API
~~~~~~~~~~~~~~

Since the layers are parameters, everything is already reachable from Python:
``comp.getParam("L7_mix").setValueAtTime(0.5, 10)`` works with no new API.
What Python lacks is the operations on the stack, which must go through the
model so that the order and the identifiers stay consistent. A small
``LayeredComp`` class, returned for these nodes the way ``Group`` is returned
for groups, would add:

.. code-block:: python

   comp = app.createNode("fr.inria.built-in.LayeredComp")
   comp.connectInput(1, read1)               # Source1
   layer = comp.addLayer(source="Source1")   # returns the identifier
   comp.setLayerOperator(layer, "screen")
   comp.moveLayer(layer, 0)                  # to the bottom
   comp.getLayers()                          # identifiers, bottom first
   comp.removeLayer(layer)

The names above are a sketch. The API is part of the Engine/API pull request,
and the typesystem files change with it (see :ref:`maint-python`).

Qt 5 and Qt 6
~~~~~~~~~~~~~

Nothing in the design needs a Qt 6-only or Qt 5-only API. The panel uses
``TableView``, ``TableModel`` and item delegates, which 2.6 already builds
with both, and the Engine side uses no new Qt class. The Python wrapper is
generated by Shiboken for PySide2 and PySide6 from the same typesystem
entries. The node is therefore Qt5-safe and can be developed on RB-2.6.

Portability to 3.0's engine
---------------------------

3.0's engine cannot be merged into 2.x, but :ref:`maint-evol-render-engine`
shows how its ideas could be rebuilt there one piece at a time, and a
LayeredComp written now should not stand in the way. The reason for keeping
the model, the builder and the panel apart is that they do not move the same
way. The model is plain C++ over parameters, so it moves with only the renames
of 3.0's knob API (``TimeValue``, ``DimIdx``, ``ViewIdx``,
``boost::shared_ptr``). The panel is a Qt widget over the model, and moves as
it is, or becomes a ``KnobItemsTableGui`` if 3.0's generic table is adopted.
The builder is the only part that talks to the node graph: it is the "render
side" of the node, since what renders is the graph it builds. On 3.0, it would
call ``CreateNodeArgs::create``, ``swapInput`` and ``linkTo`` instead of 2.6's
``CreateNodeArgs``, ``connectInput`` and ``slaveTo``, and could mark its nodes
volatile instead of saving them. Nothing in the render itself would change,
because 3.0 renders its own LayeredComp through the same kind of internal
graph.

.. mermaid::
   :alt: Class diagram. LayeredCompNode derives from NodeGroup and owns a
         LayerModel, a LayerGraphBuilder and, in the GUI, a LayeredCompPanel.
         LayerModel holds Layer records and reads and writes the node's user
         parameters. LayerGraphBuilder is an interface implemented by
         GraphBuilder2x, which uses the 2.6 node API, and could be implemented
         by a GraphBuilder30. LayeredCompPanel uses TableView and edits the
         model through LayerCommand undo commands. PyLayeredComp wraps the
         node for Python and calls the model.
   :caption: The parts of the node, and the one that changes with the engine.

   classDiagram
       class NodeGroup
       class LayeredCompNode {
           +onInputChanged()
           +knobChanged()
           +onKnobsLoaded()
       }
       class LayerModel {
           +layers() list~Layer~
           +addLayer() int
           +removeLayer(id)
           +moveLayer(id, pos)
           +activity(id, t) bool
       }
       class Layer {
           +id : int
           +source : string
           +mask : string
           +operator, mix, timeOffset
           +visible, solo, lifetime
       }
       class LayerGraphBuilder {
           <<interface>>
           +sync(model)
       }
       class GraphBuilder2x
       class GraphBuilder30
       class LayeredCompPanel
       class LayerCommand
       class PyLayeredComp
       NodeGroup <|-- LayeredCompNode
       LayeredCompNode *-- LayerModel
       LayeredCompNode *-- LayerGraphBuilder
       LayerModel o-- Layer
       LayerGraphBuilder <|.. GraphBuilder2x
       LayerGraphBuilder <|.. GraphBuilder30
       LayeredCompPanel --> LayerModel
       LayeredCompPanel ..> LayerCommand
       LayerCommand --> LayerModel
       PyLayeredComp --> LayerModel

.. list-table::
   :header-rows: 1
   :widths: 24 38 38

   * - Part
     - 2.x design
     - 3.0 counterpart
   * - Node class
     - ``LayeredCompNode`` : ``NodeGroup``
     - ``LayeredCompNode`` : ``RotoPaint`` : ``NodeGroup``
   * - Rows
     - ``Layer`` records over user parameters ``L<id>_*``
     - ``CompNodeItem`` : ``KnobTableItem``, with its own knobs
   * - Row list and order
     - ``LayerModel``, order in ``layerOrder``
     - ``KnobItemsTable`` (``RotoPaintKnobItemsTable``)
   * - Saving
     - user parameters of the node; internal nodes saved as children
     - the table's own serialization; internal nodes volatile
   * - Graph building
     - ``GraphBuilder2x::sync``
     - ``RotoPaint::refreshRotoPaintTree`` and
       ``RotoDrawableItem::refreshNodesConnections``
   * - Activity
     - left out of the chain, or a Switch on the lifetime
     - ``isNodeDisabledForFrame`` with the row's activity
   * - Panel
     - ``LayeredCompPanel`` on ``TableView``
     - ``KnobItemsTableGui``
   * - Undo
     - ``LayerCommand`` : ``UndoCommand``
     - ``AddItemsCommand``, ``RemoveItemsCommand``
   * - Python
     - ``LayeredComp`` methods and the ``L<id>_*`` parameters
     - ``ItemsTable`` and its items

Mapping the saved data from one version to the other is not part of the
plan: 3.0 reads 2.x projects only through its compatibility code, and 2.x
cannot read 3.0's YAML files at all.

Work plan
---------

The design and its path to 3.0's engine are settled; what remains is to cut
the work into pull requests, test them, weigh the risks and estimate the
effort.

Phases
~~~~~~

The work splits into pull requests that each leave the node usable, with the
Engine and API changes in their own pull requests, as the project guidelines
ask.

0. **Prototype, optional (1–2 weeks).** A PyPlug that builds the same internal
   graph from user parameters, with a Python callback. It tests the graph and
   the math on real shots, and its graph-building function becomes the
   reference for the C++ builder's tests. It is not shipped.
1. **Engine: model, builder and node (4–5 weeks).** ``LayerModel``,
   ``GraphBuilder2x`` and ``LayeredCompNode``, registered as a built-in, with
   the dynamic inputs, the parameters page, the rebuild on load, and the
   caching change in ``Node::shouldCacheOutput``. The node is usable from the
   parameters page (one layer selected at a time) and from Python through its
   parameters. CI tier: Engine.
2. **GUI: the panel and undo (3–4 weeks).** ``LayeredCompPanel`` with the
   table, drag and drop, the cell editors, the undo commands, the "Convert to
   Group" button and the debug view of the graph.
3. **Python API and documentation (1–2 weeks).** The ``LayeredComp`` methods
   and their typesystem entries, the node's reference page (generated from
   its description and the parameters' hints), a user-guide page with an
   example, and this document updated into the record of what was built.

Tests
~~~~~

The Engine tests (google-test, in ``Tests/``) cover the model without any
node: the order, the identifiers, the activity :math:`v_i(t)` for each
lifetime and solo combination, and the parameter names. They cover the
builder on a node: for a set of models, the internal graph has the expected
nodes and connections (by name), and a second ``sync`` changes nothing. They
render: a stack of Constant and CheckerBoard sources is compared, pixel by
pixel, with the same composite built by hand from Merge nodes, for "over",
"multiply" and "screen", with and without a mask, an inverted mask, a mix
of 0.5 and a time offset; a layer outside its lifetime gives the image of the
layers below, for "multiply" too. They save and load: a project with a stack
is saved, loaded and rendered again with the same result, its internal graph
deleted by hand is rebuilt at load, and "Save as Python" round-trips. These
tests skip without openfx-misc, through ``NatronTest::requirePlugins``, as the
Merge tests do.

The Python tests, run by NatronRenderer under ``Tests/gui`` as
``headless_*.py`` scripts, cover the API: adding, moving and removing layers,
the undo group, and the inputs added when sources are connected. The GUI
tests cover the panel: reordering a row by drag and drop rebuilds the graph,
editing a cell is one undo step, "Remove" then undo restores an animated mix,
and "Convert to Group" gives a group that renders the same image.

Risks
~~~~~

- **Hidden user parameters.** The design assumes that user parameters on a
  hidden page are saved and restored with their animation, and that the
  "Manage User Parameters" dialog can be kept from editing them. This must be
  checked first, in phase 1; if it does not hold, the model needs its own
  serialization, like the tracker's, and a format version.
- **Rebuilds during renders.** A rebuild edits the graph while a render may
  be running. 2.6 already handles graph edits during renders, but the
  builder's batches must be checked with the existing tests of that kind
  (``headless_graph_edits_*.py``).
- **Memory.** Caching every internal Merge while the panel is open keeps
  :math:`n` images per frame. Large stacks at high resolution may need the
  caching limited to the Merges below the selected layer.
- **Speed.** A chain of :math:`n` Merges reads and writes :math:`n`
  intermediate images. For tens of layers, this may be slower than one Merge
  with many A inputs; the concatenation of 3.0 is the answer, if it is ever
  measured to matter.
- **Scope.** A layer stack invites more features: per-layer transforms,
  blending modes beyond Merge's, nested stacks, a comp format. None of them is
  in this plan.

Effort and branch
~~~~~~~~~~~~~~~~~

The total is about two to three months for one maintainer, the prototype
excluded: roughly five weeks of Engine work, four of GUI work and two of API,
documentation and tests, with the review cycles. The work is Qt5-safe and
needs no format change, so the branch rule allows RB-2.6. It is however a new
node, with new Engine and Python API, and RB-2.6 is the branch of a release in
preparation. The recommendation is to develop it on RB-2.6 only if the
maintainer wants it in 2.6, and on RB-2.7 otherwise.

Decisions for the maintainer
----------------------------

- **Branch.** Should a new node enter 2.6, or wait for 2.7?
- **Plug-in ID.** Reuse 3.0's ``fr.inria.built-in.LayeredComp``, so that the
  name means one thing, or choose a new one, since the two are not compatible?
- **Storage.** Are user parameters on a hidden page the right place for the
  model (see the first risk), or is a tracker-like serialization preferred
  despite the format change?
- **Saved graph.** Should the internal nodes be saved with the group, as
  every 2.6 group's are, or should 2.6 learn 3.0's volatile nodes, so that a
  project holds only the model?
- **Caching.** Is the change to ``Node::shouldCacheOutput`` acceptable, and
  should it cover only the internal nodes of an open LayeredComp, or every
  group's internal nodes while the group's panel is open?
- **Python undo.** How do the LayeredComp commands pushed with
  ``pushUndoCommand`` join an undo group opened from Python, so that a script
  is one undo step?
- **Older versions.** Natron 2.5 has no LayeredComp, so a project that uses
  one does not open fully there. Is that acceptable, or should "Convert to
  Group" also be offered when saving for older versions?

.. Links: Natron 3.0 (origin/master)

.. _LayeredCompNode::createPlugin: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.cpp#L237
.. _RotoPaint::initializeKnobs: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.cpp#L3048
.. _RotoPaint::isAmongstSoloItems: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.cpp#L4600
.. _RotoPaint.h, lifetime types: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.h#L329
.. _RotoPaint::onInputChanged: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.cpp#L3408
.. _NodeGui::initializeInputsLayeredComp: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Gui/NodeGui.cpp#L1456
.. _RotoPaint.h, LayeredCompNode: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.h#L650
.. _KnobItemsTable.h: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/KnobItemsTable.h#L63
.. _KnobItemsTable::addPerItemKnobMaster: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/KnobItemsTable.h#L609
.. _RotoDrawableItem.cpp, columns: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoDrawableItem.cpp#L1647
.. _RotoDrawableItem::createNodes: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoDrawableItem.cpp#L226
.. _RotoPaint::refreshRotoPaintTree: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.cpp#L4083
.. _RotoDrawableItem::refreshNodesConnections: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoDrawableItem.cpp#L717
.. _RotoDrawableItem::onKnobValueChanged: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoDrawableItem.cpp#L589
.. _RotoPaintPrivate::isRotoPaintTreeConcatenatableInternal: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.cpp#L3807
.. _RotoPaintPrivate::getOrCreateGlobalMergeNode: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.cpp#L3938
.. _3.0 NodeInputs.cpp: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/NodeInputs.cpp#L44
.. _EffectInstance::isNodeDisabledForFrame: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/EffectInstanceDefaultKnobs.cpp#L1113
.. _bc375de013: https://github.com/NatronGitHub/Natron/commit/bc375de0136c9fa6a9e413e5af31f6ca7af458a9
.. _b3e08d4748: https://github.com/NatronGitHub/Natron/commit/b3e08d47481833cda1c382c2ecdd29a50a66a417
.. _RotoPaintPrivate.h: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaintPrivate.h#L60
.. _RotoPaint.h, input counts: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/RotoPaint.h#L42

.. Links: Natron 2.6 (origin/RB-2.6)

.. _NodeGroup::notifyNodeActivated: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/NodeGroup.cpp#L1749
.. _Node::getInputInternal: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/NodeInputs.cpp#L244
.. _applyNodeRedirectionsUpstream: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/NodeInputs.cpp#L60
.. _NodeSerialization.cpp, children: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/NodeSerialization.cpp#L207
.. _TrackerNode.h: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/TrackerNode.h#L130
.. _Node::getPreferredInputInternal: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/NodeInputs.cpp#L1661
.. _Node.cpp, lifetime: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Node.cpp#L2235
.. _Node::isNodeDisabled: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Node.cpp#L6126
.. _RotoContext::refreshRotoPaintTree: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/RotoContext.cpp#L5980
.. _RotoPaint::render: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/RotoPaint.cpp#L1683
.. _RotoPaint::getRegionsOfInterest: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/RotoPaint.cpp#L1522
.. _ParallelRenderArgs.cpp, roto nodes: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/ParallelRenderArgs.cpp#L914
.. _RotoPanel.cpp, columns: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/RotoPanel.cpp#L83
.. _KnobTypes.h, KnobTable: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/KnobTypes.h#L1553
.. _TrackMarker.h: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/TrackMarker.h#L96
.. _TableModelView.h: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/TableModelView.h#L302
.. _TableView::dropEvent: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/TableModelView.cpp#L1383
.. _NodeSettingsPanel.cpp: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/NodeSettingsPanel.cpp#L133
.. _PyNode.h, parameters: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/PyNode.h#L176
.. _PyAppInstance.h, undo groups: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/PyAppInstance.h#L412
.. _Node.cpp, user knobs: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Node.cpp#L1275
.. _Node::shouldCacheOutput: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Node.cpp#L6609

.. Links: openfx-misc

.. _Merge.cpp, inputs: https://github.com/NatronGitHub/openfx-misc/blob/e7b2e4c5a7b2cd6a8c0cda3bf429bbc0010efc94/Merge/Merge.cpp#L304
.. _Merge.cpp, processing: https://github.com/NatronGitHub/openfx-misc/blob/e7b2e4c5a7b2cd6a8c0cda3bf429bbc0010efc94/Merge/Merge.cpp#L1010
.. _MergePlugin::isIdentity: https://github.com/NatronGitHub/openfx-misc/blob/e7b2e4c5a7b2cd6a8c0cda3bf429bbc0010efc94/Merge/Merge.cpp#L1743
.. _MergePlugin::getRegionOfDefinition: https://github.com/NatronGitHub/openfx-misc/blob/e7b2e4c5a7b2cd6a8c0cda3bf429bbc0010efc94/Merge/Merge.cpp#L1257
