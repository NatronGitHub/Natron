.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _tutorials-keying-luminance:

Pulling a matte without a green screen
======================================

A green screen is not the only way to separate an element from its
background. When the element is much brighter or much darker than what
surrounds it, its luminance alone gives a matte: a sky behind a landscape, a
white garment on a darker body, a lamp at night. This tutorial pulls such a
matte with the :ref:`Keyer <net.sf.openfx.KeyerPlugin>` node, refines it, and
uses it twice: to replace a sky, and to recolor a white garment. It ends with
the cases where a luminance matte is not enough.


.. tutorial-project:: keying-luminance

Replacing a sky
---------------

.. figure:: _images/tutorials-keying/luminance-sky.jpg
   :width: 650px
   :align: center
   :alt: A landscape under a pale sky, its luminance matte, the refined matte, and the landscape under a new cloudy sky

   Top: the plate, and the matte from Keyer with **Invert** checked. Bottom:
   the matte after Grade and ErodeBlur, and the landscape merged over a new
   sky. All the images are made in Natron, from generators.

The graph is::

    Read1 -> Keyer1 -> Grade1 -> ErodeBlur1 -> Premult1 -> Merge1 (A)
                                          new sky ----> Merge1 (B)

1. **Key the luminance.** Add a Keyer node (**Keyer > Keyer**) after the
   Read node of the plate. Its **Keyer Mode** is **Luminance** by default,
   and with the default **Softness** and **Tolerance** values its alpha is
   the luminance of the image: the bright sky is opaque, the dark landscape
   is transparent. Check **Invert**, so that the landscape, the element that
   you keep, becomes opaque. Press :kbd:`A` in the Viewer to look at the
   alpha.
2. **Crush the matte.** The alpha is now gray almost everywhere: the sky is
   not fully transparent and the landscape is not fully opaque. Add a
   :ref:`Grade <net.sf.openfx.GradePlugin>` node after the Keyer. At the top
   of its **Controls** tab, uncheck **R**, **G** and **B** and check **A**:
   Grade only processes the color channels by default. Then raise the
   **Black Point** until the sky is black in the alpha, and lower the
   **White Point** until the landscape is white, and check **Clamp White**
   so that the alpha stays at most 1. In the example, the alpha of the sky
   is below 0.4 and that of the landscape above 0.85: a Black Point of 0.5
   and a White Point of 0.75 separate them. Instead of Grade, you can also
   move the thresholds of the Keyer itself (**Softness (lower)**,
   **Tolerance (lower)**, **Center**...), whose description gives the curve
   they draw.
3. **Shrink and soften the edge.** The edge of a luminance matte often keeps
   a thin line of the bright background. Add an
   :ref:`ErodeBlur <eu.cimg.ErodeBlur>` node: a positive **Size** shrinks the
   matte (here 1 pixel), a negative one grows it, and **Blur** softens the
   edge (here 0.5). It only processes the alpha by default. ErodeBlur works
   best on a matte that is already crushed to black and white.
4. **Premultiply.** In its default **Output Mode**, *Intermediate*, the Keyer
   outputs the colors of the plate unchanged, with the matte in the alpha. Add
   a :ref:`Premult <net.sf.openfx.Premult>` node after the refined matte, so
   that the colors are multiplied by it.
5. **Merge over the new sky.** Connect the premultiplied landscape to the
   **A** input of a :ref:`Merge <net.sf.openfx.MergePlugin>` node (operation
   **over**, the default), and the new sky to its **B** input. In the
   example, the new sky is a blue :ref:`Ramp <net.sf.openfx.Ramp>` with
   clouds from :ref:`SeNoise <net.sf.openfx.SeNoise>` merged over it with
   the **screen** operation.

To soften the transition further, the
:ref:`EdgeBlur <fr.inria.EdgeBlur>` node blurs an image only along the edges
of its alpha: put it after Premult1, or on the result of the merge with the
matte connected to its **Matte** input and **External Matte** checked. The
new sky also changes the light of the scene: a Grade on the landscape, before
the Premult node, brings its colors closer to the new sky.

Checking the edges
~~~~~~~~~~~~~~~~~~

Look at the result at 100% and above, and check the matte with a high gamma
in the Viewer (the gamma slider, in the second row of the Viewer toolbar):
gray areas inside the landscape or in the sky show at once. Press :kbd:`M`
in the Viewer to see the alpha as a red tint over the image.

A bright or dark fringe around the landscape usually comes from the
premultiplication: the colors were multiplied by the matte twice (a
premultiplied keyer output followed by a Premult node: dark fringe), or not
at all (bright fringe, the old sky showing through the edge). See
:doc:`compositing-channels`.


Recoloring a white garment
--------------------------

The same matte can select a bright object for a color correction, instead
of cutting it out. For example, to make a white shirt black, or blue:

1. Add a Keyer node after the Read node, in **Luminance** mode, with
   **Invert** unchecked: the bright shirt is opaque. Crush the matte with a
   Grade node on the alpha, as above, so that only the shirt stays white.
2. Other bright parts of the image (a window, a white wall) are white in the
   matte too. Draw a rough shape around the shirt with a
   :ref:`Roto <fr.inria.built-in.Roto>` node: this is a *garbage matte*, which
   only has to exclude what is clearly not the shirt. Connect it to the
   **A** input of a Merge node set to the **mask** operation, and the
   crushed matte to its **B** input: the output alpha is the matte inside the
   shape, and 0 outside it. Animate the shape if the shirt moves.
3. Add a Grade node after the Read node, and connect the output of the Merge
   node to its **Mask** input. Lower its **Gain** to darken the shirt, or
   give **Gain** a color to tint it. Only the masked area changes. The
   shadows and folds of the shirt stay, because Grade multiplies the existing
   values.

The :ref:`HSVTool <net.sf.openfx.HSVToolPlugin>` node can also change the hue,
saturation and brightness of the masked area (see :doc:`tutorials-hsvtool`).
Very bright highlights that are clipped to white have no detail left: they
stay flat after the correction.


When to roto instead
--------------------

A luminance matte only works when the element and its background are
separated by their brightness. Draw the matte with Roto (see
:doc:`compositing-rotopaint`) instead, or combine both, when:

- parts of the element are as bright as the background (a white building
  against a white sky, reflections, specular highlights);
- the brightness changes during the shot (clouds passing, a camera that
  pans from shadow to sunlight), so that no threshold works for every frame;
- the edge is a hard, clean shape that a few Bezier points describe better
  than a threshold.

Hair, foliage and motion blur are hard to roto: keep the luminance matte
for them, and use a Roto shape for the solid core of the element, merged with
the luminance matte with the **max** or **screen** operation of a Merge node
(see :doc:`compositing-keying`, which shows how to combine mattes). The color
keyers (:ref:`HueKeyer <net.sf.openfx.HueKeyer>`,
:ref:`ChromaKeyer <net.sf.openfx.ChromaKeyerPlugin>`) also work on footage
without a screen when the element has a distinct color.


Further reading
---------------

These threads on the `pixls.us Natron forum
<https://discuss.pixls.us/c/software/natron>`__ discussed these techniques:

- `Replacing a sky
  <https://discuss.pixls.us/t/replacing-sky-almost-finished/46998>`__, by
  severak.
- `Making white clothes black
  <https://discuss.pixls.us/t/how-to-make-white-clothes-black/20789>`__, by
  jin_eld.

See also
--------

- :doc:`compositing-keying`: the keyer nodes, combining mattes, and spill.
- :doc:`compositing-channels`: alpha, mattes and premultiplication.
- :doc:`tutorials-keying-colorlookup`: refining a matte with curves instead
  of Grade.
