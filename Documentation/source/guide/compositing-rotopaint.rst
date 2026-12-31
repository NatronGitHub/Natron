.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Using Roto / RotoPaint
======================

Natron has two vector-based nodes for rotoscoping, rig removal, garbage mattes
and dust-busting: :ref:`Roto <fr.inria.built-in.Roto>` and
:ref:`RotoPaint <fr.inria.built-in.RotoPaint>`. You draw Bezier shapes, ellipses,
rectangles and paint strokes directly in the Viewer. Each shape has its own
color, opacity, feather, life time and 2D transform, shapes can be grouped in
layers, and every point can be animated.


Roto or RotoPaint?
******************

Both nodes share the same shapes, parameters and Viewer controls. The
differences are:

- **RotoPaint** adds the clone, reveal, blur, smear, dodge and burn brushes.
  Its default tool is the paint brush, and by default it draws into the R, G,
  B and A channels.
- **Roto** is meant for mattes. Its default tool is the Bezier tool, and by
  default it only draws into the alpha channel.

Both nodes have eleven optional inputs:

- **Bg**: the image the shapes and strokes are drawn over;
- **Bg2** to **Bg10**: other images, which the clone and reveal brushes can use
  as sources;
- **Mask**: limits where the node changes **Bg**, see `The Mask input`_.

To create the nodes, use the **Draw** group of the
:doc:`toolbar <getstarted-environment-toolbar>`, or press :kbd:`O` (Roto) or
:kbd:`P` (RotoPaint) in the Node Graph.

The tools only show in the Viewer while the node's Properties panel is open.


Roto (Mask)
***********

You can use Roto to mask things, as with the mask tools of other VFX software.
In the following example we mask the person in the picture:

1. Insert a Merge node.
2. Insert a Roto node.
3. Connect the B input of the Merge node to the footage.
4. Connect the A input to the Roto node.
5. Double-click the Merge node. In the Properties panel, set **Operation** to
   **mask** and make sure that all A channels are checked (this is the first
   thing to check if the result is not as expected).

.. image:: _images/compositing-rotopaint_01.png



6. Double-click the Roto node. The Viewer toolbar appears on the left side of
   the Viewer: select the Bezier tool.
7. Draw the Bezier directly in the Viewer. Click to add a sharp (cusp) point, or
   click and drag to add a smooth point and pull out its tangents.
8. Close the Bezier by clicking its first point or by pressing :kbd:`Enter`
   (drag from the first point, instead of clicking it, to close the shape and
   pull out the tangents of that point too):

.. image:: _images/compositing-rotopaint_02.png

9. To feather some parts, drag the feather points (see `Feather`_). To feather
   everything, raise the shape's **Feather** parameter, or add a Blur node
   between Roto and Merge.
10. To animate the mask, move to another frame in the Timeline and move the
    points: with auto-keying on (the default), a keyframe is set automatically.


Roto (Stencil)
**************

To invert the mask, change the **Operation** of the Merge node to **stencil**:

.. image:: _images/compositing-rotopaint_03.png


The Viewer toolbar
******************

The Viewer toolbar, on the left side of the Viewer, groups the tools by role. Click a
button to use its current tool, or click and hold it to choose another tool of
the same group. Each group has a keyboard shortcut, active while the mouse is
over the Viewer: the first press selects the group, the next presses cycle
through its tools.

.. list-table::
   :header-rows: 1
   :widths: 20 10 70

   * - Group
     - Key
     - Tools
   * - Selection
     - :kbd:`Q`
     - **Select All** (points, tangents, feather and shapes), **Select Points**
       (only the points of the shape itself), **Select Shapes**, **Select
       Feather Points**.
   * - Points edition
     - :kbd:`D`
     - **Add Points** (click a selected shape to insert a point; with a
       selection tool, :kbd:`Ctrl+Alt`-click a shape does the same, or
       :kbd:`Cmd+Alt`-click on macOS), **Remove
       Points**, **Cusp Points** (remove the tangents), **Smooth Points**,
       **Open/Close Shape**, **Remove Feather** (click a point).
   * - Shapes drawing
     - :kbd:`V`
     - **Bezier**, **Ellipse**, **Rectangle**.
   * - Paint brush
     - :kbd:`N`
     - **Solid** paint brush, **Pencil** (draws an open Bezier curve, drawn as
       a ribbon, that you can edit point by point later), **Eraser**.
   * - Clone (RotoPaint only)
     - :kbd:`C`
     - **Clone**, **Reveal**.
   * - Effect (RotoPaint only)
     - :kbd:`X`
     - **Blur**, **Sharpen** (an unsharp mask: adds half the difference
       between the image and its blur), **Smear** (blurs and drags the image
       along the pen direction).
   * - Merging (RotoPaint only)
     - :kbd:`E`
     - **Dodge** (brightens the image), **Burn** (darkens it).

When you use the eraser end of a graphics tablet pen in RotoPaint, the Eraser
tool is selected automatically.

Drawing shapes
--------------

- **Bezier**: click to add points, click and drag to set the tangents of the
  new point. Click the first point, or press :kbd:`Enter` or :kbd:`Esc`, to
  close the shape; drag from the first point to close it and set the tangents
  of that point. Selecting another tool also closes it.
- **Ellipse** and **Rectangle**: click and drag. Hold :kbd:`Shift` to draw a
  circle or a square, and :kbd:`Ctrl` (:kbd:`Cmd` on macOS) to draw from the
  center.

Editing shapes
--------------

With a selection tool, click a point or a shape to select it, or drag a
rectangle to select several points. The selected points get a bounding box
with handles to move and scale them. Hold :kbd:`Ctrl` (:kbd:`Cmd` on macOS)
to switch the handles to rotate and skew; they switch back when you release
the key.
These shortcuts work while the mouse is over the Viewer, and most of them are
also in the right-click menu of the Viewer:

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Key
     - Action
   * - :kbd:`Ctrl+A` (:kbd:`Cmd+A` on macOS)
     - Select all
   * - :kbd:`Ctrl+Alt`-click a shape (:kbd:`Cmd+Alt` on macOS)
     - Insert a point on the shape (with a selection tool)
   * - :kbd:`Backspace`
     - Remove the selected points or shapes
   * - :kbd:`Z` / :kbd:`Shift+Z`
     - Smooth / cusp the selected points
   * - :kbd:`Shift+E`
     - Remove the feather of the selected points
   * - :kbd:`Enter`
     - Open or close the selected shape
   * - :kbd:`Shift+L`
     - Lock the selected shapes
   * - keypad :kbd:`4` :kbd:`6` :kbd:`8` :kbd:`2`
     - Nudge the selection left, right, up, down
   * - :kbd:`T`
     - Show or hide the transform handle of the selected shapes

All these shortcuts can be changed in
**Edit > Preferences > User Interface > Shortcut Editor**. The tooltip of each
tool gives the shortcut of its group as it was when the node's tools appeared
in the Viewer: a change made later in the Shortcut Editor shows in the
tooltips of the nodes created afterwards, and in all of them once the project
is reopened.

The buttons above the Viewer
----------------------------

While a selection, points edition or shapes drawing tool is active, a row of
buttons above the Viewer controls how editing works:

- **Enable Auto-Keying** (on by default): any change to a point sets a
  keyframe at the current frame.
- **Enable Feather-Link** (on by default): moving a point also moves its
  feather point.
- **Display Feather** (on by default): show the feather curve, so that it can
  be edited.
- **Enable Sticky Selection** (off by default): clicking outside of any shape does not clear the
  selection.
- **Enable Ripple Edit**: moving a point moves it by the same amount at all its
  keyframes.
- **Add Keyframe** / **Remove Keyframe**: for the selected shapes, at the
  current frame.
- **Show Transform Handle**.


Painting with RotoPaint
***********************

When a paint tool is active, the buttons above the Viewer set the brush for the
**next** stroke. A stroke you have already painted keeps its own settings,
which you can change later in the **Stroke** tab of the Properties panel.

- **Stroke Color**, **Blending Mode** (how the stroke is merged; it changes
  with the tool, e.g. *over* for the solid brush, *color-dodge* for Dodge),
  **Opacity**, **Brush Size** and **Brush Hardness**.
- **Pressure Affects Opacity / Size / Hardness**: with a graphics tablet, the
  pen pressure changes these values along the stroke.
- **Build-Up**: the stroke builds up where it paints over itself.
- **Effect Strength** (Blur and Sharpen tools): the size of the blur, the
  full width at half maximum of a Gaussian, in pixels.
- **Multi-Stroke** (on by default): successive strokes painted with the same tool are added to
  the same item of the list. Select another tool to start a new item.
- **Life Time**: the frames where the next stroke is rendered (see `Strokes
  last one frame by default`_). The Pencil, which draws a shape, doesn't have
  it.
- **Auto-connect Viewer**: connect the Viewer directly to the RotoPaint node
  when a paint tool is used.

Paint strokes of projects made with Natron 2.5 and earlier keep the brush they
were painted with, and their Clone and Reveal strokes keep the filtering of
Natron 2.5 where they scale their source down: their **Downscale Filtering** is
*Supersampling* (new strokes get *Exact*). A few of them render differently:

- Smear strokes now smear (in Natron 2.5 they had no visible effect).
- A solid stroke with a blending mode such as *multiply* now changes the image
  only inside the stroke.

In the Viewer, the brush is drawn as a circle around the cursor. Hold
:kbd:`Shift` and drag to change the brush size, and :kbd:`Ctrl+Shift`
(:kbd:`Cmd+Shift` on macOS) and drag to change the opacity.

Cloning and revealing
---------------------

The **Clone** tool copies pixels from another place of a source image, the
**Reveal** tool copies them from the same place of another image (for example
a clean plate connected to **Bg2**). With these tools, the buttons above the
Viewer also show:

- **Source**: *foreground* (the painted result of the items below the stroke),
  *background* (the image connected to **Bg**, unpainted), or *background2* to
  *background10* (**Bg2** to **Bg10**). Choosing the Clone tool selects
  *foreground*, so that a Clone stroke over a shape copies the shape, the
  Reveal tool *background2*. Clone strokes of projects made with Natron 2.5
  and earlier keep their source.
- To set the clone offset, hold :kbd:`Ctrl` (:kbd:`Cmd` on macOS) and drag in
  the Viewer. The source is drawn as a second circle with a cross. **Reset
  Transform** sets the offset back to zero. After painting, the offset of each
  stroke can be edited (translate, rotate, scale, skew) in its **Clone** tab,
  with the **Filter**, **Black Outside** and **Downscale Filtering** of the
  transform (see :doc:`thenodes-common-properties`).
- **Time Offset** and **Time Offset Mode**: clone from another frame, either
  at an absolute frame number or relative to the current frame.

With the *foreground* source, a clone stroke copies what the strokes and
shapes below it in the list have painted over **Bg**, not only **Bg** itself.

Strokes last one frame by default
---------------------------------

A new stroke only exists at the frame where it was painted: its **Life Time**
is **Single**, and its **Frame** is the current frame. This is what you want
when you paint out dust or scratches frame by frame. To keep the next strokes
on all frames (for example to paint out a fixed object in a locked-off shot),
choose **All** in the **Life Time** menu above the Viewer before painting
them; **From start** and **To end** keep them up to, or from, the frame where
they are painted. The **Life Time** of a stroke already painted can be changed
in the Properties panel (see `Life time`_).


The shapes and strokes list
***************************

The bottom of the Properties panel lists all the items of the node: layers,
shapes and strokes. Selecting an item there selects it in the Viewer, and the
parameters above the list (**Shape**, **Stroke**, **Clone** and **Transform**
tabs) apply to the selected items.

- Items are rendered from the bottom of the list to the top: the first item of
  the list is drawn last, over all the others. Drag and drop items to reorder
  them or to move them to another layer.
- The columns show, for each item: its **Label** (double-click to rename), a
  visibility toggle, a lock (a locked item cannot be edited in the Viewer), the
  compositing **Operator** (how the item is merged with the items below it,
  e.g. *over*), the overlay color (the color of the curve in the Viewer, which
  does not change the output) and the shape **Color**. A blending mode
  (*multiply*, *plus*, *min*, *overlay*...) changes the image inside the item
  only: it blends the image below with the item's color (*minus* subtracts the
  color from the image), mixed by the item's alpha (with its opacity and
  feather), and leaves the image unchanged outside it.
- The **+** and **-** buttons under the list add a layer and remove the
  selected items. Right-click an item to add a layer, delete, cut, copy, paste
  or duplicate items. Copy and paste work within the list of one node only:
  to reuse the shapes of a Roto node in another one, copy the whole node in
  the Node Graph (:kbd:`Ctrl+C`, :kbd:`Ctrl+V`) and delete the shapes that the
  copy doesn't need. Asked on the pixls.us forum: `How can i copy one roto
  selection from one roto node to another roto node
  <https://discuss.pixls.us/t/how-can-i-copy-one-roto-selection-from-one-roto-node-to-another-roto-node/47379>`__,
  by iemby.
- The **Spline keyframe** row above the list shows the keyframes of the
  selected shapes, with buttons to go to the previous or next keyframe, to add
  or remove a keyframe at the current frame, and to remove all the animation of
  the selected shapes.


Shape parameters
****************

Feather
-------

The **feather** of a shape is a soft edge, which fades from the shape color
to transparent. It can be set in two ways:

- The **Feather** parameter adds the same distance (in pixels, 1.5 by
  default) all around the selected shapes. **Fall-off curve** sets the profile
  of the edge, from its outer edge to the shape: **Linear** (the default),
  **Ease in**, **Ease out** or **Smooth**; the corners of the feather are
  bevelled. **Feather fall-off** is the exponent of that curve: above 1, the
  edge fades out faster from the shape. Projects saved by Natron 2.5 and
  earlier open with the **Natron 2.5** curve, the feather they were made with
  (about the square of Linear, with rounded corners); it can also be chosen in
  the menu, to give a shape that look.
- Each point of a Bezier also has a feather point. With **Display Feather**
  on, drag the feather points, or the feather bars that connect them to the
  shape, to make the feather wider in some places. Hold :kbd:`Shift` when you
  start dragging a feather bar to move all the feather points of the shape by
  the same distance, each along its own bar. **Remove Feather** (in the
  points edition tools, or :kbd:`Shift+E`) puts the feather points back on the
  shape. To move all of them to the other side of the shape, inside or
  outside, right-click the shape and choose **Reverse Selected Item(s)
  Feather**; each one stays at the same distance from the shape. Where the
  shape is narrower than its feather, as on a thin arm, the reversed feather
  points end beyond its other side, and don't make an inward feather there.
  The command also changes the sign of the **Feather** parameter of the shape,
  at each of its keyframes, so that the whole feather changes sides, that of a
  new shape included. It leaves the parameter as it is when an expression or a
  link gives its value.

A feather point can also be pulled **inside** the shape, or the **Feather**
parameter set to a negative distance: the shape then fades out from the
feather to its edge, instead of staying opaque up to the edge.
Where the feathers of two parts of a shape overlap (a narrow gap, a concave
corner, crossing feather points), they blend smoothly, without a hard edge.

Open shapes
-----------

An open shape (a Bezier left open, or a curve drawn with the **Pencil**) is
drawn as a ribbon along its curve: opaque over **Width** pixels on each side
of the curve (10 by default), with rounded corners. **Start Type** and **End
Type** set its two ends: **Rounded** (a half disc, the default) or
**Square** (cut across the curve at its end point). Its edge is antialiased.
The brush parameters (**Brush Size**, **Brush Spacing**, **Brush Hardness**,
**Build-up** and the pressure options) don't apply to a ribbon and are
disabled while one is selected.

The width and the feather of the ribbon can vary along the curve. Each point
has a width, a factor of **Width** (1 by default), and a feather, a number of
pixels over which the ribbon fades out past its opaque part (0 by default);
both are interpolated along the curve between the points. In the Viewer,
right-click a selected point of an open shape and choose **Widen Ribbon at
Selected Point(s)** or **Narrow Ribbon at Selected Point(s)** to multiply or
divide its width by 1.25. From Python, the
:meth:`~NatronEngine.BezierCurve.setPointOpenSplineWidth` and
:meth:`~NatronEngine.BezierCurve.setPointOpenSplineFeather` methods of the
shape set them.

**Visible portion** (in the **Stroke** tab) draws only
part of the length of the ribbon, from its start to its end as fractions of
the length of the curve: animating its end from 0 to 1 draws the ribbon
progressively along the curve (a write-on). Each end of the visible part
keeps its **Start Type** or **End Type**.

Open shapes of projects, copies and PyPlugs that Natron 2.5 and earlier saved,
which have the **Natron 2.5** fall-off curve, are painted with the brush, as
Natron 2.5 painted them: the brush parameters apply to them, and **Width**,
**Start Type** and **End Type** are disabled. Their width is not read from a
Python script either: a script written for Natron 2.5 that sets the brush size
of an open shape doesn't change the width of a ribbon.

Inverted shapes
---------------

**Inverted** (in the **General** tab of a closed shape) draws everything
outside the shape and nothing inside it: 1 outside and 0 inside, before the
shape's opacity and color. It covers the format of the node, the format of
**Bg**, or the **Output Format** without **Bg**, and nothing past it. In
the list of shapes and strokes of the Properties panel, a click in the
inversion column (its header has the Inverted icon) switches it for the
selected closed shapes. It doesn't apply to open shapes or paint strokes.

Life time
---------

**Life Time** sets the frames where an item is rendered: **All**, **Single**
(only at **Frame**), **From start** (up to **Frame**), **To end** (from
**Frame**), or **Custom**, which uses the animation of the **Activated**
parameter. New shapes are rendered on all frames, new strokes at the frames
chosen in the **Life Time** menu above the Viewer (a single frame by default).

Transform
---------

The **Transform** tab moves, rotates, scales and skews the selected items
without changing their points. Since the transform can be animated, it can be
linked to a Tracker (see :doc:`compositing-tracking`) to make a shape follow an
object.

Motion blur
-----------

A shape moves when its points or its transform are animated. The **Motion
Blur** tab blurs it along that motion: the shape is rendered at several times
while the shutter is open, and the renders are averaged, so that a pixel that
the shape covers during half of the shutter gets half of its alpha. Its
**Mode** says how: *Per-Shape* (the default) blurs each shape with its own
settings, and *Global* blurs all of them with the node's (see `Global motion
blur`_).

In the Per-Shape mode, **Motion Blur** turns the blur of the selected shapes
on. It is off by default, and off in the projects saved by Natron 2.5 and
earlier. Each shape has its own settings:

- **Samples** sets how many renders are averaged: floor(20 × Samples), at
  evenly spaced times over the shutter (20 for 1, the default). Below 0.05
  (0 included), the shape is rendered once, at the current frame, without
  blur. Increase it if the steps between the renders of a fast shape show.
- **Shutter** is how long the shutter stays open, in frames (0.5 by default;
  0 renders no blur).
- **Shutter Offset** says when it opens: *Centered* (the default) centres it
  on the frame, *Start* opens it at the current frame, *End* closes it at the
  frame, and *Custom* opens it **Custom Offset** frames from the frame (-1 is
  one frame before it).

Closed shapes and the open shapes drawn as a ribbon are motion blurred; paint
strokes, and the open shapes painted with the brush (those with the
**Natron 2.5** fall-off curve), are not. Each shape is blurred on its own and
then merged with the others: where the blurred edges of two shapes that move
together overlap, they combine as two semi-transparent shapes, not as one
moving shape, and the seam between them may show.

Global motion blur
~~~~~~~~~~~~~~~~~~

In the *Global* mode, the node renders all its shapes over the background at
each time of the shutter, and averages the renders. Shapes that move together
and overlap then blur as one moving shape, without a seam. The shapes' own
motion-blur settings are ignored, and the node's apply to every shape: the
**Samples**, **Shutter**, **Shutter Offset** and **Custom Offset** at the
bottom of the Motion Blur tab, which work as the shapes' do, with the same
defaults. They are enabled in the Global mode only. The background (the Bg
input) and the paint strokes are not blurred: they stay at the current frame.
A clone stroke reads its source at the current frame plus its time offset, and
a reveal stroke reads the Bg2 to Bg10 inputs at the current frame. A stroke
that reads the shapes below it (blur, sharpen, smear, dodge, burn, or a clone
or reveal from the foreground) sees them blurred, so its effect blends with
the blur around it. Lifetimes are judged at the current frame: a shape that
exists at that frame is blurred over the whole shutter. While a stroke is
being painted, the node renders the current frame alone, and the shapes are
blurred again when the stroke is released. The Global mode is slower than the
Per-Shape mode, since every shape is rendered at every time of the shutter. An
expression on the Mode changes the sample times but not the way the Bg is
read: set the Mode by hand.

Merging with the background
***************************

The node first draws all its items over a black and transparent image, from
the bottom of the list to the top, each with its own color, opacity and
operator. The result is then merged over the **Bg** input, if it is connected.

- The **R**, **G**, **B** and **A** checkboxes at the top of the **General**
  tab choose the channels the node draws into. Roto only draws into alpha by
  default, so its shapes do not change the colors of the image; RotoPaint
  draws into all four channels.
- **Premultiply** multiplies the red, green and blue output by the alpha that
  the shapes and strokes draw over a transparent image (**Premultiply by**:
  *Shapes*), so that the colour is black outside them; the alpha of the output
  is unchanged (outside the shapes, that of **Bg**). Use it only if **Bg** is
  opaque or unpremultiplied, and only alpha is drawn. The projects, copies and
  PyPlugs that Natron 2.5 and earlier saved open with *Output alpha*, the alpha
  of the output (the background's included), which they were made with; a
  PyPlug written by hand gets *Shapes*. A preset saved by Natron 2.5 leaves
  **Premultiply by** as it is on the node.
  For example, to cut a person out of a plate: connect the plate to **Bg** of
  a Roto node, draw the person's outline (Roto only draws alpha), and check
  **Premultiply**. The output is the person over black. Its alpha is the
  plate's outside the person: with the plate's alpha set to 0 (with a
  Shuffle, for example), it is the person's alpha, and the output is ready to
  be merged *over* a new background; with an opaque plate, it stays 1.
- **Output Format** sets the format of the output when **Bg** is not
  connected: *Project* (the default) follows the project format, *Format*
  uses the format chosen next to it, and *Inputs* takes the format of the
  first input that is connected, in input order (**Bg2** to **Bg10**, then
  **Mask**), or the project format without one, as Natron 2.5 and earlier
  did: the projects, copies and PyPlugs that they saved open with *Inputs*.
  With **Bg**, the output has the format of **Bg**.
- **Clip To** sets the region the output is clipped to; outside it, the
  output is black and transparent. The output covers **Bg** and the shapes
  and strokes, clipped to: nothing (*No Clip*), the region of definition of
  **Bg** (*BBox*; no clip without **Bg**), the format of **Bg** (*Format*,
  the default; the **Output Format** without **Bg**), or the union or the
  intersection of the two (*Union BBox+Format*, *Intersect BBox+Format*; the
  format without **Bg**). It applies only at the frames where a shape or a
  stroke is drawn: otherwise, **Bg** goes through unclipped. With an image on
  the **Mask** input, the mask mixes the clipped output with **Bg** (see
  `The Mask input`_), outside the region too: where the mask is black, the
  output is **Bg**, and where it is white, it is black outside the region. A
  **Mix** below 1 mixes the clipped output with **Bg** in the same way. The projects,
  copies and PyPlugs that Natron 2.5 and earlier saved open with *No Clip*,
  which they were made with; a PyPlug written by hand gets *Format*. A preset
  saved by Natron 2.5 leaves **Clip To** as it is on the node.

The Mask input
--------------

When an image is connected to the **Mask** input, and **Mask** is checked in
the Properties panel (with the channel to use, alpha by default, next to it),
the node only changes **Bg** where the mask is white: where the mask is
black, the output is **Bg** unchanged, and in between the two are mixed. The
**Mix** parameter does the same for the whole image: at 0 the output is
**Bg**, at 1 the full result. Without a **Bg** input, the shapes are drawn
only where the mask is white, over black and transparent.

Using a shape as a mask
-----------------------

To use a Roto shape as a mask for another node, connect the Roto node to the
**Mask** input of that node, or merge it as shown in `Roto (Mask)`_. To
combine a shape with a keyed matte, see :doc:`tutorials-keying-luminance`. See also
:doc:`compositing-merge` and :doc:`compositing-channels`.

.. note:: Natron 2.6 has no B-spline shapes. To invert a whole matte
   rather than one shape (see `Inverted shapes`_), use the **stencil** or
   **out** operation of a :ref:`Merge <net.sf.openfx.MergePlugin>` node, or an
   :ref:`Invert <net.sf.openfx.Invert>` node.
