.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _tutorials-hsvtool:

HSVTool
=======

The :ref:`HSVTool <net.sf.openfx.HSVToolPlugin>` node adjusts the hue,
saturation and brightness of an image. It converts each pixel from RGB to HSV
(hue, saturation, value), applies the adjustments, and converts the result
back to RGB:

- **Hue** is the color itself (red, green, blue…), measured in degrees around
  the color wheel: red is 0, green is 120 and blue is 240.
- **Saturation** is the purity of the color: gray has zero saturation.
- **Brightness** (the "value" of HSV) is how light the color is.

Each of the three groups of parameters has a **Range** that limits the
adjustment to the colors inside it, and a **Range Rolloff** that softens the
limit.

Common uses of HSVTool are:

#. secondary color correction, or replacing one color with another, with the
   **Src Color** and **Dst Color** color pickers;
#. pulling a key (a matte) from a range of hues, saturations and brightnesses;
#. shifting all the colors of the image, with **Hue Rotation**.

.. figure:: _images/hsvtool_01.png

   The **Src Color** and **Dst Color** parameters of HSVTool.

In the screenshots below, a ColorWheel stands in for a photograph. They
were made with a single pixel picked as **Src Color**,
without changing the ranges by hand. The **Output Alpha** parameter controls
what is written to the alpha channel, so the matte changes with it.

.. figure:: _images/hsvtool_02.png

   A color replacement: one orange pixel was picked as **Src Color**, and a
   blue **Dst Color** was chosen. The orange hues of the ColorWheel become
   blue.

.. tutorial-project:: hsvtool

Adjusting the ranges
--------------------

.. figure:: _images/hsvtool_03.png

   The HSVTool properties after picking the **Src Color**.

Picking **Src Color** sets the **Hue Range**, **Saturation Range** and
**Brightness Range** around that color, and sets **Hue Range Rolloff** to
50, **Saturation Range Rolloff** to 0.3 and **Brightness Range Rolloff** to
0.3. You can then widen or narrow each range to limit the effect.

.. figure:: _images/hsvtool_04.png

   The **Output Alpha** menu.

The following screenshots show the alpha channel for different **Output
Alpha** settings, with the same **Src Color**.

.. figure:: _images/hsvtool_05.png

   The source, and the alpha channel with **Output Alpha** set to **Hue**.

.. figure:: _images/hsvtool_06.png

   The source, and the alpha channel with **Output Alpha** set to
   **Saturation**.

.. figure:: _images/hsvtool_07.png

   The alpha channel with the four **min** settings of **Output Alpha**.

Low-resolution or heavily compressed footage gives a noisy matte, which
makes color replacement and secondary corrections harder. The blue channel is
usually the noisiest. Blurring it by one or two pixels before HSVTool, with
:ref:`CImgBlur <net.sf.cimg.CImgBlur>` or :ref:`CImgDenoise <net.sf.cimg.CImgDenoise>`,
can help, but not always. Saturation and brightness can only be pushed so far
before the image breaks up. HSVTool also needs color in its input: it can
output a grayscale image or a matte, but it can't select anything in a
grayscale input.

Using HSVTool as a keyer
------------------------

HSVTool can pull a key, like :ref:`ChromaKeyer <net.sf.openfx.ChromaKeyerPlugin>`
and :ref:`Keyer <net.sf.openfx.KeyerPlugin>`, but its matte is the other way
around: the selected color is white (opaque) in the alpha channel, while a
keyer makes the key color black (transparent). It also selects colors in HSV,
while ChromaKeyer works in Y'CbCr.

For comparison, here is a ChromaKeyer pulling a key from a green screen (in
the tutorial's project, a Constant of the green-screen color with a Radial
over it stands in for the plate):

.. figure:: _images/hsvtool_08.png

   The green screen, and the alpha channel of the ChromaKeyer.

The ChromaKeyer properties below: the **Key Color** was picked on the green
screen, and the **Acceptance Angle** keeps its default. On compressed footage,
whose greens spread around the key color, a larger angle may be needed.

.. figure:: _images/hsvtool_09.png

   The ChromaKeyer properties.

ChromaKeyer removes the green and makes it black and transparent. **Key
Lift** and **Key Gain** clamp the blacks and whites of the matte. The matte
can also be used, inverted, as a holdout matte, or as a mask for other
effects.

.. note::

   A holdout matte is a part of the image that the keyer must not key. It is
   often used for areas of the foreground with colors close to the key color.

The same green screen, keyed with HSVTool. The selected color (the green
screen) is white in the alpha channel:

.. figure:: _images/hsvtool_10.png

   The green screen, and the alpha channel of HSVTool with **Output Alpha**
   set to **min(all)**.

The HSVTool properties: **Src Color** was picked on the green screen, which
set the **Hue**, **Saturation** and **Brightness** ranges.

.. figure:: _images/hsvtool_11.png

   The HSVTool properties of the keyer.

To use HSVTool as a keyer, set **Output Alpha** to **min(all)** (the default
is **Hue**), view the alpha channel, and adjust the hue ranges first, then
the saturation and brightness ranges, with their rolloffs.

**Output Alpha** has eight settings: **Source** (the alpha of the input is
kept), **Hue**, **Saturation**, **Brightness**, **min(Hue,Saturation)**,
**min(Hue,Brightness)**, **min(Saturation,Brightness)** and **min(all)**.
Only **Source** does not make a matte; color replacement and corrections
still work with it.

.. figure:: _images/hsvtool_12.png

   Two HSVTool nodes keying the same input with different **Output Alpha**
   settings: **Hue** in the middle, **min(Hue,Saturation)** on the right.
   On this clean plate, both give the same matte; on compressed footage,
   they give quite different results.

.. figure:: _images/hsvtool_13.png

   The node graph of the keyers, with a ColorLookup after the **Hue** one,
   and the ColorLookup properties.

.. note::

   To refine the edges of the matte, add a
   :ref:`ColorLookup <net.sf.openfx.ColorLookupPlugin>` node after HSVTool
   (see :doc:`tutorials-keying-colorlookup`). To key a range of hues with
   curves, see also :ref:`HueKeyer <net.sf.openfx.HueKeyer>` and the
   :doc:`Hue Keyer tutorial <tutorials-keying-huekeyer>`.

See also
--------

- :doc:`compositing-color`: the other color correction nodes.
- :doc:`compositing-evaluating-color`: checking the values of the image in the
  Viewer.
- :doc:`compositing-keying`: the keyer nodes, and how to combine mattes.
