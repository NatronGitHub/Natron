.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _tutorials-delivery:

Delivering your render
======================

The format of a render depends on who receives it: an editor, a grading
application, a web site or a social network. This page helps you choose, and
shows how to check the result before you send it.


.. tutorial-project:: delivery

Render an image sequence first, encode second
---------------------------------------------

Render the final composite to an image sequence, then make every delivery
file from that sequence: a ProRes for the editor, an H.264 for the web, a GIF
for a chat. This way:

- a render that stops half-way can be resumed: only the missing frames are
  rendered again (uncheck **Overwrite** in the Write node);
- each delivery file is encoded from the same frames, without rendering the
  project again;
- the ``ffmpeg`` command-line tool gives access to all the options of the
  encoders, and adds audio, which Natron does not write.

The sequence that you encode with ``ffmpeg`` must be *display-referred*:
PNG files, or 16-bit TIFF files, written with the sRGB or Rec. 709 color space
in the **File Colorspace** of the Write node (for example
``shot010_####.png``). ``ffmpeg`` does not apply a view transform: an EXR
sequence holds scene-linear values, and encoding it directly gives wrong,
dark or washed-out colors. An EXR sequence is the master for a VFX hand-off;
if it is your master, render a second PNG or TIFF sequence from it for
``ffmpeg``. See :ref:`ffmpeg-di-colorspace`.

See :doc:`compositing-projects-render` for the Write node, and
:doc:`tutorials-ffmpeg` for ``ffmpeg``.


Which format?
-------------

.. list-table::
   :header-rows: 1
   :widths: 28 36 36

   * - Delivered to
     - Format
     - Notes
   * - An editing or grading application, with alpha (titles, graphics,
       elements to layer)
     - Apple ProRes 4444 (``.mov``), or an EXR, PNG or TIFF image sequence
     - With ProRes, check **Alpha** in the Write node, or the alpha is
       dropped. With an image sequence, check that **Output Components** is
       **RGBA** (the default).
   * - An editing application, without alpha
     - Apple ProRes 422 HQ, or Avid DNxHR (``.mov``)
     - Both are intra-frame: every frame is decoded on its own, so editing
       is smooth. DNxHR has no alpha.
   * - Another compositor or a VFX hand-off
     - OpenEXR image sequence
     - Scene-linear, 16-bit half float, lossless compression (``zip`` or
       ``piz``).
   * - A web site, a video platform, a phone
     - H.264 (or H.265) in ``.mp4``, Y'CbCr 4:2:0, 8 bits
     - Encode it with ``ffmpeg`` from the image sequence (see below). Players
       and browsers expect 4:2:0, an even width and height, and no alpha.
   * - A chat or a web page, as a short loop
     - Animated GIF
     - Natron does not write GIF files: render a PNG sequence and convert it
       with ``ffmpeg`` (see below).

The details of ProRes, DNxHR and the other intermediate formats, and how to
write them from Natron or with ``ffmpeg``, are in
:doc:`tutorials-ffmpeg-di`. H.265 is in :doc:`tutorials-ffmpeg-hevc`.


H.264 for the web
-----------------

From the rendered image sequence:

.. code-block:: sh

   ffmpeg -framerate 24 -i render_%04d.png -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p -vf "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709" -movflags +faststart output.mp4

- ``-framerate 24``: the frame rate of the sequence; use the one of your
  project.
- ``-i render_%04d.png``: the file names, with ``%04d`` for four digits.
  ``ffmpeg`` looks for a first frame numbered 0 to 4: for a sequence that
  starts at another number, such as 1001, add ``-start_number 1001`` before
  ``-i``. :doc:`tutorials-imagesequence` explains these input options.
- ``-crf 18``: the quality, from 0 (best) to 51; 18 to 23 are usual values.
  ``-preset slow`` makes a smaller file than the default, more slowly.
- ``-pix_fmt yuv420p``: Y'CbCr 4:2:0, 8 bits, which every player decodes.
  Without it, ``ffmpeg`` may choose 4:4:4, which many players cannot play.
- ``-vf "setparams=..."``: converts with the Rec. 709 matrix and tags the
  file as Rec. 709, so that players show the colors that Natron showed (see
  the color metadata section of :doc:`tutorials-ffmpeg-hevc`).
- ``-movflags +faststart``: puts the index at the start of the file, so that
  a web page can start playing it before it is fully downloaded.

4:2:0 needs an even width and height: if the format of your project is odd,
crop or reformat it in Natron, or add ``scale=trunc(iw/2)*2:trunc(ih/2)*2,``
at the start of the ``-vf`` filter.

The Write node can also write H.264 directly, with
:ref:`WriteFFmpeg <fr.inria.openfx.WriteFFmpeg>`: choose the ``avc1`` codec
(``libx264``) in the **Codec** menu, and set **Pref. Pixel Coding** to
**YUV420**. Its default, **YUV422**, writes files that most players, browsers
and phones cannot play. ``libx264`` is only in the builds of Natron made
under the GPL (see :ref:`compositing-projects-readers-gpl`).


Animated GIF
------------

A GIF file has at most 256 colors per frame, and its transparency is all or
nothing: a pixel is either opaque or fully transparent. Natron does not write
GIF files. Render a PNG sequence (with **Output Components** set to **RGBA**
if you want transparency), then convert it with ``ffmpeg``:

.. code-block:: sh

   ffmpeg -framerate 24 -i render_%04d.png -vf "fps=12,scale=480:-1:flags=lanczos,split[a][b];[a]palettegen=reserve_transparent=1[p];[b][p]paletteuse=alpha_threshold=128" -loop 0 output.gif

- ``fps=12`` and ``scale=480:-1`` lower the frame rate and the size: GIF files
  grow quickly.
- ``palettegen`` computes the best 256 colors for the clip, and
  ``paletteuse`` uses them, which looks much better than a fixed palette.
- ``reserve_transparent=1`` keeps one color of the palette for transparent
  pixels, and ``alpha_threshold=128`` makes the pixels with an alpha below
  0.5 transparent and the others opaque. Soft edges and shadows become hard:
  for a GIF shown on a known background color, merge the render over that
  color in Natron instead, and render without alpha.
- ``-loop 0`` loops forever.


Checking the result
-------------------

Before sending a file, read it back in Natron (a new Read node, or **Read
back file** in the Write node) and look at it in the Viewer:

- **Alpha**: press :kbd:`A` in the Viewer to see the alpha channel, and
  :kbd:`A` again to go back to RGB. The checkerboard button of the Viewer
  shows the transparent areas. A file without alpha shows an opaque alpha.
- **Premultiplication**: soft edges that look darker or brighter than in
  Natron, or a dark or bright fringe, mean that the receiving application
  reads the colors with the wrong premultiplication. WriteFFmpeg and PNG
  files store unpremultiplied colors (*straight* alpha), as most editing
  applications expect; EXR and TIFF files store premultiplied colors (TIFF
  marks its alpha as associated). In the editing application, set the alpha
  of the clip to *straight* or *premultiplied* accordingly. See
  :doc:`compositing-channels`.
- **Players**: most players do not show alpha, and draw transparent areas
  black: this does not mean that the render is broken. Some players also draw
  their own controls or subtitles over the picture; check the frames in
  Natron rather than with a screenshot of the player.
- **Format**: check the size, the frame rate and the number of frames with
  **File Info...** in the Read node, or with ``ffprobe``.


Further reading
---------------

These threads on the `pixls.us Natron forum
<https://discuss.pixls.us/c/software/natron>`__ asked about delivery:

- `An editor that does not read PNG inside MOV or MP4
  <https://discuss.pixls.us/t/video-editor-wont-recognize-png-codec-inside-mov-or-mp4-video-container-rendered-by-natron/25195>`__,
  by TrueFacts.
- `Render problems <https://discuss.pixls.us/t/issues-with-rendering/25075>`__,
  by ddondman.
- `A transparent GIF
  <https://discuss.pixls.us/t/transparent-gif-in-natron/13106>`__, by
  GelpatLucas.
- `Rendering without a file name
  <https://discuss.pixls.us/t/rendering-in-natron-without-file-name/21272>`__,
  by Amitava.

The FFmpeg wiki page on `H.264 encoding
<https://trac.ffmpeg.org/wiki/Encode/H.264>`__ and the documentation of the
`palettegen <https://ffmpeg.org/ffmpeg-filters.html#palettegen>`__ and
`paletteuse <https://ffmpeg.org/ffmpeg-filters.html#paletteuse>`__ filters
describe more options.

See also
--------

- :doc:`tutorials-ffmpeg-di`: ProRes, DNxHR and image sequences for editing
  and grading.
- :doc:`tutorials-ffmpeg-hevc`: H.265 for distribution, and color metadata.
- :ref:`compositing-projects-readers-video`: reading and writing video files
  in Natron.
