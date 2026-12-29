.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Main Concepts
=============

Generic Description
###################
Natron processes images and videos with elementary effects called *nodes*.


Image Layers and Channels
#########################

In Natron, an image is a stack of grayscale images called *channels*, and channels are grouped in *layers*.
The base layer is the Color layer, with the channels R, G, B and A.
R, G and B hold the red, green and blue components of each pixel.
A, the alpha channel, holds its opacity: the pixel is transparent when A=0 and opaque when A=1.
An image can have any number of other layers, for example motion vectors or depth.

.. note::  Natron has no layer stack like Photoshop or After Effects. Instead, different branches of the node graph are combined with Merge nodes.

Image Flow
##########
The image goes through the nodes one after the other. Links between the nodes define the order of the processing.
The connected nodes form the *node graph*.

.. note::  If you place the nodes from top to bottom, the processing is like water flowing down pipes and collected in the last node of the graph.

.. image:: _images/mainconcepts_tree_01.png
 :width: 600px

Here is what happens in the node graph shown above.

A Read node (gray) reads an image.

.. image:: _images/mainconcepts_tree_03.png
 :width: 200px

A Blur node (orange) blurs it.

Another node creates a repetitive texture.

.. image:: _images/mainconcepts_tree_02.png
 :width: 200px

Such *generator* nodes create images from scratch, so they need no input.

A Merge node (blue) combines both images. Merge nodes can have several inputs.

To see the result, the output of the Merge node is connected to a Viewer node.

.. image:: _images/mainconcepts_tree_04.png
 :width: 200px

To save the result to disk, the output is also connected to a Write node (yellow).
The file is written only when you start the render, with the "Render" button in the properties of the Write node or with the Render menu.
A node has a single output image, but several nodes can use it: here, both the Write node and the Viewer.
A Dot node makes this branching easier to see.

Parameters
############

Each node has parameters that control its effect, such as the size of the blur in the Blur node. They can be changed in several places:

Properties pane:
  Move the sliders or type values.
  
  .. image:: _images/properties_01.png
    :width: 600px
Curve editor:
  Animated parameters are displayed as curves, which can be edited.
  
  .. image:: _images/curve_editor_01.png
    :width: 600px

Dope sheet:
  Each keyframe is displayed as a small block that can be moved in time (left or right). This retimes an animation without changing its values.
  
  .. image:: _images/dopesheet_01.png
    :width: 600px


.. note::  Unlike in a paint program, you rarely paint directly on the image: strokes painted frame by frame on a video would jitter.



Non destructive workflow
########################

Natron project files (``.ntp``, or ``.py`` for a project saved as a Python script) contain no pixels, only the description of the node graph.

To display an image, Natron reads the source files, processes each node in turn, and displays the result.

The work starts from the Viewer and goes up the graph. When the Viewer needs a frame, it asks the node connected to it for the part of the image that it shows.
That node asks each of its inputs for the part that it needs (a Blur needs a slightly larger part than it outputs), and so on up to the Read nodes and the generators.
The images then come back down, each node processing the images of its inputs. Here is a frame of the graph shown in *Image Flow* above:

.. mermaid::
   :alt: The Viewer asks the Merge node for frame 12. The Merge node asks the Blur node and the generator for the parts of frame 12 that it needs. The Blur node asks the Read node for a slightly larger part. The Read node reads it from the file and returns it to the Blur node, which returns the blurred image to the Merge node; the generator returns its texture; the Merge node returns the merged image to the Viewer.
   :caption: The Viewer pulls a frame through the node graph.

   sequenceDiagram
       participant V as Viewer
       participant M as Merge
       participant B as Blur
       participant R as Read
       participant G as Generator
       V->>M: frame 12, the part shown
       M->>B: frame 12, the part needed
       B->>R: frame 12, a slightly larger part
       R-->>B: image read from the file
       B-->>M: blurred image
       M->>G: frame 12, the part needed
       G-->>M: texture
       M-->>V: merged image

Only what the Viewer shows is computed, and a node whose image is already in the cache (see :doc:`compositing-projects-caching`) is not computed again.

This has several implications:

- Natron never modifies your source files, unless a Write node overwrites them (never do that).
- You can always change your mind: any node can be changed or removed later. Undo and redo are also available in the Edit menu.
- Keep your source files, because they are not stored in the project. If you move them, update the paths in Natron. To move a project to another computer, copy its source files too.
- Images must be processed again and again. To keep Natron responsive, it caches the results to avoid recomputing them. The cache uses a lot of memory: the Cache menu and the Caching page of the preferences control it.
