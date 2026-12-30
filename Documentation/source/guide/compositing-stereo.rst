.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf
   
Stereoscopic compositing
========================

Importing stereoscopic sequences
--------------------------------

When creating a new project in Natron, by default there is a single view present. It is called the “Main” view.

.. image:: _images/multiview01.png
   :width: 50%

You can add, remove and rename views as desired, and reorder them by dragging a row of the list above or below another one. The first view of the list is the main view: a node or a parameter set to a view that is removed uses the main view instead. Clicking the “Setup views for stereo” button will make exactly 2 views named “Left” and “Right”.

Upon importing an EXR file containing multiple views within the file, Natron will prompt you to create the appropriate views in the project:

.. image:: _images/multiview02.png
   :width: 60%

If you click Yes, Natron creates the missing views in the project, with the first letter of their names in uppercase:

.. image:: _images/multiview08.png


You can remove the “Main” view if needed (in our case it does not make sense to leave it in the project). You can do so by clicking either Remove and selecting the “Main” view or clicking “Setup views for stereo”: 

.. image:: _images/multiview09.png

The Read node will have a special “V” mark on its top-left corner, indicating that it has multiple views available. When hovering the “V” indicator with the mouse, more information is available regarding which views are present in this Read node

.. image:: _images/multiview10.png

Hovering over an entry of the **Output Layer** menu shows in which views that layer is present:

.. image:: _images/multiview11.png

The **Output Layer** menu of the Read node lists the layers of all the views of the file. This file stores each view in its own parts, an RGBA part and a depth part per view. The color parts of the views make one layer, ``Color.RGBA``, present in both views. The depth parts are listed once per view, named after their part: ``depth.left.Z`` and ``depth.right.Z``. Each of them works only in its own view: in the other view, the Read node reports that it cannot find the layer.

.. image:: _images/multiview04.png


Reading separate left and right files
--------------------------------------

When each view is in its own files, for example ``plate_Left.0001.exr`` and
``plate_Right.0001.exr``, use one Read node with a view variable in its file
name: ``plate_%V.####.exr``. In each view, the Read node replaces ``%V`` with
the name of the view (``Left`` or ``Right``), and ``%v`` with its first letter
in uppercase (``L`` or ``R``), so ``plate_%v.####.exr`` reads
``plate_L.0001.exr`` and ``plate_R.0001.exr``. The variables are replaced in
the folder names too, as in ``shot/%V/plate.####.exr``. The view names are
those of the project, so set up the project views first.

Joining separate views
----------------------

To join single-view clips into one multi-view stream, use the JoinViews node (**Views > JoinViews**). It has one input per view of the project, labelled with the view name:

.. image:: _images/multiview12.png
   :width: 40%

Viewing stereo images
---------------------

When the project has more than one view, each Viewer has a menu to choose the
view to display:

.. image:: _images/multiview03.png

The **Display > Viewer(s) > View** menu does the same for all the Viewers at
once. With two views, its entries are **Display Left View**
(:kbd:`Ctrl+1`, :kbd:`Cmd+1` on macOS) and **Display Right View**
(:kbd:`Ctrl+2`, :kbd:`Cmd+2` on macOS). With more views, they are **Display
View 1**, **Display View 2**, and so on (:kbd:`Ctrl+Alt+1`,
:kbd:`Ctrl+Alt+2`, …; :kbd:`Cmd+Option+1`, … on macOS).

A Viewer shows the same view on its A and B inputs. To compare the two views
with a wipe, connect a OneView node (**Views > OneView**) set to the left view
to the A input, and another one set to the right view to the B input, then
choose a wipe mode, such as ``W-Under``, in the menu between **A** and **B**
(see :doc:`getstarted-environment-viewer`).

Review nodes
~~~~~~~~~~~~

The nodes of the **Views > Stereo** menu combine two views of their input
into one image, to check a stereo composite on an ordinary display. By
default they use the first two views of the project.

- :ref:`SideBySide <net.sf.openfx.sideBySidePlugin>` puts **View 1** on the
  left and **View 2** on the right, or **View 1** at the top and **View 2**
  at the bottom when **Vertical** is checked. **Swap** exchanges the two
  views.
- :ref:`Anaglyph <net.sf.openfx.anaglyphPlugin>` makes an anaglyph image, to
  be watched with red and cyan glasses: the first of its **Views** is shown
  in red and the second in cyan, or the other way round when **(right=red)**
  is checked. **Color Amount** goes from a grayscale anaglyph (0) to a
  full-color one (1), which is harder to fuse. **Horizontal Offset** moves
  the red view to the left and the cyan view to the right, each by half its
  value, in pixels.
- :ref:`MixViews <net.sf.openfx.mixViewsPlugin>` blends the two views:
  **Mix** 0 gives the first of its **Views**, 1 the second.

Correcting one view
-------------------

Natron has no per-view parameter values: a node does the same thing in every
view. To correct only one view, split the views, correct one of them, and
join them again. For example, to grade only the left view:

1. Connect a OneView node, with **View** set to ``Left``, to the stereo
   stream.
2. Connect the correction (a Grade or ColorCorrect node, for example) to the
   OneView node.
3. Connect a JoinViews node: its ``Left`` input to the correction, and its
   ``Right`` input to a second OneView node, with **View** set to ``Right``,
   connected to the same stereo stream.

The output of the JoinViews node is a stereo stream again, with the left view
corrected. To correct both views differently, put a correction after each
OneView node.

Exporting stereoscopic sequences
--------------------------------

The parameters of the Write node are described in :doc:`thenodes-image-write`.

You can write each view to a separate file, or all views to the same file. Only the EXR format can store several views in one file.
When writing to EXR, the Write node has a **Views** parameter, set to **All** by default:

.. image:: _images/multiview05.png
   :width: 40%

It selects the views to write.

The **Layer(s)** menu selects the layer to write. To write all the layers of the input, check **All Planes**. Only formats that can store several layers in one file, such as EXR, can hold them all.

The **Parts** parameter controls how views and layers are stored in an EXR file. Its default is **Split Views,Layers**:

.. image:: _images/multiview07.png
   :width: 40%


With **Single Part**, all the views are written to a single “part” of the file. OpenEXR 1.x applications write single-part files, so choose **Single Part** for applications that do not support OpenEXR 2.

With **Split Views**, each view is written to a separate part of the file. The file is smaller, but only applications that support OpenEXR 2 can read it. If **All Planes** is checked, all the layers of a view are stored in the part of that view.

With **Split Views,Layers**, each layer of each view is written to a separate part. The file is faster to decode, but larger.

Writing to separate files
-------------------------

To write each view to a separate file, add ``%v`` or ``%V`` to the output file name. ``%v`` expands to the first letter of the view name, in uppercase (for example ``L`` or ``R``), and ``%V`` to the view name as written in the project (for example ``Left`` or ``Right``):

.. image:: _images/multiview13.png

The **Views** parameter is then hidden. Use this to write several views to a format other than EXR.

Formats other than EXR cannot store several views in one file: if the file name contains neither ``%v`` nor ``%V``, Natron warns you and writes only the first view of the project. Video writers (WriteFFmpeg) always write only the first view.
To write one specific view, put a OneView node (**Views > OneView**) before the Write node, and choose the view in its **View** parameter:

.. image:: _images/multiview14.png


