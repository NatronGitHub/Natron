.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Channels, alpha and premultiplication
=====================================

An image in Natron is a set of *channels*: grayscale images of the same size,
each holding one value per pixel. Red, green and blue hold the color, and
the alpha channel usually holds the transparency. Values are floating-point
numbers: 0 is black (or fully transparent), 1 is white (or fully opaque), and
values below 0 or above 1 are kept.

Channels are grouped in *layers* (also called *planes*). The main one is
``Color.RGBA``. A multi-layer OpenEXR file from a 3D renderer can contain many
more, for example diffuse, specular, depth or motion vectors, and the Read
node gives access to all of them.

Viewing channels
----------------

The Viewer shows one layer at a time, and can display only one of its
channels. With the mouse over the Viewer, press :kbd:`R`, :kbd:`G`, :kbd:`B`
or :kbd:`A` to see the red, green, blue or alpha channel as a grayscale image,
:kbd:`Y` for the luminance, and the same key again to go back to RGB.
:kbd:`M` shows the image with its alpha as a red overlay, which is a quick way
to check a matte. The **Layer** menu of the Viewer selects the layer to
display. See :doc:`getstarted-environment-viewer` for all the controls.

Check the alpha channel often. Many problems in a composite, such as dark or
light edges, holes in a matte, or a background that shows through a
foreground, are easier to see in the alpha than in the color channels.

Choosing which channels a node processes
----------------------------------------

Most nodes that process colors have **R**, **G**, **B** and **A** checkboxes
at the top of their properties, which select the channels they modify. The
other channels are copied unchanged. These checkboxes are added by Natron to
every node that supports them, so the node reference pages do not list them.

In most color correction nodes (Grade, ColorCorrect, Add, Gamma, Saturation,
and others), **A** is unchecked by default: a color correction normally
changes the color of an element, not its shape, so it should leave the alpha
alone. Some, such as HueCorrect, have no **A** checkbox. Other nodes check
**A** by default, most of them because they are often used on mattes:
Invert, ColorMatrix, ColorLookup, Multiply, Clamp, Threshold, KeyMix, the
Draw nodes (Rectangle, Radial, Ramp, Roto), FrameBlend and Distortion, for
example. Check these checkboxes when you add a node.

The Merge node has the same kind of checkboxes for each input and for its
output. For example, to combine only the alphas of two images, uncheck **R**,
**G** and **B** in the output row, and connect the image whose colors you want
to keep to the **B** input.

Layers on nodes
---------------

The layers available in a project are those of its images, plus the
*default layers* listed in **Project Settings** > **Layers** >
**Default Layers**: ``Color.RGBA``, the motion vectors (``Backward``,
``Forward``) and the disparity (``DisparityLeft``, ``DisparityRight``). Add a
layer to this list to have it in the **Output Layer** menu of every node.

Most nodes process one layer at a time. At the bottom of their main tab, with
the mask and **Mix** controls, they have:

**Output Layer**
   The layer that the node processes and writes, ``Color.RGBA`` by default.
   The menu lists the layers of the node's main input (for example **B** for
   Merge), the layers the node produces, and the default layers. **New**, at
   the bottom of the menu, creates a layer: give it a name and one to four
   channels. The other layers of the main input go through the node
   unchanged.

**All Planes**
   Process every layer of the input, each one into the same layer of the
   output: for example, a Transform applied to an image and all its render
   passes. It is checked by default on Transform, Crop and similar nodes.
   While it is checked, the **R**, **G**, **B** and **A** checkboxes are
   hidden.
   Otherwise, they take the names of the channels of the **Output Layer**,
   and only those it has are shown.

**<input> Layer**
   For each connected input (for example **Source Layer**), the layer that
   the node reads from that input. **None** gives the node no image from that
   input. These menus are hidden while the input is disconnected, or while
   **All Planes** is checked.

Each **Mask** input (and each input that only takes an alpha) comes with a
checkbox, named after the input, and a channel menu. The checkbox is checked
when the input is connected (in a group, also when the input of the group that
leads to it is connected); uncheck it to ignore the input. The menu selects
the channel used as the mask, from any layer of that input (``Color.A`` by
default). Choosing **None** unchecks the checkbox, which is the same as
disconnecting the input. With the checkbox checked, **None** gives the node a
mask without an image, which masks the node's effect out everywhere: most nodes
then output their input unchanged. A project keeps the checkbox as it was
saved, and so do a copy and a PyPlug made by Export as PyPlug, except a project
saved by Natron 2.5 or earlier, which checks the checkbox of every connected
input when it opens, as Natron 2.5 does.

In a project saved by Natron 2.5 or earlier, a menu left at its default keeps
the default of Natron 2.5, the fifth entry of the menu, until you choose a
channel (resetting the menu to its default keeps it). An input that has no
fifth entry, such as an alpha-only or RGB mask, gets **None** with the checkbox
checked, so that the node's effect is masked out, as in Natron 2.5. When the
input gets a fifth entry, for example when the matte is or becomes RGBA, the
menu selects it, ``Color.A``, and keeps ``Color.A`` from then on, also on an
alpha-only input. Choose a channel to use the mask; to apply the node's effect
everywhere, uncheck the checkbox (a script that sets the menu to **None** also
unchecks it, as in Natron 2.5). Nodes added to the project get ``Color.A``.
Once Natron 2.6 has saved or copied the nodes, their menus follow the rules of
Natron 2.6: a **None** stays **None**, and a menu that was saved at its
default gets ``Color.A``.

Nodes that handle several layers themselves, such as Read, Write and
Shuffle, have their own layer parameters instead:

- the :ref:`Read node <fr.inria.built-in.Read>` outputs all the layers of
  a multi-layer file, such as an OpenEXR file from a 3D renderer. Its own
  **Output Layer** parameter selects the layer of the file that goes to the
  color channels (see :doc:`compositing-projects-readers`);
- the :ref:`Write node <fr.inria.built-in.Write>` writes the layer
  selected by **Layer(s)**, or all of them with **All Planes** (see
  :ref:`Layers and alpha <readers-layers>`);
- Shuffle builds a layer from channels of its inputs (below).

.. _channels-layer-conversion:

Layers with fewer channels
~~~~~~~~~~~~~~~~~~~~~~~~~~

A node that processes RGBA can read a layer that has fewer channels, for
example a depth pass selected in its **Source Layer** menu, or an alpha-only
image connected to its input. Natron converts it to RGBA:

- a one-channel layer that is not an alpha, such as ``depth.Z``, is copied
  into red, green, blue and alpha: a depth of 5 gives (5, 5, 5, 5);
- an alpha-only image (a matte), or a one-channel layer whose channel is
  ``A``, has no color: red, green and blue are 0, and its alpha is kept. This
  is also what a node gets when its layer menu selects such a layer;
- the channels that a layer does not have read as 0: a motion vector layer,
  which has two channels, gives red and green, and 0 in blue. A layer
  without an alpha channel, such as RGB, gets an alpha of 1, or of 0 in the
  background of a Roto or RotoPaint node, so that its shapes are drawn over
  it.

Roto and RotoPaint follow the same rules for their **Bg** input. The Viewer
shows a one-channel layer as a grey image.

The Read node does its own conversion when it reads a file, or a layer chosen
in its **Output Layer** menu, that has one channel. It outputs **Alpha** only
when that channel is the alpha of the file, or is named ``A`` or ``alpha``. A
channel named ``R``, ``G`` or ``B`` goes to that color channel, and any other
channel, such as a depth ``Z``, goes to red, green and blue (**RGB**): the
nodes below see a grey, opaque image. For a layer of a multi-layer file, to
get the value in the alpha too, as above, leave the Read node's **Output
Layer** alone and select the layer in the layer menu of the node that uses it.

In a project saved by Natron 2.5 or earlier, the project setting
:ref:`Natron 2.5 Alpha to Color <project-natron25-alpha-to-color>` is on,
and every one-channel image or layer, alpha or not, is copied into red,
green, blue and alpha, as Natron 2.5 did. The Project Settings panel of such
a project shows the setting, so that you can turn it off and compare.

Moving channels with Shuffle
----------------------------

The :ref:`Shuffle node <net.sf.openfx.ShufflePlugin>` (**Channel** menu)
builds an output layer from the channels of its two inputs, **A** and **B**.
For each output channel (**R**, **G**, **B** and **A**), choose an input
channel, such as ``A.Color.A``, or the constant ``0`` or ``1``. Typical uses:

- copy the matte produced by a keyer or a Roto node into the alpha of
  another image: connect the image to **B**, the matte to **A**, and set the
  output **A** to ``A.Color.A``;
- extract one layer of a multi-layer file, such as a render pass, into
  ``Color.RGBA`` so that the other nodes can process it;
- remove the alpha (set it to ``1``), or copy one channel to R, G and B to
  look at it.

The first use, channel by channel:

.. mermaid::
   :alt: A Shuffle node with the image on its B input and the matte on its A input. Its output R, G and B take B.Color.R, B.Color.G and B.Color.B, the colors of the image, and its output A takes A.Color.A, the alpha of the matte.
   :caption: Shuffle copies the alpha of a matte into an image.

   flowchart LR
       subgraph B["B input: the image"]
           BR["Color.R"]
           BG["Color.G"]
           BB["Color.B"]
       end
       subgraph O["Shuffle output: Color.RGBA"]
           OR["R"]
           OG["G"]
           OB["B"]
           OA["A"]
       end
       subgraph A["A input: the matte"]
           AA["Color.A"]
       end
       BR --> OR
       BG --> OG
       BB --> OB
       AA --> OA
       B ~~~ A

Shuffle moves values without changing them: it does not convert colorspaces
and does not premultiply. Its **Output Premult** parameter only sets the
premultiplication *state* that is passed to the nodes below it (see below).

Alpha, matte and mask
---------------------

These words are often used for the same thing, but they mean slightly
different things:

**Alpha**
   The fourth channel of an RGBA image. It can hold anything, but it usually
   holds the transparency of the image.

**Matte**
   The grayscale image that defines which part of a foreground is kept when it
   is placed over a background. It is often the alpha of the foreground, but
   it may also come from a keyer, a Roto node, or another image.

**Mask**
   A grayscale image that limits where a node has an effect. Most nodes
   have an optional **Mask** input (the arrow on the side of the node in the
   Node Graph): where the mask is 1 the node is fully applied, where it is 0
   the input passes through unchanged. **Invert Mask** reverses this, and
   **Mix** scales the effect everywhere.

In a matte, the white area that keeps the foreground is sometimes called the
*holdout* or *core*, and the black area that removes it the *garbage* or
*junk* area.

Premultiplication
-----------------

Natron, like most compositing applications, works with *premultiplied*
images (also called *associated alpha*): the red, green and blue values of
each pixel have already been multiplied by its alpha. Where the alpha is 0,
the color is black; where the alpha is 0.5, the color is half as bright as in
the original image.

Premultiplied images make compositing simple. The **over** operation of the
Merge node computes A + B × (1 - a), where *a* is the alpha of A: the
background is darkened where the foreground is opaque, then the
premultiplied foreground is added to it. This formula is only correct if A is
premultiplied. Filters such as Blur, and the filtering done by Transform,
also give correct edges only on premultiplied images: on unpremultiplied
images, the color of the transparent pixels leaks into the edges.

A consequence: in Natron, a pixel with zero alpha and a non-zero color is not
transparent. Merged over a background with **over**, its color is *added* to
the background. Applications that use unpremultiplied images, such as
After Effects, behave differently. Such pixels usually come from a color
correction applied to a premultiplied image, which brightened its black
background.

Premult and Unpremult
~~~~~~~~~~~~~~~~~~~~~

The :ref:`Premult <net.sf.openfx.Premult>` node (**Merge** menu) multiplies the
color channels by the alpha, and the :ref:`Unpremult <net.sf.openfx.Unpremult>`
node divides them by the alpha where it is between 0 and 1 (the other pixels
are left unchanged).
Their **By** parameter selects another channel to use instead of the alpha.

Each image also carries a *premultiplication state*, which tells the nodes
below whether it is premultiplied, unpremultiplied or opaque. Premult and
Unpremult set this state. The **Clip Info...** button of the Shuffle, NoOp,
Premult and Unpremult nodes shows the state of their inputs and output.

Rules of thumb
~~~~~~~~~~~~~~

**Unpremultiply before changing colors.**
   A color correction applied to a premultiplied image also changes the
   colors of the semi-transparent edges and of the black transparent area:
   brightening, for example, turns the transparent area gray, which shows
   as a "box" around the element once it is merged. Divide by the alpha,
   correct, then multiply again. The color nodes do this for you when their
   **(Un)premult** checkbox is checked: they divide the color by the alpha
   of their input, process it, and multiply it again by that same alpha.
   Where the alpha is 0 or less, the color comes out black, and where it is
   1 or more, the color is processed as it is. A pixel that has a color and
   a zero alpha, such as a glow, therefore loses its color: uncheck
   **(Un)premult** for such images. The alpha is left unchanged, even if
   **A** is checked, except in the nodes that write a matte into the alpha:
   HSVTool with an **Output Alpha** other than *Source* (its default is
   *Hue*), which then also leaves the color unpremultiplied, and
   ColorSuppress with an **Output** that stores the mask in the alpha.
   **A** is grayed out while **(Un)premult** is checked. To process the
   alpha as well, use an Unpremult node, then the color nodes with **A**
   checked, then a Premult node, which multiplies by the new alpha. Nodes
   in projects saved with Natron 2.5 keep the behavior they had there.

   The color corrections whose **A** is unchecked by default, or that have no
   **A**, set **(Un)premult** when you connect the **Source** input, as long
   as you have never changed it on that node: Add, ClipTest, ColorCorrect,
   Gamma, Grade, Quantize, Saturation, Exposure, HueCorrect, HueShift,
   Log2Lin, PLogLin, WhiteBalance, ColorSuppress, HSVTool, Crosstalk, Toe,
   Histogram, the color space conversions from and to RGB (such as
   RGBToHSV and HSVToRGB), and the OCIO nodes, OCIODisplay included. It is
   checked if the input is a premultiplied RGBA image, and unchecked
   otherwise (opaque, unpremultiplied, or not RGBA). It is not changed when
   a project is loaded. Clamp, Invert, ColorMatrix, ColorLookup, Multiply,
   RolloffContrast, Dither and Fill, whose **A** is checked by default,
   leave **(Un)premult** unchecked: check it yourself when you need it.

   The filters Blur, Laplacian, Sharpen, Soften, ChromaBlur, Bloom, ErodeBlur,
   EdgeDetect, DenoiseSharpen and the CImg filters leave **(Un)premult**
   unchecked, also when you connect their input. With it checked, they follow
   the same rule as the color nodes: the alpha is left unchanged, and **A** is
   grayed out. EdgeDetect with its **Output** set to *Alpha* is the exception:
   it computes the alpha from the processed channels, **(Un)premult** is
   grayed out, and **A** stays available. ErodeSmoothCImg, which is no longer
   in the menus, still checks **(Un)premult** when a premultiplied input is
   connected, and then filters the alpha too if **A** is checked.

**Premultiply once, before merging.**
   The **A** input of a Merge node must be premultiplied. Premultiplying
   twice darkens the soft edges, which shows as a dark fringe around the
   foreground. Check the **Output Mode** of the keyers: the default of the
   Keyer node, *Intermediate*, outputs the original colors, not
   premultiplied, with the key in the alpha, so it must be followed by a
   Premult node before merging. The *Premultiplied* mode does both at once.

**Filter and transform premultiplied images.**
   Blur, Transform, CornerPin and the other filters should process images in
   their premultiplied state, so that the colors of the transparent pixels
   do not bleed into the edges.

**Use the keyer for the matte only.**
   Most keyers can also output a composite over their **Bg** input. That
   leaves no room to correct the foreground (color, grain, edges) before it
   is merged, so it is usually better to use the keyer for its matte and to
   build the composite with Merge nodes downstream. See
   :doc:`compositing-keying`.

Reading and writing premultiplied images
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

By default, the Read node outputs premultiplied images (its **Output
Premult** parameter). If the file contains unpremultiplied colors, as PNG
files do, the Read node premultiplies them after converting their
colorspace. The **File Premult** parameter of the Read node tells it how the
file is stored. It is set from the file, but you can change it if the file
metadata is wrong, for example if the soft edges of an image look too dark
(it was premultiplied but is read as unpremultiplied, so it is premultiplied
twice) or too bright (the opposite).

The Write node does the reverse: for file formats that store unpremultiplied
colors, it divides by the alpha before converting the colorspace. Its
**Input Premult** parameter is set from its input, and normally does not need
to be changed.

Further reading
---------------

- `Premultiplication
  <https://web.archive.org/web/20210413043727/http://opticalenquiry.com/nuke/index.php?title=Premultiplication>`__
  and `Alpha Channel
  <https://web.archive.org/web/20220627015005/http://www.opticalenquiry.com/nuke/index.php?title=Alpha_Channel>`__,
  on the (archived) Optical Enquiry Nuke wiki. The node names are those of
  Nuke, but the principles are the same in Natron.
- T. Porter and T. Duff, `Compositing Digital Images
  <http://keithp.com/~keithp/porterduff/p253-porter.pdf>`__, SIGGRAPH 1984:
  the paper that introduced premultiplied alpha and the compositing operators
  of the Merge node.

See also
--------

- :doc:`tutorials-keying`: keying tutorials, which build mattes and
  premultiply the foreground with them.
- :ref:`evaluating-script-structure`: common premultiplication mistakes, among
  other bad practices.
- :doc:`tutorials-svgworkflow`: using the layers of an SVG file as separate
  images.
