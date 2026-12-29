.. for help on writing/extending this file, see the reStructuredText cheatsheet
    http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Roto Node
=========

The Roto node draws vector shapes, like the pen tool in Photoshop or Illustrator. It has two main uses:

    - To make a mask: for example, when a Multiply node darkens an image, a Roto shape connected to its Mask input limits the effect to the shape.
    - To make an alpha channel: a Roto shape can add to, remove from or replace the alpha of an image.

It can also hide or reveal one image over another, for example to cover glitches with a "clean plate".

The Roto node has many parameters, but the first two tabs cover most everyday work.
    
.. image:: _images/TheNodes-Draw/thenodes-draw-roto-interface02.gif


Usage
--------

Basic usage:
    - create a Roto node with :kbd:`O` in the Node Graph (:kbd:`P` creates a RotoPaint node)
    - click in the Viewer to add points; click and drag to add a smooth point
    - click the first point to close the shape, or drag from it to close the shape and set the tangents of that point
    - for soft edges, drag the feather points out from the shape: the dotted line shows the outer limit of the soft edge; hold :kbd:`Shift` when you start dragging a feather bar to move all the feather points of the shape by the same distance
    - by default, Roto draws the shape only in the alpha channel (**A** is checked, **R**, **G** and **B** are not), so it does not change the colors of the image; RotoPaint draws in all four channels

    .. image:: _images/TheNodes-Draw/nodes_draw_roto03_feather.jpg



The tools to create and edit shapes are above the Viewer:
    - 1: **Auto-keying**: sets a keyframe on the shape each time you move any part of it. When it is off, click the "+" button (25) to set a keyframe
    - 2: **Feather-link**: when you move a point of the shape, its feather point follows
    - 3: **Display feather**: shows or hides the feather points (dotted line)
    - 4: **Sticky selection**: clicking outside of any shape does not clear the selection
    - 5: **Sticky bounding box**: you can click anywhere in the bounding box of the selection to move it
    - 6: **Ripple edit**: applies the same offset to the shape on all keyframes
    - 7-8: add / remove a keyframe on the selected shape (like 25/26 in the properties)
    - 9: **Show transform**: moves, rotates and scales the whole shape at once. This is good for rigid objects, whose shape changes little over time
    - 10: selection tools (the arrow). Choose them after drawing the shape
    - 11: point editing tools: add, remove, cusp and smooth points, open or close the shape, remove the feather
    - 12: shape tools. Click and hold to choose between Bezier, rectangle and ellipse
    - 13: paint tools: the paint brushes (Solid, Pencil, Eraser); the Clone, Effect and Merging tools are RotoPaint only

.. image:: _images/TheNodes-Draw/thenodes-draw-roto-interface03.gif

The properties panel of the Roto node (above) has the header of every node
(see :doc:`getstarted-environment-proppanels`). The numbers show:

- 20: the *Settings and presets* menu of the header (see :ref:`Presets_menu`)
- 21: the parameters of the selected shapes: **Opacity**, **Color** (used where **R**, **G** or **B** is checked) and **Life Time**, the frames on which the shape exists (all of them, a single one, from the start up to a frame, from a frame to the end, or, with **Custom**, the frames where the animation of the **Activated** parameter is on)
- 22: **Premultiply**: multiplies the red, green and blue channels of the output by the alpha that the shapes draw (with **Premultiply by** at *Shapes*, the default for new nodes; see :doc:`compositing-rotopaint`). Use it only when the input is opaque or unpremultiplied and only **A** is drawn
- 23-24: go to the previous or the next keyframe of the selected shapes
- 25-26: add or remove a keyframe of the selected shapes at the current frame
- 27: remove all the animation of the selected shapes
- 28: the list of layers and shapes. In each row, the eye shows or hides the item, the padlock locks it against editing, and the menu sets the operator that composites the shape (**over** for a new shape)
- 29: the overlay color, which is the color of the shape's outline in the Viewer and does not change the output, and the color of the shape. Double-click either one to change it


.. note::
    Layers have no geometric properties. They only group shapes and strokes, so that you can enable or disable them with a single click.

See :doc:`The Rotopaint <compositing-rotopaint>` section for more information.

.. toctree::
    :maxdepth: 2
