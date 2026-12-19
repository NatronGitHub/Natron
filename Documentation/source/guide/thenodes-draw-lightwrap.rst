.. for help on writing/extending this file, see the reStructuredText cheatsheet
    http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Lightwrap Node
==============

LightWrap helps composite an object over a background by spreading the light of the background over the edges of the object, as if it were reflected there.

Input A is the foreground image and its matte, and input B is the background to use for the wrapping effect.

The output of LightWrap should then be composited over the background to give the final composite.

    
.. image:: _images/TheNodes-Draw/nodes-draw-lightwrap-compare.gif
    
Usage
--------

.. image:: _images/TheNodes-Draw/nodes-draw-lightwrap-interface.gif

Increase **FGBlur** and **Intensity** to make the light wrap more visible.

Increase **Diffuse** and **BGBlur** to make the light wrap softer, that is, to remove details of the background from it.

The settings are easier to adjust with **Generate Wrap Only** checked.

.. image:: _images/TheNodes-Draw/nodes-draw-lightwrap-wrap_only.gif

This also lets you control exactly how the light wrap is composited onto the
foreground: a Merge node with the **plus** operation is often used rather than
**over** (see the Merge3 node in the example below).

.. image:: _images/TheNodes-Draw/nodes-draw-lightwrap-plus.gif

Check **Enable Glow** to make the light wrap visible over the background too.

The background is weighted by its luminance before it is spread over the edges.
Background areas with a luminance below **Luma Tolerance** are used in full;
brighter areas are used less and less, and areas at luminance 1 or more, such as white areas and
highlights, are not used at all. With the default **Luma Tolerance** of 0, the
strongest wrap comes from mid-grey areas of the background. Raise **Luma
Tolerance** to let brighter areas wrap in full, or check **Disable
luminance-Based Wrap** to use the whole background, whatever its brightness
(**Luma Tolerance** and **BGBlur** then have no effect).

To use a single color for the light wrap, check **Use Constant Highlight** and set the **Constant** color.
Unless **Disable luminance-Based Wrap** is checked, that color is still weighted by
the luminance of the background, and **BGBlur** blurs that weight.

.. toctree::
    :maxdepth: 2


