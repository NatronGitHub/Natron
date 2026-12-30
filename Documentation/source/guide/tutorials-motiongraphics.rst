.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _tutorials-motiongraphics:

Motion graphics basics
======================

Natron is a compositor, but its generators, keyframes and expressions are
enough for simple motion graphics: titles, animated shapes, organic
movements and transitions. This tutorial shows a few techniques that come
back often. Each one uses only nodes that are bundled with Natron.

See :doc:`getstarted-environment-anim` for keyframes, the Curve Editor and
the Dope Sheet, and :doc:`compositing-exprs` for expressions.


.. tutorial-project:: motiongraphics

Revealing a title behind a line
-------------------------------

.. figure:: _images/tutorials-motiongraphics/reveal.jpg
   :width: 650px
   :align: center
   :alt: Four frames of a title that rises from behind a horizontal white line

   Frames 1, 12, 16 and 20: the title rises from behind the line, and is only
   visible above it.

The title slides up from behind a line, as if the line were the edge of a
slot. The graph is::

    Text1 -> Transform1 -> Merge1 (A)
    Background --------> Merge1 (B)
    Rectangle1 --------> Merge1 (Mask)    Merge1 -> Merge2 (B)
                                           Line ---> Merge2 (A)

1. Create a :ref:`Text <net.fxarena.openfx.Text>` node (**Draw > Text**),
   type the title in **Text**, choose the font, its size and its color.
   Place the text with its handle in the Viewer.
2. Add a :ref:`Transform <net.sf.openfx.TransformPlugin>` node after it, and
   animate its **Translate**: at the last frame of the move (frame 20 in the
   example), set a keyframe with the title at its final place, above the
   line; at the first frame, move the title down until it is completely
   below the line. Animating a Transform node after the Text node, rather
   than the Text node itself, keeps the move separate from the layout of the
   text.
3. Merge the moving title (**A** input) over the background (**B** input)
   with a :ref:`Merge <net.sf.openfx.MergePlugin>` node. The output of Merge
   has the format of its **B** input, so connect the background, which has
   the format of the shot, to **B**.
4. Create a :ref:`Rectangle <net.sf.openfx.Rectangle>` node that covers
   everything above the line, and connect it to the **Mask** input of the
   Merge node: the title is only merged where the rectangle is white. Below
   the line, the background stays unchanged, so the title seems to come out
   from behind it.
5. Draw the line itself with a thin Rectangle (for example 8 pixels high),
   merged over the result with a second Merge node.

The same setup with an animated Rectangle (keyframe its **Size**) instead of
an animated title makes a *wipe*: the title is revealed from left to right.
To ease the move in and out, select the keyframes of the Transform in the
Curve Editor and press :kbd:`Z` (Smooth interpolation), or drag their
tangents.


A smooth wiggle and a slow flicker
----------------------------------

Expressions can add small, organic movements without keyframes. The
:ref:`ExprUtils <ExprUtils>` class has noise functions that change smoothly
over time. For example, to make a title or a logo float gently, set this
expression on the x dimension of the **Translate** of a Transform node
(right-click the parameter, **Set expression...**)::

    30 * NatronEngine.ExprUtils.snoise((frame * 0.1, 0.0, 0.0))

and this one on the y dimension::

    30 * NatronEngine.ExprUtils.snoise((frame * 0.1, 7.0, 0.0))

``snoise`` returns a value that varies smoothly, mostly between -0.5 and 0.5
and rarely beyond about -0.7 and 0.7, so the element moves by about 15
pixels, and at most about 20. ``frame * 0.1`` sets the speed (a larger
factor moves faster), and the second number (0 and 7) makes the
two dimensions move differently.

For a slow flicker of a light or a neon title, use the same function on the
**Multiply** of a :ref:`Grade <net.sf.openfx.GradePlugin>` node, with
**Set expression (all dimensions)**::

    1 + 0.4 * NatronEngine.ExprUtils.snoise((frame * 0.05, 3.0, 0.0))

Why not ``random()``? ``random(min, max, frame, seed)`` gives a value that
does not depend on the value at the previous frame: the element jumps to a
new place at every frame, which looks like a jitter, not like a movement.
It is the right choice for a fast flicker or a broken-light effect, and
noise is the right choice for anything that should move smoothly. See
:doc:`compositing-exprs` for both functions.


.. _tutorials-motiongraphics-clouds:

Evolving clouds and smoke
-------------------------

For a texture that changes over time, such as clouds, smoke or a moving
water surface, use :ref:`SeNoise <net.sf.openfx.SeNoise>`
(**Draw > SeNoise**) rather than Plasma:

- the noise of SeNoise is a slice of a 3D noise, and its **Z Slope** moves
  that slice at each frame: 0 gives a constant pattern, small values (0.01 to
  0.05) a pattern that evolves slowly and smoothly, 1 a new pattern at every
  frame;
- **Noise Size** sets the size of the features, and the **FBM** noise type
  (the default) with more **Octaves** adds finer details;
- animate **Translate** in the **Transform** tab of SeNoise to make the
  clouds drift.

:ref:`Plasma <net.sf.cimg.CImgPlasma>` can only give the same pattern on
every frame (with **Static Seed**, the default) or a completely new one at
each frame: it cannot evolve smoothly. Color the noise with a Grade node, or
use it as the alpha of a white Constant over a sky.


Squash and stretch
------------------

A bouncing shape looks alive when it squashes on impact and stretches while
it moves fast. Put the shape (a Roto shape, a Radial, an image with alpha)
through a Transform node:

1. Set the **Center** of the Transform at the point where the shape touches
   the ground, so that it squashes against the ground rather than around its
   middle.
2. Animate the x and y of **Scale** separately (click the button next to
   **Scale** to show both fields, and leave **Uniform** unchecked): at the
   impact, for example, 1.3 in x and 0.7 in y; in the air, 0.9 in x and 1.15
   in y; back to 1 and 1 at rest. Keeping the product of the two values close
   to 1 keeps the volume of the shape.
3. Animate **Translate** for the bounce itself, or use a second Transform
   node for it, to keep the two motions apart.

Set the timing in the Dope Sheet (squash and stretch last only a few
frames), and shape the values in the Curve Editor: an impact is fast (Linear
or Break keyframes), the fall and the rise slow down at the top of the bounce
(Smooth keyframes). The Dope Sheet and the Curve Editor only list the nodes
whose properties panel is open: if a node is missing, open its properties
panel.

To squash an object filmed on a plain background, first separate it from the
background with a matte (see :doc:`tutorials-keying-luminance` for a
background that is white or black, and :doc:`tutorials-keying` for a
colored screen).


A zoom transition
-----------------

To go from one shot to the next with a fast zoom:

1. Add a Transform node after each shot. On the first shot, animate
   **Scale** from 1 to 3 over the last 6 frames of the shot. On the second
   shot, animate it from 0.3 to 1 over its first 6 frames. The default
   **Center** of a Transform is the middle of the format, so both shots zoom
   on the middle of the frame.
2. Set **Motion Blur** to 1 in both Transform nodes: the zoom then blurs
   along the motion, which hides the cut.
3. Join the two shots with a :ref:`Dissolve <net.sf.openfx.DissolvePlugin>`
   node: connect the first shot to input **0** and the second one to input
   **1**, and animate **Which** from 0 to 1 over 2 or 3 frames, at the middle
   of the zoom.

See :doc:`compositing-time` to shift the second shot in time, so that the
two shots overlap during the transition.


Further reading
---------------

These threads on the `pixls.us Natron forum
<https://discuss.pixls.us/c/software/natron>`__ asked about these
techniques:

- `Revealing a text, toaster style
  <https://discuss.pixls.us/t/reveal-text-toaster-style/25225>`__, by dhn.
- `The timing of a random expression
  <https://discuss.pixls.us/t/how-to-determine-the-animation-time-of-a-random-expression/12858>`__,
  by walberth.
- `Animating Plasma <https://discuss.pixls.us/t/how-to-animate-plasma/12032>`__,
  by Adam_Earle.
- `Squashing an irregular object on a white background
  <https://discuss.pixls.us/t/how-to-squish-an-irregular-object-against-a-white-background-in-natron/12445>`__,
  by cornflakes.
- `Nodes missing in the Dope Sheet
  <https://discuss.pixls.us/t/natron-project-problem-in-dope-sheet/9382>`__,
  by Sitemap.
- `Transitions <https://discuss.pixls.us/t/natron-magic-transitions/8386>`__,
  by AjFaust.

See also
--------

- :doc:`getstarted-environment-anim`: keyframes, interpolation, the Curve
  Editor and the Dope Sheet.
- :doc:`compositing-exprs`: expressions, ``random()`` and noise.
- :doc:`compositing-merge`: the Merge node, its inputs and its operations.
