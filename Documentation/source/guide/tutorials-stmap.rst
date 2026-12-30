.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _tutorials-stmap:

Retexturing with UV passes and STMap
====================================

Natron has no 3D geometry, but a 3D application can render, next to the
image, a *UV pass*: for every pixel, the position on the surface's texture of
the point seen at that pixel. With that pass, the
:ref:`STMap <net.sf.openfx.STMap>` node wraps any image onto the surface,
after the 3D render: you can change a texture, a screen insert or a label
without rendering the 3D scene again. This tutorial renders a UV pass from
Blender, retextures it in Natron, and shows the related techniques: small
displacements with IDistort, 2.5D parallax from a still, and lens distortion
with an STMap.


.. tutorial-project:: stmap

What a UV pass is
-----------------

Each pixel of a UV pass stores two values, U and V, between 0 and 1: the
horizontal and vertical position in the texture of the surface at that
pixel. (0, 0) is the bottom-left corner of the texture and (1, 1) its
top-right corner. Shown as an image, with U in red and V in green, a UV pass
is black where the surface shows the bottom-left corner of its texture, red
at the bottom-right corner, green at the top-left corner and yellow at the
top-right corner.

STMap does the reverse lookup: for each output pixel, it reads U and V from
its **UV** input, and takes the color at that position of the image connected
to its **Source** input. The size of the Source image does not matter, since
U and V are relative to it; the output has the format of the UV input.

Because the UV pass is a measurement and not a picture, it must be rendered
and stored exactly:

- in a 32-bit floating-point OpenEXR file, not in an 8-bit format: near 1.0,
  16-bit half float is only exact to about 1/2000, which is already a whole
  pixel at 2K;
- without color conversion: the values are data, not colors;
- without filtering: if the renderer averages the samples of a pixel, the
  pixels on the edge of an object get a mix of the UV of the object and of
  the background, which picks a wrong color from the texture.


Rendering a UV pass with Blender
--------------------------------

In `Blender <https://www.blender.org>`__, with the Cycles renderer:

- in the **View Layer** properties, under **Passes > Data**, check **UV**;
- in the **Render** properties, under **Film**, check **Transparent** (the
  alpha then covers only the objects), and set the **Pixel Filter** width to
  its minimum, so that each pixel gets the UV of one point;
- in the **Output** properties, save a multilayer OpenEXR file, with
  **Float (Full)** color depth.

The object must have a UV map: Blender's primitives have one, and unwrapping
(in the **UV Editing** workspace) makes one for other meshes. The texture
that Natron wraps follows that map.

The example on this page uses a small scene made by a Python script: a white,
wavy screen, lit by a sun, seen by a camera. Save it as
``make_uv_scene.py`` and run it with
``blender -b --factory-startup --python make_uv_scene.py``: it writes
``screen.exr``, which holds the image (the *Combined* layer) and the UV pass,
in the current directory. It was written for Blender 5.3; the names of the
settings change from one version of Blender to another.

.. code-block:: python

   import bpy, math, os

   scene = bpy.context.scene
   for obj in list(bpy.data.objects):
       bpy.data.objects.remove(obj, do_unlink=True)

   # A screen with UVs from 0 to 1, made wavy.
   bpy.ops.mesh.primitive_grid_add(x_subdivisions=96, y_subdivisions=54,
                                   size=2, calc_uvs=True)
   screen = bpy.context.active_object
   screen.scale = (1.6, 0.9, 1)
   bpy.ops.object.transform_apply(scale=True)
   for v in screen.data.vertices:
       v.co.z = 0.18 * math.sin(2.4 * v.co.x + 0.8 * v.co.y) - 0.25 * v.co.x ** 2
   screen.rotation_euler = (math.radians(75), 0, math.radians(15))
   screen.data.materials.append(bpy.data.materials.new("White"))

   bpy.ops.object.camera_add(location=(0, -6.5, 0.6),
                             rotation=(math.radians(85), 0, 0))
   scene.camera = bpy.context.active_object
   bpy.ops.object.light_add(type="SUN", rotation=(math.radians(40),
                                                  math.radians(20),
                                                  math.radians(30)))
   bpy.context.active_object.data.energy = 3

   scene.render.engine = "CYCLES"
   scene.cycles.samples = 32
   scene.cycles.filter_width = 0.01          # no filtering of the UV pass
   scene.render.film_transparent = True
   scene.render.resolution_x, scene.render.resolution_y = 960, 540
   scene.view_layers[0].use_pass_uv = True
   settings = scene.render.image_settings
   settings.media_type = "MULTI_LAYER_IMAGE"
   settings.file_format = "OPEN_EXR_MULTILAYER"
   settings.color_depth = "32"
   scene.render.filepath = os.path.join(os.getcwd(), "screen.exr")
   bpy.ops.render.render(write_still=True)

In the EXR file, the layers are named ``ViewLayer.Combined`` (the image) and
``ViewLayer.UV``, whose channels are ``U``, ``V`` and ``A`` (the coverage of
the objects).


Wrapping a texture with STMap
-----------------------------

.. figure:: _images/tutorials-stmap/stmap-retexture.jpg
   :width: 650px
   :align: center
   :alt: The UV pass of a wavy screen, a checkerboard texture with a title, the texture wrapped on the screen, and the result with the shading of the render

   Top: the UV pass of the example scene (U in red, V in green), and the
   texture. Bottom: the output of STMap, and the result multiplied by the
   render of the white screen.

The graph is::

    Read1 (screen.exr) -> Shuffle1 -> STMap1 (UV)
    texture --------------------------> STMap1 (Source) -> Merge1 (A, multiply)
    Read1 ------------------------------------------------> Merge1 (B)

1. Read ``screen.exr`` with a Read node. Its **Color** layer is the image of
   the first layer of the file (here *Combined*); the other layers are listed
   in the layer menus of the nodes below it.
2. Add a :ref:`Shuffle <net.sf.openfx.ShufflePlugin>` node after the Read
   node, and connect the Read node to both of its inputs. Set **R** to
   ``A.ViewLayer.UV.U``, **G** to ``A.ViewLayer.UV.V``, **B** to ``0`` and
   **A** to ``A.ViewLayer.UV.A``: the UV pass is now in the color channels,
   where STMap reads it by default (**U Channel** is the red channel, **V
   Channel** the green one), and the Viewer shows it as on the figure above.
   The Shuffle node is optional: STMap and IDistort read the UV pass from
   its own layer too. Without it, connect the Read node directly to the
   **UV** input of STMap in the next step, and choose ``ViewLayer.UV.U``,
   ``ViewLayer.UV.V`` and ``ViewLayer.UV.A`` in its **U Channel**, **V
   Channel** and **Alpha Channel** menus.
3. Add an STMap node (**Transform > STMap**). Connect the Shuffle node (or
   the Read node) to its **UV** input and the texture to its **Source**
   input. In the example, the texture is a
   :ref:`CheckerBoard <net.sf.openfx.CheckerBoardPlugin>` with a
   :ref:`Text <net.fxarena.openfx.Text>` merged over it: a checkerboard shows
   the distortion clearly while you set up the shot. Check **Premultiplied**:
   the UV pass is premultiplied by the coverage of the objects, and STMap then
   outputs transparent pixels where there is no object, instead of the color
   at the corner (0, 0) of the texture.
4. The texture is now wrapped on the screen, but flat: it has none of the
   shading of the render. Add a Merge node with the **multiply** operation,
   with STMap1 on its **A** input and the render (the Read node) on its **B**
   input. Because the screen is white in the render, multiplying by it gives
   the shading of the screen to the texture. Then merge the result over the
   background of the shot.

Wherever the texture comes from (a still, a video, another part of the
project), the result follows the surface. **U Wrap Mode** and **V Wrap
Mode** repeat or mirror the texture instead of stretching its edges, for UV
values beyond 0 and 1. **Filter** sets how the texture is sampled: the
default, Cubic, is sharp; Impulse takes the nearest pixel, which is useful
to check the UV pass.


Small displacements with IDistort
---------------------------------

:ref:`IDistort <net.sf.openfx.IDistort>` works like STMap, but its UV values
are offsets in pixels, not positions: a pixel whose U and V are 3 and -2 takes
the color of the Source 3 pixels to the right and 2 pixels below. This makes
small, local distortions, for example heat haze or a ripple on glass:

1. Make a smooth noise with :ref:`SeNoise <net.sf.openfx.SeNoise>`, with
   **Colored Noise** checked, so that its red and green channels differ, and
   a small **Z Slope** (for example 0.05), so that it changes slowly over
   time.
2. Connect the noise to the **UV** input of IDistort and the plate to its
   **Source** input. The noise is between 0 and 1: set **UV Offset** to 0.5
   so that the offsets go both ways, and **UV Scale** to the strength of
   the distortion in pixels, for example 6.
3. To limit the effect to a region, connect a Roto shape to the **Mask**
   input.


2.5D parallax from a still
--------------------------

A camera move in front of a still image needs depth: near objects move more
than far ones. Two ways to fake it:

- **With layers on cards.** Cut the image into a few layers with Roto
  (foreground, middle ground, background), fill the holes that each cut
  leaves in the layer behind it (with RotoPaint's clone brush), and put each
  layer on its own :ref:`Card3D <net.sf.openfx.Card3D>` node, at a different
  distance (the **Translate** z of the card). Each Card3D has its own camera:
  check **Enable Camera** in every card, animate the camera of the first one,
  and link the camera parameters of the other cards to it (see
  :doc:`getstarted-environment-anim`), so that all the cards see the same
  move. Merge the cards, from the farthest to the nearest. The
  :doc:`Hugin tutorial <tutorials-hugin>` uses Card3D in the same way.
- **With a depth map.** A depth map is a gray image, white for near and
  black for far, painted by hand or made by a depth-estimation tool. Shuffle
  it into the red channel (and 0 into green) of the **UV** input of an
  IDistort, with the still as **Source**, and animate the **UV Scale** from
  0 to a few tens of pixels: near pixels move more than far ones. Large moves
  stretch the edges of near objects, where the depth changes suddenly: keep
  the move small, or use layers.


Lens distortion with STMap
--------------------------

The :ref:`LensDistortion <net.sf.openfx.LensDistortion>` node can output an
STMap instead of an image (**Output Mode**: **STMap**): the distortion of the
lens, stored as UV values. Insert a :ref:`FrameHold <net.sf.openfx.FrameHold>`
node between the plate and the Source input of LensDistortion, so that the
map is computed once, and write the map to an EXR file. Then a single STMap
node, with that map on its UV input, undistorts the plate (**Direction**:
**Undistort**), and another map made with **Direction**: **Distort**
distorts the composited elements again, to match the original plate. Maps
made in another application, for example a lens grid analysed in a tracking
application, work the same way, provided they follow the same convention:
(0, 0) at the bottom-left corner.


What Natron does not do
-----------------------

- Natron has no 3D geometry, no 3D camera projection and no renderer: the UV
  pass, the depth map or the lens grid come from another application.
  Card3D only places flat images in 3D.
- Natron renders files: it has no real-time output for projection mapping on
  stage. Render the warped video (with STMap, or a
  :ref:`CornerPin <net.sf.openfx.CornerPinPlugin>`) and play it with a
  media server or a video player.


Further reading
---------------

These threads on the `pixls.us Natron forum
<https://discuss.pixls.us/c/software/natron>`__ asked about these
techniques:

- `A Blender UV pass in Natron's STMap for camera projection
  <https://discuss.pixls.us/t/using-blender-uv-pass-to-natron-stmap-for-camera-projection-compositing/30658>`__,
  by cgvirus.
- `Video mapping with Natron
  <https://discuss.pixls.us/t/video-mapping-natron/8342>`__, by
  LuisArandas.
- `Animating still images
  <https://discuss.pixls.us/t/how-to-animate-still-images-in-natron/47968>`__,
  by Mou10.
- `A 3D box in Natron
  <https://discuss.pixls.us/t/is-it-possible-to-create-a-3d-box-cube-in-natron/17376>`__,
  by hugomarbez.
- `Solving a lens distortion grid
  <https://discuss.pixls.us/t/how-do-you-solve-for-lens-distortion-grid/21512>`__,
  by Damion_Hill.

See also
--------

- :doc:`compositing-channels`: layers, and the alpha that STMap uses.
- :ref:`transition-from-nuke`: what Natron has instead of Nuke's 3D nodes.
