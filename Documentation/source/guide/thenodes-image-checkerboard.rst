.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf
   
Checkerboard Node
=================

The CheckerBoard node draws a checkerboard. It can also draw grids and other
regular patterns.

.. image:: _images/TheNodes-Image/Checkerboard_default.gif
 
Usage
--------

**Box Size** sets the size of the boxes, in pixels, and the four **Color**
parameters set their colors. The box size is rounded to a whole number of
pixels, so that all the boxes have the same size.

To draw a grid, set the **Line Color** and **Line Width** (and
**Centerline Color** and **Centerline Width** for the two lines through the
center of the image, which are 3 pixels wide by default).

.. image:: _images/TheNodes-Image/Checkerboard_grid.gif

**Grid Origin** sets where the boxes start: from the **Center** of the image
(the default), or from its **Bottom Left** corner. The center lines always go
through the center of the image. To make the pattern tileable, set **Grid
Origin** to **Bottom Left** and **Extent** to **Size**, and use a **Size**
that is a multiple of **Box Size**.

To shift the pattern by any other amount, add a G'MIC Array Regular node
(:ref:`eu.gmic.ArrayRegular`) with **X-Offset** and **Y-Offset**, keeping
**X-Tiles** and **Y-Tiles** at 1.

.. image:: _images/TheNodes-Image/Checkerboard_offset.gif

This describes version 2 of CheckerBoard. A project made with version 1
(Natron 2.5 and earlier) keeps it: its box size is not rounded, its center
lines are 1 pixel wide by default, and it has no **Grid Origin**.
