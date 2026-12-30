.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _tutorials-ffmpeg-hevc:

Encoding HEVC
=============

HEVC (High Efficiency Video Coding, also called H.265) is a video codec for
distribution: at the same visual quality, its files are much smaller than
H.264 files. It supports 10-bit and 12-bit images, which avoids banding in
gradients, and it is the usual codec for HDR video.

HEVC is not a good format for intermediate files: most frames are predicted
from other frames, so decoding a given frame is slow, and the compression is
lossy. Render your compositing to an image sequence or to a digital
intermediate (see :doc:`tutorials-ffmpeg-di`), and encode the HEVC file from
it as the last step.

There are two ways to encode HEVC:

- with the WriteFFmpeg node in Natron, which is simple, but only exposes a few
  settings;
- by rendering an image sequence from Natron, then encoding it with the
  ``ffmpeg`` command-line tool, which gives access to all the encoder
  settings and can add audio. This is the recommended way.

Both normally use the x265 encoder (``libx265`` in FFmpeg).


.. tutorial-project:: ffmpeg-hevc

Availability of x265
--------------------

x265 is distributed under the GNU GPL. Natron's GPL builds include FFmpeg
built with x265 (and x264 for H.264). Builds made with the ``COMMERCIAL``
license option leave out the GPL components, so they cannot write HEVC (or
H.264): use the ``ffmpeg`` command-line tool instead. The ``ffmpeg`` that
comes with these builds has no ``libx264``, ``libx265`` or ``libxvid``
either, so the commands below need another ``ffmpeg``, built with x265.

x265 can be built with 8-bit, 10-bit and 12-bit support, or with only some of
them. To see which pixel formats your copy supports, run:

.. code-block:: sh

   ffmpeg -h encoder=libx265

and look at the "Supported pixel formats" line: ``yuv420p10le`` means 10-bit
4:2:0 is available, ``yuv420p12le`` means 12-bit 4:2:0 is available. In
WriteFFmpeg, the **Show Avail.** button gives the same information.

Natron builds from 2.6.0 on (not the 2.6 pre-releases) include an
8/10/12-bit (multilib) x265 on every platform. Older macOS and Linux aarch64
builds may have an 8-bit-only x265: check as above.


Writing HEVC from Natron
------------------------

Use a Write node with a ``.mov``, ``.mp4`` or ``.mkv`` file name, select the
:ref:`WriteFFmpeg <fr.inria.openfx.WriteFFmpeg>` writer, and choose
``hev1 H.265 / HEVC (High Efficiency Video Coding) [libx265]`` in the
**Codec** menu. Then set:

- **Alpha**: leave it unchecked (the default). HEVC files for distribution
  have no alpha channel.
- **File Colorspace**: the display encoding of the video, usually Rec. 709
  (``Rec 709 Curve`` in Natron's default OpenColorIO config, *natron*).
- **Pref. Pixel Coding**: ``YUV420``. This is what players and web sites
  expect. The default, ``YUV422``, makes files that many players cannot
  decode.
- **Bit Depth**: ``10``. Check the result in **Selected Pixel Coding**,
  which should read ``YUV420/10``. If your x265 has no 10-bit support,
  WriteFFmpeg uses the highest bit depth that it has, and it reads
  ``YUV420/8``: the file is then 8-bit.
- **Output Quality**: the quality target (x265's constant rate factor, CRF).
  ``High Quality`` (CRF 20) or ``Perceptually Lossless`` (CRF 17) are good
  choices for delivery. If you select ``None``, the **Bitrate** parameter is
  used instead.
- **Encoding Speed**: x265's preset. Slower presets make smaller files at the
  same quality. It is only used when **Output Quality** is not ``None``.

The **Keyframe Interval** and **Max B-Frames** parameters are hidden for
x265.

The **Lossless** choice of **Output Quality** sets CRF 0, which is *not*
lossless with x265: it only gives the highest quality. For true lossless
encoding, also add ``x265-params=lossless=1`` in **Codec Options** (in the
**Advanced** group; this parameter is available from Natron 2.6).
**Codec Options** passes other encoder options too, for example
``tune=grain`` or ``x265-params='keyint=48:bframes=4'`` (values that contain
a colon must be quoted).

The file is tagged ``hev1``. Apple's players (QuickTime Player, iOS, Safari)
only play HEVC tagged ``hvc1``. Change the tag without re-encoding with:

.. code-block:: sh

   ffmpeg -i input.mp4 -c copy -tag:v hvc1 output.mp4

WriteFFmpeg writes the color primaries and the transfer function that match
the **File Colorspace** (Rec. 709 for ``Rec 709 Curve``), and the Y'CbCr
matrix that it converts RGB to Y'CbCr with: Rec. 709 when the image height is
720 or more, Rec. 601 below that, and Rec. 2020 with the Rec. 2020
primaries. x265 stores them in the HEVC bitstream. To change them without
re-encoding, for example in a file written by an application that leaves
them out, rewrite them in the bitstream and in the container (this command
also sets the ``hvc1`` tag):

.. code-block:: sh

   ffmpeg -i input.mp4 -c copy -bsf:v hevc_metadata=colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1 -color_primaries bt709 -color_trc bt709 -colorspace bt709 -tag:v hvc1 output.mp4

The ``hevc_metadata`` filter rewrites the values stored in the HEVC
bitstream (1 means Rec. 709 for all three), and the ``-color_primaries``,
``-color_trc`` and ``-colorspace`` options update the copies stored by the
MP4 or QuickTime container. When copying a stream with ``-c copy``, these
options do work. WriteFFmpeg does not write audio; to add it, see :doc:`tutorials-ffmpeg-audio`.


Encoding an image sequence with ffmpeg
--------------------------------------

Render the images from Natron with a Write node (for example to 16-bit TIFF
or PNG files, with **File Colorspace** set to Rec. 709), then encode them.
The commands below read ``render.0001.tif``, ``render.0002.tif``, … at
24 fps. Replace ``-framerate 24`` with your project's frame rate (for example
``-framerate 24000/1001`` for 23.976 fps), and add ``-start_number 1001`` if
the first frame is 1001.

10-bit HEVC in MP4, for delivery:

.. code-block:: sh

   ffmpeg -framerate 24 -i render.%04d.tif -c:v libx265 -preset slow -crf 20 -pix_fmt yuv420p10le -vf "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709" -tag:v hvc1 -movflags +faststart output.mp4

The options are:

- ``-c:v libx265``: encode with x265.
- ``-preset slow``: the speed/compression trade-off, from ``ultrafast`` to
  ``veryslow``. The default is ``medium``.
- ``-crf 20``: the quality. Lower values give better quality and larger
  files; 18 to 24 is the usual range. The default is 28.
- ``-pix_fmt yuv420p10le``: 10-bit Y'CbCr 4:2:0 (the "Main 10" profile). Use
  ``yuv420p`` for 8-bit ("Main" profile) if the file must play on old
  devices. ``yuv422p10le``, ``yuv444p10le`` and the 12-bit formats are also
  available, but few players support them. If your x265 is 8-bit only (as in
  some older builds), ffmpeg does not fail: it prints "auto-selecting
  format 'yuv420p'" and writes an 8-bit file. Check that ffprobe reports
  ``profile=Main 10`` (see `Color metadata`_ below).
- ``-vf "setparams=..."``: the color metadata, see below.
- ``-tag:v hvc1``: the tag that Apple's players need.
- ``-movflags +faststart``: put the index at the start of the file, so that
  playback over the network can start before the download ends.

To reach a given file size rather than a given quality, encode in two passes
with a target bit rate (here 8 Mbit/s):

.. code-block:: sh

   ffmpeg -framerate 24 -i render.%04d.tif -c:v libx265 -preset slow -b:v 8M -x265-params pass=1 -pix_fmt yuv420p10le -vf "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709" -an -f null /dev/null

.. code-block:: sh

   ffmpeg -framerate 24 -i render.%04d.tif -c:v libx265 -preset slow -b:v 8M -x265-params pass=2 -pix_fmt yuv420p10le -vf "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709" -tag:v hvc1 -movflags +faststart output.mp4

On Windows, replace ``/dev/null`` with ``NUL``. The first pass writes
``x265_2pass.log`` files, which you can delete afterwards.

Lossless HEVC (lossless with respect to the 10-bit Y'CbCr 4:4:4 images; the
conversion from RGB is not lossless):

.. code-block:: sh

   ffmpeg -framerate 24 -i render.%04d.tif -c:v libx265 -x265-params lossless=1 -pix_fmt yuv444p10le -vf "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709" output.mkv

Other x265 settings can be given with ``-x265-params``, as a list of
``key=value`` pairs separated by colons. See the
`x265 documentation <https://x265.readthedocs.io/en/master/cli.html>`_ for
the list.

To add a sound track, give the audio file as a second input and encode it
to AAC:

.. code-block:: sh

   ffmpeg -framerate 24 -i render.%04d.tif -i audio.wav -c:v libx265 -preset slow -crf 20 -pix_fmt yuv420p10le -vf "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709" -tag:v hvc1 -c:a aac -b:a 192k -shortest -movflags +faststart output.mp4

``-shortest`` stops the output at the end of the shorter input, so that a
sound track longer than the images does not add frozen frames at the end.
See :doc:`tutorials-ffmpeg-audio` for more.


Color metadata
--------------

Video files store three values that tell players how to display the images:
the color primaries, the transfer function (the "gamma"), and the matrix used
to convert between RGB and Y'CbCr. If they are missing, players guess, and
the colors or the contrast may look different from Natron's viewer.

The ``setparams`` filter sets them. For Rec. 709 video:

.. code-block:: sh

   -vf "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709"

ffmpeg uses the ``colorspace`` value to convert the RGB images to Y'CbCr, and
writes all three values in the file. Without it, ffmpeg converts with the
Rec. 601 matrix and writes no metadata. When encoding, use ``setparams``
rather than the ``-color_primaries``, ``-color_trc`` and ``-colorspace``
output options: with FFmpeg 9, ``-color_primaries`` and ``-color_trc`` are
ignored when the input is an image sequence.

These values only describe the images: they do not convert them. The images
must already be encoded the way the metadata says, which is why the
**File Colorspace** of the Write node that renders them matters.

To check the result:

.. code-block:: sh

   ffprobe -v error -select_streams v:0 -show_entries stream=codec_name,codec_tag_string,profile,pix_fmt,color_range,color_space,color_primaries,color_transfer -of default=noprint_wrappers=1 output.mp4

For the 10-bit MP4 command above, it prints:

.. code-block:: none

   codec_name=hevc
   profile=Main 10
   codec_tag_string=hvc1
   pix_fmt=yuv420p10le
   color_range=tv
   color_space=bt709
   color_transfer=bt709
   color_primaries=bt709

``unknown`` means that a value is missing. To fix the metadata of an existing
HEVC file without re-encoding, use the ``hevc_metadata`` bitstream filter, as
shown in the WriteFFmpeg section above. Its values are the numbers defined in
the HEVC standard:

.. list-table::
   :header-rows: 1

   * - ``hevc_metadata`` option
     - Rec. 709
     - Rec. 2020 / HDR10
   * - ``colour_primaries``
     - 1
     - 9 (Rec. 2020)
   * - ``transfer_characteristics``
     - 1
     - 16 (PQ)
   * - ``matrix_coefficients``
     - 1
     - 9 (Rec. 2020 non-constant luminance)

For example, to mark an existing file as HDR10 (PQ, Rec. 2020):

.. code-block:: sh

   ffmpeg -i input.mp4 -c copy -bsf:v hevc_metadata=colour_primaries=9:transfer_characteristics=16:matrix_coefficients=9 -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc -tag:v hvc1 output.mp4

This only changes the color metadata: the mastering display and content
light level metadata of HDR10 are written by x265 when encoding (see
below).


HDR10
-----

HDR10 files use 10-bit Y'CbCr 4:2:0, Rec. 2020 primaries, and the PQ (SMPTE
ST 2084) transfer function, plus metadata about the mastering display and the
brightness of the content. The images must be rendered from Natron already
encoded with PQ and Rec. 2020 primaries, which requires an OpenColorIO
configuration that has such a color space (the default configuration does
not). Then encode them with:

.. code-block:: sh

   ffmpeg -framerate 24 -i render.%04d.tif -c:v libx265 -preset slow -crf 18 -pix_fmt yuv420p10le -vf "setparams=color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc" -x265-params "hdr10=1:repeat-headers=1:master-display=G(13250,34500)B(7500,3000)R(34000,16000)WP(15635,16450)L(10000000,1):max-cll=1000,400" -tag:v hvc1 output.mp4

``master-display`` describes the display used for grading (here a display
with P3 primaries, a D65 white point and a 1000 cd/m² peak). ``max-cll``
gives two values in cd/m²: MaxCLL, the brightest pixel of the content, and
MaxFALL, the highest average brightness of a frame. Replace them with the
values for your content.


Hardware encoders
-----------------

Hardware encoders use the GPU or the video engine of the computer. They are
much faster than x265, but they usually make larger files at the same
quality, and their output differs from one device to another. Natron's
builds have these HEVC encoders, in WriteFFmpeg and in the ``ffmpeg`` that
comes with Natron:

- **macOS:** ``hevc_videotoolbox`` (Apple's VideoToolbox).
- **Linux:** ``hevc_nvenc`` (NVIDIA GPUs, driver 570 or newer),
  ``hevc_amf`` (AMD GPUs, with AMD's proprietary driver) and ``hevc_qsv``
  (Intel GPUs from the 11th-generation Core on, with Intel's oneVPL GPU
  runtime, ``libmfx-gen``). On Linux aarch64, only ``hevc_nvenc`` can open:
  the AMD and Intel drivers that the other two need are for x86-64.
- **Windows (x86-64):** ``hevc_mf`` (Media Foundation), ``hevc_nvenc``,
  ``hevc_amf`` and ``hevc_qsv``.
- **Windows on Arm:** ``hevc_mf`` only.

Natron bundles no driver: each encoder loads the GPU driver or the runtime
when it opens, and does not open on a computer without them. Their H.264 and
AV1 counterparts (``h264_nvenc``, ``av1_qsv``, …) are there too, as well as
``prores_videotoolbox`` on macOS. Builds made with the ``COMMERCIAL`` license
option have the same hardware encoders on every platform, so they can write
HEVC that way, but on a computer without the device their HEVC renders fail:
these builds have no ``libx265`` for Software Fallback (below) to use.

**In WriteFFmpeg,** the hardware encoders come at the end of the **Codec**
menu, which is the same on every computer. When the selected one does not
open on this computer, a warning on the node says so. The **Hardware
Encoders...** button (next to **FFmpeg Info...**) opens each of them once
and reports which ones can be used here. **Software Fallback**, checked by
default and shown only for hardware encoders, makes a render on a computer
without the device use the software encoder of the same codec instead
(``libx265`` for HEVC), with the same chroma subsampling and bit depth, and a
warning names both encoders. Uncheck it to make such a render fail.

The hardware encoders take the **Bitrate**, **Quality** (minimum and maximum
quantizer), **Keyframe Interval** and **Max B-Frames** parameters, but not
**Output Quality** and **Encoding Speed**, which are x265's. To encode at a
constant quality instead of a bitrate, set **Bitrate** to 0 and give the
encoder's own quality option in **Codec Options**: for example
``global_quality=65`` (0 to 100, higher is better) for
``hevc_videotoolbox``, ``cq=23`` (lower is better) for ``hevc_nvenc``, or
``global_quality=25`` (1 to 51, lower is better) for ``hevc_qsv``. The FFmpeg
documentation of each encoder lists its options. Hardware encoders only get
Y'CbCr pixel formats, and ``hevc_videotoolbox`` writes an alpha channel only
with ``alpha_quality`` above 0 in **Codec Options** (for example
``alpha_quality=0.5``): with its default, 0, a warning says that the alpha
channel is dropped.

**With the ffmpeg command-line tool,** run ``ffmpeg -encoders`` to see which
encoders your ``ffmpeg`` has. For example, on macOS:

.. code-block:: sh

   ffmpeg -framerate 24 -i render.%04d.tif -c:v hevc_videotoolbox -profile:v main10 -q:v 65 -pix_fmt p010le -vf "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709" -tag:v hvc1 output.mp4

``-q:v`` sets the quality, from 1 to 100 (higher is better).

See also
--------

- :doc:`thenodes-image-write`: the parameters of the Write node.
- :ref:`compositing-color-management`: the colorspaces used when writing
  files.
