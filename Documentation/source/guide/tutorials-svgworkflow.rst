.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _tutorials-svgworkflow:

Vector graphics workflow
========================

.. figure:: _images/svgworkflow_01.png

   The word "SVG" of the tutorial's drawing, read in Natron.

SVG (Scalable Vector Graphics) files describe shapes, paths and text rather
than pixels, so they can be rendered at any resolution without blur or
compression artifacts. Inkscape and many other drawing programs save SVG.

Most compositing programs read an SVG file as a single flat image. Natron's
:ref:`ReadSVG <net.fxarena.openfx.ReadSVG>` node also reads each layer, group
and path of the file as a separate image layer, with its own color and alpha
channels. You can then animate, color correct or mask each element of the
drawing separately in Natron.

Natron rasterizes the drawing when it reads it: ReadSVG renders it to
pixels, at the size given by the document and its **DPI** parameter, and the
nodes after it work on those pixels. Its **Transform** parameters, such as
**Scale**, are applied before rasterization, so the drawing stays sharp when
it is scaled up (the result is clipped to the document's canvas). Natron
cannot write SVG or any other vector format, and it cannot export an
animation as vector graphics or as JavaScript: render it to an image
sequence or a video, as any other composite.

This tutorial shows how to prepare a drawing in Inkscape and use its
elements in Natron.

.. tutorial-project:: svgworkflow

Preparing the file in Inkscape
------------------------------

.. figure:: _images/svgworkflow_02.png

Set the size of the document first (**File > Document Properties**), then
draw on one or more layers, and save the file as SVG (Inkscape SVG or plain
SVG both work).

ReadSVG makes one image layer for each layer, group (``<g>`` element) and path
(``<path>`` element) that has an ``id``, and names it after that ``id``. Other
objects, such as rectangles, ellipses and text, don't get their own image
layer: they only appear in the image layers of the layer or group that
contains them, and in the main Color layer.

So:

- convert the objects you want to use separately to paths
  (**Path > Object to Path**). Converting a text gives a group with one path
  per letter;
- group the objects you want to animate together (**Object > Group**): each
  group gets its own image layer;
- give each object a meaningful ``id`` in **Object > Object Properties**. The
  name shown in the Inkscape **Layers and Objects** dialog is a label, not the
  ``id``: Inkscape layers keep ids such as ``layer1`` unless you change them,
  for example in the **XML Editor** (**Edit > XML Editor**).

The screenshot above shows letters converted to paths and grouped by word;
the one below shows the same letters ungrouped, so that each letter gets its
own image layer in Natron.

.. figure:: _images/svgworkflow_03.png

.. note::

   ReadSVG renders the SVG at 90 DPI by default (the **DPI** parameter),
   while Inkscape uses 96 DPI: a document set in millimeters is a little
   smaller in Natron than in an Inkscape PNG export. If the exact size in
   pixels matters, set the document size in pixels (``px``) in Inkscape.

Reading the file in Natron
--------------------------

Read the SVG file with a Read node (the ReadSVG reader is chosen for ``.svg``
files). The screenshot below shows the color and the alpha of the file.

.. figure:: _images/svgworkflow_04.png

   The color and the alpha of the drawing.

The layer menu at the top left of the viewer, and the layer menus of the
nodes connected to the Read node, list the image layers found in the file.
The next screenshots show these menus in a Merge and a Shuffle node.

.. figure:: _images/svgworkflow_05.png
   :alt: Merge node layer menus

   The **B Layer** menu of a Merge node: one image layer per Inkscape layer
   (``layer1``, ``layer2`` and ``layer3``, one per word).

.. figure:: _images/svgworkflow_06.png
   :alt: Merge node layer menus, with one image layer per path

   The same menu for the second version of the drawing.

In the second screenshot, the letters of "SVG" were converted to paths, put
in a group, and each path was given the name of its letter, so each letter,
and the group, has its own image layer.

.. figure:: _images/svgworkflow_07.png

   The layer menu of the viewer.

.. figure:: _images/svgworkflow_08.png

   The channel menu of a Shuffle node: every channel of every image layer.

Using the image layers
----------------------

Several nodes can use the image layers of the SVG file:

- :ref:`Shuffle <net.sf.openfx.ShufflePlugin>` builds its output from any
  channel of any image layer of its A and B inputs. Use it to extract one
  element of the drawing to the main Color layer, or to copy one of its
  channels, for example the alpha of a letter, into another image.
- :ref:`Merge <net.sf.openfx.MergePlugin>` has an **A Layer** and a
  **B Layer** menu that choose which image layer of each input is merged, and
  its **Mask** input can use any channel of any image layer, for example
  ``letterA.A``.
- Most other nodes can process a single image layer, and use any channel of
  an image layer as a mask. The **Output Layer** menu is on their main
  (usually **Controls**) tab. The input menu, named after the input (for
  example **Source Layer**), is hidden by default: it appears when that input
  is connected and **All Planes** is unchecked.

.. figure:: _images/svgworkflow_09.png

   The words, extracted with Shuffle nodes and merged again, and the letters
   S, V and G, merged over a Solid by the A, A2 and A3 inputs of a Merge
   node.

The node graph below extracts individual elements with Shuffle and Merge
nodes.

.. figure:: _images/svgworkflow_10.png

   The node graph of the tutorial's project.

Plan the drawing before you start: give the layers, groups and paths
consistent, meaningful names, so that they are easy to find in Natron.

See also
--------

- :doc:`compositing-channels`: viewing layers and moving channels with
  Shuffle.
- :doc:`compositing-projects-readers`: the file formats that Natron reads, and
  their layers.
