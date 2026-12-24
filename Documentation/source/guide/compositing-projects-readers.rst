.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _compositing-projects-readers:

Reading and writing files
=========================

Images enter a Natron project through **Read** nodes and leave it through
**Write** nodes. This page explains how to load footage, how Natron picks the
plug-in that decodes or encodes a file, which file formats are supported, and
how image sequences, views and missing frames are handled.

.. _compositing-projects-readers-sequences-first:

Use image sequences rather than videos
--------------------------------------

The preferred way to bring footage into Natron is an **image sequence**: one
file per frame (for example ``shot010.0001.exr``, ``shot010.0002.exr``, ...).

- Natron can read any frame of a sequence directly, in any order, and several
  frames at the same time. Compositing does this all the time: scrubbing
  the timeline, rendering on several threads, or a node that needs
  neighbouring frames.
- A damaged or missing frame only affects that frame.
- A render that stops half-way can be resumed: the frames already written stay
  valid.

Video files can be read and written (see :ref:`compositing-projects-readers-video`),
but most video codecs compress several frames together, so getting one frame
means decoding others first. This is slow, and some files do not seek
accurately. Avoid using videos with inter-frame compression as input, which
includes H.264 (AVC) and H.265 (HEVC) as produced by most cameras and phones.
Intra-frame codecs such as ProRes or DNxHR work, but are slower to read than
image files.

If your footage is a video, convert it to an image sequence first: DPX, EXR,
TIFF, PNG or JPEG, depending on the quality and bit depth of the source. See the
tutorial :doc:`tutorials-imagesequence`.


Loading footage
---------------

There are three ways to load footage into Natron:

- Add a Read node from the :doc:`toolbar <getstarted-environment-toolbar>`
  (**Image > Read**) and select your media:

.. image:: _images/compositing-Read_node00.png
   :width: 20%



- In the Node Graph, press :kbd:`R` and select your media:

.. image:: _images/compositing-Read_node02.png


- Drag'n'drop your media to the Node Graph:

.. image:: _images/compositing-projects-readers_01.png


.. note:: To see the imported footage in the Viewer, select the Read node in the Node Graph and press :kbd:`1`.

In the file dialog, the files of an image sequence are shown as a single item,
with the frame range next to the name. Selecting that item loads the whole
sequence in one Read node.

In the Properties panel on the right side you can make several adjustments to your Read node:

.. image:: _images/compositing-Read_node01.png


See :doc:`The Reader node <thenodes-image-read>` section for more information.


How Natron chooses a decoder or an encoder
------------------------------------------

The Read and Write nodes do not decode or encode files themselves. Each of them
holds a file-format plug-in (a *decoder* or an *encoder*), which is chosen from
the extension of the file name. For example, a ``.png`` file is read by
:ref:`ReadPNG <fr.inria.openfx.ReadPNG>`, a ``.exr`` file by
:ref:`ReadOIIO <fr.inria.openfx.ReadOIIO>` and a ``.mov`` file by
:ref:`ReadFFmpeg <fr.inria.openfx.ReadFFmpeg>`. The parameters of that plug-in
appear in the Properties panel of the Read or Write node, which is why the
parameters change when you change the file type.

Several plug-ins can often handle the same extension. Each one declares a
score for the formats it supports, and by default Natron uses the plug-in with
the highest score. To use another one for a single node, change the **Decoder**
parameter of the Read node or the **Encoder** parameter of the Write node: the
menu lists the plug-ins that can handle the extension of the current file,
best first. **Default** means "the plug-in with the highest score".

.. _decoder-version:

Decoder and encoder versions
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A plug-in can exist in several major versions, for example ReadSVG 3 and
ReadSVG 4 in openfx-arena, which may give different results. Since Natron 2.6,
a project saves the major version of the decoder of each Read node and of the
encoder of each Write node, and loads that version again, so that an old
project renders as it did when it was saved. If that version is no longer
installed, Natron uses the closest higher version, or else the newest one.
Projects saved by Natron 2.5 and earlier have no version, and get the lowest
installed one, which is usually the one those versions used.

New Read and Write nodes get the newest version, and so does a node when you
choose another decoder or encoder, or a file that needs another one. To use
the newest version in an old project, create a new Read or Write node.

If no installed plug-in supports an extension, the Read or Write node reports
that it could not find a decoder or an encoder for that file format.

You can see what the decoder found in a file (resolution, channels, bit depth,
frame range, metadata) with the **File Info...** button of the Read node.

All the plug-ins convert the pixels to 32-bit floating point when reading, and
from 32-bit floating point when writing. Inside the Node Graph, the bit depth of
the file does not matter: it only matters for what is written to disk.


Supported file formats
----------------------

The table lists the formats that the plug-ins bundled with Natron can read and
write, and which plug-in is used by default. The exact list depends on how the
libraries were compiled: ReadOIIO and WriteOIIO only offer the formats that
their OpenImageIO library was built with, so some formats (marked "depends on
the build" below) are missing from some Natron builds. See also
:ref:`compositing-projects-readers-gpl`. Plug-ins installed separately can add
more formats.

.. list-table::
   :header-rows: 1
   :widths: 16 22 20 20 22

   * - Format
     - Extensions
     - Read by
     - Written by
     - Notes
   * - OpenEXR
     - ``exr``
     - :ref:`ReadOIIO <fr.inria.openfx.ReadOIIO>`
     - :ref:`WriteOIIO <fr.inria.openfx.WriteOIIO>`
     - 16-bit or 32-bit float. The only format that stores several layers and
       several views in one file. Recommended for intermediate and final
       renders.
   * - DPX
     - ``dpx``
     - ReadOIIO
     - WriteOIIO
     - 8 to 16-bit integer. Common for film scans and digital intermediates.
   * - Cineon
     - ``cin``
     - ReadOIIO
     - (none)
     - 10-bit log film scans. Read only.
   * - TIFF
     - ``tif``, ``tiff``, ``tx``, ``env``, ``sm``, ``vsm``
     - ReadOIIO
     - WriteOIIO
     - 8 or 16-bit integer, or float; alpha.
   * - PNG
     - ``png``
     - :ref:`ReadPNG <fr.inria.openfx.ReadPNG>`
     - :ref:`WritePNG <fr.inria.openfx.WritePNG>`
     - 8 or 16-bit integer; alpha. ReadOIIO and WriteOIIO can also be selected.
   * - JPEG
     - ``jpg``, ``jpeg``, ``jpe``, ``jif``, ``jfif``, ``jfi``
     - ReadOIIO
     - WriteOIIO
     - 8-bit, lossy, no alpha. The Natron builds read an Ultra HDR JPEG (a
       JPEG with an HDR gain map, as written by recent phones) as its HDR
       image: linear, 16-bit float, with alpha. That image keeps the
       primaries of the file (Display P3 on most phones, sometimes
       Rec. 2020). ReadOIIO picks the OCIO config's matching linear
       color space (by name, alias, role, interop ID, or OCIO's
       built-in color space recognition). If the config has none, as
       in the blender, natron and nuke-default configs, it reads the
       image as linear Rec. 709 without a gamut conversion and shows a
       warning; a Display P3 image then looks slightly desaturated.
   * - JPEG 2000
     - ``jp2``, ``j2k``, ``j2c``, ``jph``
     - ReadOIIO
     - WriteOIIO
     - 8 to 16-bit integer; alpha. ReadOIIO also reads High-Throughput
       JPEG 2000 (HTJ2K) ``.jph`` files. WriteOIIO writes ``jp2``, ``j2k``
       and ``j2c``, and its ``.j2c`` files are HTJ2K codestreams. Writing
       ``.jph`` does not work: for HTJ2K, write ``.j2c``.
   * - Targa
     - ``tga``, ``tpic``
     - ReadOIIO
     - WriteOIIO
     - 8-bit; alpha.
   * - SGI
     - ``sgi``, ``rgb``, ``rgba``, ``bw``, ``int``, ``inta``
     - ReadOIIO
     - WriteOIIO
     -
   * - BMP
     - ``bmp``
     - :ref:`ReadMisc <fr.inria.openfx.ReadMisc>`
     - WriteOIIO
     - ReadOIIO does not read BMP files.
   * - Radiance HDR
     - ``hdr``
     - ReadOIIO
     - WriteOIIO
     - 32-bit float RGB, no alpha.
   * - PFM
     - ``pfm``
     - :ref:`ReadPFM <fr.inria.openfx.ReadPFM>`
     - WriteOIIO
     - 32-bit float. :ref:`WritePFM <fr.inria.openfx.WritePFM>` can also be
       selected as the Encoder.
   * - Netpbm
     - ``pbm``, ``pgm``, ``ppm``
     - ReadOIIO
     - WriteOIIO
     -
   * - HEIF
     - ``heic``, ``heif``
     - ReadOIIO
     - WriteOIIO
     - Depends on the build (HEIF support in OpenImageIO).
   * - JPEG XL
     - ``jxl``
     - ReadOIIO
     - WriteOIIO
     - 8 or 16-bit integer, or float; alpha. WriteOIIO writes lossless
       files at Quality 100 (the default), lossy files below. The Natron
       builds for macOS, Linux and Windows have it; other builds need an
       OpenImageIO 2.6 or later built with libjxl.
   * - WebP
     - ``webp``
     - ReadOIIO
     - WriteOIIO
     - The Natron builds for macOS, Linux and Windows have it; other builds
       depend on WebP support in OpenImageIO.
   * - GIF
     - ``gif``
     - ReadFFmpeg
     - WriteFFmpeg
     - Read and written as a video, including animated GIFs. ReadOIIO does
       not read GIF files.
   * - Photoshop
     - ``psd`` (also ``psb``, ``pdd``)
     - :ref:`ReadPSD <net.fxarena.openfx.ReadPSD>` (``psd``), ReadOIIO
       (``psb``, ``pdd``)
     - (none)
     - Read only. ReadPSD gives access to the layers of the file, and can use the
       embedded ICC color profile.
   * - GIMP
     - ``xcf``
     - ReadPSD
     - (none)
     - Layers.
   * - Krita
     - ``kra``
     - :ref:`ReadKrita <fr.inria.openfx.ReadKrita>`
     - (none)
     -
   * - OpenRaster
     - ``ora``
     - :ref:`OpenRaster <fr.inria.openfx.OpenRaster>`
     - (none)
     - Layers.
   * - SVG
     - ``svg``, ``svgz``
     - :ref:`ReadSVG <net.fxarena.openfx.ReadSVG>`
     - (none)
     - Vector image, rendered at the resolution set by the DPI parameter.
       Layers.
   * - PDF
     - ``pdf``
     - :ref:`ReadPDF <fr.inria.openfx.ReadPDF>`
     - (none)
     - Each page is a layer.
   * - CorelDRAW
     - ``cdr``
     - :ref:`ReadCDR <fr.inria.openfx.ReadCDR>`
     - (none)
     -
   * - Camera raw
     - ``crw``, ``cr2``, ``nef``, ``raf``, ``dng`` and others
     - ReadOIIO (with LibRaw)
     - (none)
     - Demosaicing options are in the RAW group of the Read node.
   * - Other OpenImageIO formats
     - ``dds``, ``fits``, ``ico``, ``iff``, ``ptex``, ``rla``, ``pic``,
       ``zfile``
     - ReadOIIO
     - WriteOIIO (except ``dds`` and ``pic``, which are read only)
     - Ptex depends on the build; the macOS builds do not have it.
   * - Other ImageMagick formats
     - ``pcx``, ``xpm``, ``miff``
     - ReadMisc
     - (none)
     -
   * - Video
     - ``mov``, ``mp4``, ``mkv``, ``avi``, ``webm``, ``mxf``, ``mpg``,
       ``ts``, ``m2ts``, ``mts``, ``ogv``, ``flv``, and the other containers
       of FFmpeg
     - :ref:`ReadFFmpeg <fr.inria.openfx.ReadFFmpeg>`
     - :ref:`WriteFFmpeg <fr.inria.openfx.WriteFFmpeg>`
     - See :ref:`compositing-projects-readers-video`.

The reference pages of :ref:`ReadOIIO <fr.inria.openfx.ReadOIIO>`,
:ref:`WriteOIIO <fr.inria.openfx.WriteOIIO>` and the other plug-ins list
their extensions. In ReadOIIO and WriteOIIO, the **OpenImageIO Info...**
button lists the formats of the OpenImageIO library that your build uses.

Bit depth when writing
~~~~~~~~~~~~~~~~~~~~~~

WriteOIIO has a **Bit Depth** parameter. When it is set to **auto**, the bit
depth depends on the format: 16-bit float for EXR, 32-bit float for HDR, 8-bit
for JPEG, PNG, Targa, BMP and the other 8-bit formats, and 16-bit integer for
the others (DPX, TIFF, JPEG 2000, ...). Set it explicitly when you need, for
example, 10-bit DPX or 32-bit float EXR.

.. _readers-layers:

Layers and alpha
~~~~~~~~~~~~~~~~

When a file contains several layers (EXR, TIFF, PSD, XCF, SVG, PDF, ...), the
**Output Layer** parameter of the Read node selects the layer that goes to the
main color channels. All the layers are also available downstream, for example
with a :ref:`Shuffle <net.sf.openfx.ShufflePlugin>` node, or with the layer
menus of the nodes. See :doc:`compositing-channels`, and
:ref:`channels-layer-conversion` for what a node gets from a layer with
fewer than four channels, such as a depth pass.

The layers of an image editor and the layers of an OpenEXR file are not the
same thing. In a Photoshop (PSD) or GIMP (XCF) file, the layers are images
stacked with blending modes: ReadPSD gives each one as a layer, without its
blending mode, and its **Default** layer is the composite image (the one saved
in a PSD file, or the visible layers of an XCF file merged with their modes).
To change one layer, rebuild the composite in Natron with Merge nodes. In a
multi-layer OpenEXR file, the layers are the channels of one image, such as
the passes of a 3D render. The pages of a multi-page TIFF file are layers only
if they have a name of their own; otherwise, only the first page is read. To
bring the layers of another image editor into Natron, save them as a PSD file,
or each one as a separate file. Asked on the pixls.us forum: `Can Natron use
image layers from Darktable or Gimp?
<https://discuss.pixls.us/t/can-natron-use-image-layers-from-darktable-or-gimp/33976>`__, by
blueskies7.

To write several layers in one file, check **All Planes** in WriteOIIO and
write to OpenEXR.

Colorspace and premultiplication
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Natron works with linear, premultiplied images: the Read node converts the
file from its **File Colorspace** and **File Premult**, and the Write node
converts back to its **File Colorspace** using its **Input Premult**. These
parameters are guessed from the file type, so check them with log footage and
with files that do not follow the usual conventions (see
:ref:`fr.inria.built-in.Read` and :ref:`fr.inria.built-in.Write`).
ReadOIIO guesses the **File Colorspace** from the color space that the file
declares (or, when it declares none, from the name of its ICC profile, for the
common sRGB, Rec. 709 and Cineon ones), when the OCIO config has a matching
one, and from the bit depth otherwise: sRGB for 8-bit files, Cineon log for
10- to 16-bit Cineon and DPX files, Rec. 709 for other 10- to 16-bit integer
files, and linear (``scene_linear``) for the others. When the config lacks
that guess too, the **File Colorspace** stays at its default,
``scene_linear``. When the file declares a color space (or one of these ICC
profiles) that the config lacks, ReadOIIO also shows a warning until you set
the **File Colorspace** yourself; a file that declares none gets no warning.

.. _compositing-projects-readers-patterns:

Image sequences and file name patterns
--------------------------------------

The file name of a Read or Write node can contain patterns, which Natron
replaces with the frame number and the view name:

``#``
    One ``#`` per digit of the frame number: ``shot.####.exr`` is
    ``shot.0001.exr``, ``shot.0002.exr``, ... For Write nodes, the frame number
    is padded with zeros to that number of digits. Negative frames are written
    as ``printf`` does, with the ``-`` counted in the width: frame -5 is
    ``shot.-005.exr`` (Natron 2.5 and older wrote ``shot.00-5.exr``), and a
    ``-`` right before the pattern is read as the sign of the frame number.

``%04d``
    The same in ``printf`` notation: ``shot.%04d.exr`` is the same as
    ``shot.####.exr``. ``%d`` gives frame numbers without padding.

``%V``
    The full name of the view, as defined in the project settings (for
    example ``Left`` and ``Right``).

``%v``
    The first letter of the view name, in upper case (``L`` and ``R``).

When reading, the view patterns ignore case: ``%v`` matches ``l`` and ``L``,
``%V`` matches ``left`` and ``Left`` (and ``view2``, ``view3``, ... for other
views).

When the file name of a Write node has no frame number pattern, every frame is
written to the same file, and each one replaces the previous one. This is only
useful for a single frame, or for a video file.

Views
~~~~~

The view patterns are used in stereo and multi-view projects. A Write node with
``%V`` or ``%v`` in its file name writes one file per view. Without a view
pattern, all the views must go to a single file, which only OpenEXR supports
(see the **Views** and **Parts** parameters of WriteOIIO). A Read node with a
view pattern in its file name reads one file per view, and a Read node on a
multi-view EXR file gives all its views. See :doc:`compositing-stereo`, and the
:ref:`JoinViews <fr.inria.built-in.JoinViews>` and
:ref:`OneView <fr.inria.built-in.OneView>` nodes.

Frame range and missing frames
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The Read node gets the frame range of the sequence from the files on disk. The
**First Frame** and **Last Frame** parameters can restrict it, and
**Starting Time** or **Time Offset** (selected by **Frame Mode**) move the clip
on the timeline.

**Before** and **After** set what the node outputs outside of that range:
**Hold** the first or last frame (the default), **Loop**, **Bounce**, a **Black**
image, or an **Error**.

**On Missing Frame** sets what happens when a frame inside the range is missing
on disk. The default, **Error**, reports an error, so that a missing frame is
not silently replaced in the output: since Natron 2.6, this makes the render
fail (see :ref:`render-failures`). **Hold previous**, **Load next** and
**Load nearest** use another frame of the sequence instead, and **Black**
outputs a black image.

Proxy files
~~~~~~~~~~~

The **Proxy File** parameter of the Read node can point to a lower-resolution
version of the same footage. Natron reads it instead of the full-resolution
files when the proxy mode of the Viewer is on. See :doc:`compositing-projects-proxy`.


.. _compositing-projects-readers-video:

Video files
-----------

Videos are read by :ref:`ReadFFmpeg <fr.inria.openfx.ReadFFmpeg>` and written by
:ref:`WriteFFmpeg <fr.inria.openfx.WriteFFmpeg>`, which use the
`FFmpeg <https://ffmpeg.org>`_ libraries. Most containers and codecs that FFmpeg
supports can be read, but see
:ref:`compositing-projects-readers-sequences-first` for the limitations. Some
combinations, such as an AVI file containing H.264 or MPEG-2 video, have no
timestamps and cannot be read frame by frame: move the video to another
container (for example MOV) with the ``ffmpeg`` command-line tool first.

To write a video, choose the container with the file extension (or the
**Container** parameter) and the **Codec**. The Codec menu says which
containers each codec is compatible with. The default codec, Apple ProRes 4444,
is a good choice for a high-quality master that other applications can read.
For distribution files, render an image sequence or a high-quality master
first, then convert it with ``ffmpeg``: this gives access to all the options of
the encoders, and to audio. WriteFFmpeg does not write audio. See
:doc:`tutorials-ffmpeg`, and :doc:`tutorials-delivery` for the format to give
to each recipient.


.. _compositing-projects-readers-gpl:

Formats and codecs that depend on the build
-------------------------------------------

Some libraries that the file-format plug-ins use are distributed under the GPL
license. They are only included in builds of Natron made under the GPL. Builds
made under a non-GPL license (the ``COMMERCIAL`` setting of the Natron build
scripts) do not have them:

- **WriteFFmpeg**: the H.264 encoders ``libx264`` and ``libx264rgb``, the
  H.265/HEVC encoder ``libx265``, and the MPEG-4 part 2 encoder ``libxvid``.
  Without them, H.264 can still be written with ``libopenh264`` if FFmpeg was
  built with it, and MPEG-4 part 2 with FFmpeg's own ``mpeg4`` encoder. Reading
  H.264 and H.265 videos does not depend on the license.
- **ReadOIIO**, camera raw files: the demosaicing algorithms AHD-Mod, AFD, VCD,
  Mixed and LMMSE come from the GPL2 demosaic pack of LibRaw, and AMaZE from
  the GPL3 pack. The packages distributed by the Natron developers include both
  packs. When an algorithm is not available, the **Demosaic** parameter falls
  back to AHD.

- **WriteOIIO**, HEIF files: the H.264 (AVC) encoder of libheif is x264, and
  its usual H.265/HEVC encoder is x265, both under the GPL. Builds made under a
  non-GPL license use a libheif without them: HEIC (H.265) files are written
  with the kvazaar encoder instead (the files may be larger at the same
  quality), and HEIF files with H.264 can be read but not written. Reading
  HEIF files does not depend on the license.
- **ReadOIIO**, TIFF files, on Windows: the JBIG compression of libtiff comes
  from JBIG-KIT, under the GPL, so JBIG-compressed TIFF files (black-and-white
  fax images) cannot be read.
- **ReadPDF**: this reader uses poppler, which is under the GPL, so non-GPL
  builds do not have it.
- **AudioCurve**: this node uses SoX, which links GPL libraries, so non-GPL
  builds do not have it.

A project that uses a node that a build does not have loads without that node
(with a warning).

On Windows and macOS, the build scripts check that a non-GPL build does not
contain any of these GPL libraries. Non-GPL builds for Linux are not possible
yet.

The menus of WriteFFmpeg only show the codecs and containers of the FFmpeg
libraries that Natron uses, so a codec that is missing from the **Codec** menu
is not available in your build.

See also
--------

- :ref:`tutorials-svgworkflow`: preparing an SVG file in Inkscape and using
  its layers in Natron.
- :ref:`tutorials-ffmpeg-di`: producing digital intermediates, and converting
  them back to images.
