.. for help on writing/extending this file, see the reStructuredText cheatsheet
    http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Plasma Node
===========

Plasma draws a cloudy noise texture, and adds it to the source image if one is connected.
    
.. image:: _images/TheNodes-Draw/nodes_draw_plasma01.jpg


Usage
--------

.. image:: _images/TheNodes-Draw/nodes_draw_plasma02.jpg

**Scale** changes the size of the clouds.

**Static Seed** is checked by default, so the pattern is the same on every frame. Uncheck it to get a new pattern on each frame, or change **Seed** to get another pattern.

.. image:: _images/TheNodes-Draw/nodes_draw_plasma03.jpg

Above:
    - a high **Alpha** and a low **Beta** give smooth clouds;

    - a low **Alpha** and a high **Beta** give noisy clouds.

Plasma can't make the clouds evolve smoothly over time: each frame has either the same pattern or a new one. For rolling clouds or smoke, use :ref:`SeNoise <net.sf.openfx.SeNoise>` with a small **Z Slope**, as in :ref:`the motion graphics tutorial <tutorials-motiongraphics-clouds>`. Asked on the pixls.us forum: `How to animate plasma <https://discuss.pixls.us/t/how-to-animate-plasma/12032>`__, by Adam_Earle.

This node alone cannot regrain an image, but with a **Scale** of 1 it can partly simulate the blotchy grain of high-speed film stocks.


.. toctree::
    :maxdepth: 2
