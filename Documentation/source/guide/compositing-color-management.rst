.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _compositing-color-management:

Color management with OpenColorIO
=================================

Images come from many sources: camera files in a log encoding, sRGB stills
from the web, linear EXR renders from a 3D package. To combine them correctly,
Natron converts all of them to one common **working space** when they are
read, does all the compositing in that space, and converts the result to the
colorspace of each output file when it is written. The conversions are done
by `OpenColorIO <https://opencolorio.org>`_ (OCIO), the color management
library used by most visual effects software, which reads the list of
available colorspaces from a **configuration file**.

This page explains the working space, how the OpenColorIO configuration is
chosen, the colorspace settings of the Read and Write nodes, how the Viewer
displays images, and the OCIO nodes.


The linear working space
########################

Most image files store **display-referred**, non-linear values: an 8-bit sRGB
JPEG or PNG, or a Rec.709 video, encodes brightness with a curve that matches
the response of a monitor and uses the available code values efficiently.
Camera files often use a **log** encoding (Cineon, ARRI LogC, Sony S-Log,
Panasonic V-Log...), which keeps a wide range of brightness in 10 or 12
bits.

Neither is suited to compositing. Blurs, merges, motion blur, defocus and
color corrections such as **gain** and **exposure** only behave like real light
when pixel values are proportional to the amount of light, that is, in a
**scene-linear** space. In a linear space, 0.18 is middle grey, 1.0 is the
white of a diffuse surface, and highlights can go far above 1.0: Natron
processes images in 32-bit floating point, so values above 1 and below 0 are
kept.

So the normal workflow is:

1. Each **Read** node converts its file from the file's colorspace to the
   working space (*linearization*).
2. All the nodes in the tree work on linear images.
3. The **Viewer** converts the linear image to the colorspace of your monitor,
   for display only.
4. Each **Write** node converts the linear image to the colorspace expected by
   the output file.

In the OpenColorIO configuration, the working space is the colorspace with the
``scene_linear`` role, for example ``Linear sRGB / REC.709 D65`` in the
*natron* configuration or ``linear`` in *nuke-default*.


Choosing the OpenColorIO configuration
######################################

An OpenColorIO configuration (a ``config.ocio`` file, plus the LUT files it
uses) defines the colorspaces, their names, the roles (such as
``scene_linear``), the displays and views, and the looks. Natron has one
global configuration, chosen in the preferences or with the ``OCIO``
environment variable (see below). The Read and Write nodes, and most OCIO
nodes, have their own **OCIO Config File** parameter, which defaults to the
global configuration: such a node uses the global configuration unless this
parameter names another file (see :ref:`ocio-node-config`). OCIOFileTransform
and OCIOCDLTransform have none: they always use the global configuration.

Configurations bundled with Natron
----------------------------------

Natron ships with two configurations from the
`NatronGitHub/OpenColorIO-Configs <https://github.com/NatronGitHub/OpenColorIO-Configs>`_
repository, installed in the ``Resources/OpenColorIO-Configs`` folder of the
Natron installation:

- **natron** (the default): a small configuration whose working space
  (``scene_linear``) is ``Linear sRGB / REC.709 D65``. It has the sRGB,
  Rec.709, Rec.1886, Gamma 2.2 and Gamma 2.4 encodings, Display P3,
  AdobeRGB, Cineon and Josh Pines log curves, the common camera log
  encodings (ARRI LogC3 and LogC4, Sony S-Log3, Panasonic V-Log, RED
  Log3G10, Canon Log 2 and 3, Blackmagic Film Generation 5), each as a
  curve alone or with the camera gamut, ACES2065-1, and raw data. Its
  displays are ``sRGB``, ``Rec.1886 Rec.709`` and ``Display P3``, each with
  a ``Standard`` and a ``Raw`` view, and it has no looks. It also keeps the
  ``sRGB / REC.709 Reference`` and ``DCI-P3 Reference`` displays of Natron
  2.5, with their views, and all the colorspaces of Natron 2.5's *natron*
  configuration, so that the colorspace and display names of projects made
  with it still resolve (but see the LUT files that it no longer has, below).
  It needs OpenColorIO 2.0 or later.
- **nuke-default**: the colorspaces of Nuke's default configuration
  (``linear``, ``sRGB``, ``rec709``, ``Cineon``, gamma curves and many camera
  log curves: AlexaV3LogC, SLog3, REDLog, CLog...), and no looks. Use it to
  exchange projects and files with a facility that uses Nuke's defaults.

Both are distributed under the BSD 3-Clause license, like OpenColorIO
itself; their license is in the **Third-Party components** tab of Natron's
**About** window, as *OpenColorIO-Configs*. *natron*
started as a configuration that Troy Sobotka donated to Natron, and
*nuke-default* comes from Sony Pictures Imageworks' original OpenColorIO
configurations; the repository's README says where each comes from.

Projects made with Natron 2.5 may name colorspaces of its *blender* or
*nuke-default* configurations. When such a project is opened with *natron*,
the default configuration, the old names that have the same transform as a
colorspace of *natron* are aliases of it: ``sRGB``, ``nuke_rec709``,
``Cineon``, ``V-Log``, ``AlexaV3LogC`` and ``SLog3`` of *blender*, and
``sRGB``, ``sRGBf``, ``rec709``, ``Cineon``, ``Gamma2.2``, ``Gamma2.4``,
``BT1886``, ``AlexaV3LogC``, ``SLog3`` and ``Log3G10`` of *nuke-default*.
They match within 1.2e-4 (relative above 1), in both directions, for encoded
values from 0 to 1, as in every integer file, and for the linear values that
these encode. Outside that range they differ: the sRGB, Rec.709 and Cineon
curves of *natron* clip encoded values to 0 to 1, where the old ones continue
down to -0.125 and up to 1.125 (4.875 for ``sRGBf`` and for *blender*'s
``sRGB``); its Gamma 2.2 and 2.4 pass negative values through, where
*nuke-default*'s give 0; and its camera log curves continue beyond -0.125 to
1.125, where the old look-up tables clamp. *natron* also has, under the same
names and with the same transforms, the linear and raw colorspaces of both
(``Linear``, ``Raw`` and ``Non-Color`` in *blender*, ``linear`` and ``raw`` in
*nuke-default*) and *blender*'s ``V-Log - V-Gamut``. The other colorspaces of
these configurations, and the displays, views and looks of *blender*, have no
equivalent in *natron*; *blender*'s ``Linear ACES``, for example, uses another
matrix than *natron*'s ``ACES2065-1``.

No ACES configuration is bundled. To work in ACES, use a configuration built
into OpenColorIO, or download one, as a custom configuration (see below).

.. _ocio-blender-config:

The *blender* configuration
---------------------------

Natron 2.5 and earlier used the **blender** configuration by default: the
configuration of older Blender versions, with ``Linear`` as the working
space, the Filmic colorspaces and views, and the Filmic and film emulation
looks. Natron no longer bundles it, but it is still available, as the
`OpenColorIO-Configs-blender-Natron-v2.6_r2.zip
<https://github.com/NatronGitHub/OpenColorIO-Configs/releases/download/Natron-v2.6_r2/OpenColorIO-Configs-blender-Natron-v2.6_r2.zip>`_
download. Projects made with it name its colorspaces (``Filmic Log
Encoding``...) and looks, most of which the bundled configurations don't have
(see the aliases above): install it to render them as before.

To install it, unzip the download, then select **Custom config** as the
OpenColorIO configuration in the preferences (see below), and the
``config.ocio`` file of the unzipped ``blender`` folder as the custom
configuration file; or set the ``OCIO`` environment variable to that file.
On Linux and Windows, unzipping it into the ``Resources/OpenColorIO-Configs``
folder of the Natron installation (``share/OpenColorIO-Configs`` in a Linux
distribution's package), if you can write to it, also adds it to the menu
of configurations (not on macOS, where that folder is inside the signed
application).

Select it as the global configuration only for projects that use it
throughout. The *natron* and *blender* configurations share only two main
colorspace names, ``ACES2065-1`` and ``V-Log - V-Gamut``. A colorspace that is
a role of *natron*, such as its working space, is saved under the role's name
(``scene_linear``) and takes the colorspace of that role in *blender*, which is
not always the same: ``color_picking`` is ``sRGB Curve`` in *natron* and
``Raw`` in *blender*. *blender* has no ``default`` role, so a colorspace saved
as ``default`` (*natron*'s ``Utility - Raw Data``) is unknown, as are the other
colorspaces saved by projects made with *natron* (see
:ref:`ocio-node-config`). To use only its looks or a few of its colorspaces in
a project made with *natron*, set the **OCIO Config File** of the nodes that
need them instead.

The *natron* configuration keeps only the files that its colorspaces use:
it no longer has the film response curves of Natron 2.5 (``luts/film_response/``)
or ``luts/rec709_to_linear.spi1d``. The *blender* configuration has the same
film response curves under the same path, so a project made with *blender*
whose node (for example an OCIOFileTransform) names
``[OCIO]/luts/film_response/<file>`` gets them back when *blender* is
installed (see above). A project made with Natron 2.5's *natron*
configuration whose node names one of these files under ``[OCIO]/luts/`` has
two repairs:

- point the node at another copy of the file: for ``rec709_to_linear.spi1d``,
  ``[OCIO]/luts/rec2020_to_linear.spi1d``, which is the same curve; for a
  film response curve, unzip the *blender* download and set the node's file to
  the full path of ``blender/luts/film_response/<file>`` in the unzipped folder
  (keep *natron*: switching to *blender* would break the project's colorspace
  names);
- or use the configuration of Natron 2.5.0: download
  `OpenColorIO-Configs-Natron-v2.5.zip <https://github.com/NatronGitHub/OpenColorIO-Configs/archive/refs/tags/Natron-v2.5.zip>`__,
  unzip it, and select its ``natron/config.ocio`` as the **Custom config**
  file in the preferences, or set the ``OCIO`` environment variable to it.

The OpenColorIO nodes and the Read and Write nodes of Natron 2.5 and earlier
saved the role of a colorspace instead of the colorspace, when it was the one
of a role: under *blender*, ``color_picking`` for ``Raw``, ``scene_linear``
for ``Linear``, ``data`` for ``Non-Color``, ``compositing_log`` for ``lgf``,
``color_timing`` for ``lg10``. In *natron* some of these roles name other
colorspaces (``color_picking`` is ``sRGB Curve``, ``compositing_log`` and
``color_timing`` are ``Cineon Log Curve``), so such a project would render
differently, without an error. When a project saved by Natron 2.5 or earlier
under *blender* (its ``[OCIO]`` project path, which these versions set to the
folder of their configuration, is a ``blender`` folder, or it has none) opens
under another configuration, Natron replaces each of these role names that
the configuration in use gives another colorspace by the colorspace that it
named in *blender*. Natron lists the replacements in the Script Editor (the
command-line renderer writes them to its output) and marks the project
modified: save it to keep them. A colorspace that the configuration in use
doesn't have, such as ``lg10`` and ``lgf`` in *natron*, gets a warning, and
its nodes report it as missing: choose another colorspace in these nodes, or
install *blender* (see above), restart Natron and open the project again.

Some names are kept. ``scene_linear`` stays in *natron*, where it names the
colorspace that has ``Linear`` as an alias (see the aliases above), and
``data`` stays in every configuration that has that role, since it always
means non-color data. The names are also kept under *blender*, in projects
saved under another configuration (*natron* or *nuke-default* of Natron 2.5,
or a custom one), in nodes that have their own configuration file, and in
projects saved by this version, including a project of Natron 2.5 opened under
*blender* and saved again. The OCIOLogConvert node saves no colorspace: it
converts through the ``compositing_log`` role of the configuration in use,
the Cineon curve in *natron* instead of *blender*'s ``lgf``, so its result
differs from Natron 2.5's under *natron*. A menu choice made later in a node
may save a role name again, that of the configuration in use.

If your preferences, saved by an earlier version, select *blender* and it is
not installed, Natron says so when it starts (the command-line renderer writes
a one-line version of the message to its output at each start), uses the
default configuration meanwhile, and keeps *blender* in the preferences until
you select another configuration or restore the default preferences: once
*blender* is installed in the folder of configurations, it is used again. To
keep the default configuration instead, check **Do Not Show This Again** in
that message. Nothing is said when the ``OCIO`` environment variable is set,
since it is used instead of the preferences.

When a project is opened, the *Plug-in versions and color spaces* window lists
the nodes whose color space, display or view is not in their configuration (or
whose view is not one of their display), one parameter per line, with the
missing name, and the nodes whose configuration doesn't load (a missing file,
or one that OpenColorIO can't read), one node per line, with their color
spaces: they may not render, or not as they did, until
another name is selected in the parameter, the **OCIO Config File** of the node
is fixed, or the configuration of the project is installed. That window shows
at each opening of such a project, and the Script Editor gets the same text; it
names the missing configuration of the preferences in one sentence, and the
message at startup tells how to install it. The command-line renderer doesn't
list these nodes: it prints only the one-line warning of a configuration of the
preferences that is not installed.

In a project saved as Python, a node whose **OCIO Config File** is not the
default one keeps, when the project is opened, the configuration that it was
created with, and the window checks its names against that configuration. After
opening such a project, set the **OCIO Config File** of these nodes again, or
save it as a ``.ntp`` project and open that one.

Changing the configuration
--------------------------

Open **Edit > Preferences** and go to the **Color Management** page:

**OpenColorIO configuration**
    Choose one of the bundled configurations, or **Custom config** to use your
    own file.

**Custom OpenColorIO configuration file**
    The configuration to use when **Custom config** is selected: a
    ``config.ocio`` file, or the URI of a configuration built into
    OpenColorIO, such as ``ocio://default`` (OpenColorIO 2.2 and later) or
    ``ocio://studio-config-latest`` (OpenColorIO 2.3 and later). A built-in
    configuration needs no file.

**Warn on OpenColorIO config change**
    Show a reminder, when the preferences are saved, that Natron must be
    restarted after a change.

**Warn on startup if OpenColorIO config is not the default**
    At startup, offer to go back to the default *natron* configuration when
    another bundled configuration is selected, or when **Custom config** is
    selected but its file is not set or does not exist (a built-in
    ``ocio://`` configuration is accepted). A configuration that is selected
    but not installed is reported whether this is checked or not (see
    above).

.. important::

   **Click Save in the Preferences, then restart Natron after changing the
   configuration.** Closing the Preferences without Save discards the
   change. The global configuration is read when Natron starts: until the
   restart, the nodes keep the configuration they were created with. After
   the restart, the nodes of a project that is opened use the new global
   configuration, except those whose **OCIO Config File** names another file.

The ``OCIO`` environment variable
---------------------------------

If the ``OCIO`` environment variable is set when Natron starts, it overrides
both preferences: Natron uses the file it points to, or the built-in
configuration it names (for example ``OCIO=ocio://default``). This is the usual way
for a studio to give every application (Natron, NatronRenderer, Blender, Nuke,
and so on) the same configuration. For example, on Linux or macOS:

.. code-block:: bash

   export OCIO=/path/to/studio-config/config.ocio
   natron

If neither the variable nor the custom file is set, Natron sets ``OCIO`` to
the bundled configuration chosen in the preferences, so that the plug-ins
use it. See :doc:`../_environment` for the other environment variables.

Natron also adds an ``OCIO`` entry to the **Project Paths** of the project
settings, pointing to the folder that contains the configuration, so that file
paths in the project can refer to the configuration's files as ``[OCIO]/...``
(for example a LUT in ``[OCIO]/luts/``). A built-in configuration has no
folder: the ``OCIO`` entry of the project then keeps its value.

.. _ocio-node-config:

The configuration of a node
---------------------------

Each Read and Write node, and every OCIO node but OCIOFileTransform and
OCIOCDLTransform, has an **OCIO Config File** parameter, which shows the
configuration that the node uses. It defaults to the global configuration.
Setting it to another ``config.ocio`` file loads that configuration for this
node only: its colorspace menus (and the display, view and look menus of the
OCIO nodes that have them) are rebuilt from it, and the other nodes keep their
configuration. The node then saves the path of that file in the project. To
keep the project portable, keep the file with the project and write its path
as ``[Project]/...`` (for example ``[Project]/blender/config.ocio``), since the
project path variables are expanded in this parameter; otherwise the file must
be at the same path on every machine. Don't write it as ``[OCIO]/...``: that
variable follows the global configuration.

OCIOFileTransform and OCIOCDLTransform have no such parameter: their
**Working Space** menu always lists the colorspaces of the global
configuration.

When the configuration of a node changes, its colorspaces that the new
configuration doesn't have are reset to the new configuration's ``default``
role or, if it has none, to its first colorspace (``Linear`` in *blender*),
and in an OCIODisplay node, a display or view that it doesn't have is
replaced by its default display or view: check the node's parameters after
the change.

A node saves a colorspace that is a role of its configuration under the
role's name (``scene_linear``, ``compositing_log``...): after a change, that
name takes the colorspace of the role in the new configuration if it has that
role, and is reset as above otherwise.

Changing the global configuration is different: no colorspace is reset. The
nodes of a project made with another configuration, including the **Working
Space** of OCIOFileTransform and OCIOCDLTransform, keep the colorspace names
that the project saved, and a name that the new configuration doesn't have is
unknown: the node shows it as text instead of the menu, and fails to render
until you choose one of the new configuration's colorspaces. Change the global
configuration only for projects made entirely with the new configuration.


Reading files: File Colorspace and Output Colorspace
####################################################

Each Read node has two colorspace parameters:

**File Colorspace**
    The colorspace the pixel values are stored in, in the file.

**Output Colorspace**
    The colorspace the Read node converts the image to. It defaults to the
    ``scene_linear`` role of the configuration. Leave it at the working space
    unless you have a reason to do otherwise.

When you choose a file, Natron sets **File Colorspace** automatically:

1. If the name of a colorspace of the configuration comes right before the
   last ``.`` of the file name, after a ``_``, ``-``, ``.`` or space (for
   example ``plate_lg10.dpx`` with a colorspace named ``lg10``), that
   colorspace is used. In a numbered sequence such as
   ``plate_lg10.0001.dpx``, the frame number comes between the colorspace
   name and the extension, so the name is not detected: set **File
   Colorspace** by hand.
2. Otherwise, the colorspace stored in the file's metadata is used, if there
   is one and the configuration has a matching colorspace.
3. Otherwise, it is guessed from the bit depth and the format: floating-point
   files (EXR, HDR, float TIFF...) are taken as linear, 8-bit files (JPEG,
   most PNG and TIFF files) as sRGB, 10- to 16-bit DPX and Cineon files as
   Cineon log, and other 16-bit integer files as Rec.709. Video files read by
   the FFmpeg reader are taken as Rec.709.

Once you set **File Colorspace** yourself, Natron keeps your choice when the
file name changes. Always check this parameter for camera footage: a log file
read as linear (or the opposite) looks washed out or far too contrasted, and
every color correction done afterwards is wrong.

The Read node also has a **File Premult** parameter. Colorspace conversions
must be applied to unpremultiplied color values, so the reader divides the
color by the alpha before the conversion and multiplies it back afterwards
when the file is premultiplied. Natron sets this parameter from the file, but
you can fix it if the file's metadata is wrong. See
:doc:`compositing-channels` for premultiplication.

Camera raw files (read by ReadOIIO through LibRaw) are first developed to
the colorspace chosen in the raw **Output Colorspace** option (sRGB by
default), and **File Colorspace** must then match that choice. See the :ref:`Read node reference <fr.inria.built-in.Read>`
and :ref:`ReadOIIO <fr.inria.openfx.ReadOIIO>` for all the parameters.


Writing files: Input Colorspace and File Colorspace
###################################################

The Write node does the opposite conversion:

**Input Colorspace**
    The colorspace of the images coming from the node tree. It defaults to the
    working space.

**File Colorspace**
    The colorspace to store in the file. As for the Read node, Natron first
    looks for a colorspace name right before the last ``.`` of the file name
    (which usually rules out numbered sequences). Otherwise it is
    set from the file format and bit depth: linear for floating-point formats
    such as EXR, Cineon log for 10-, 12- and 16-bit DPX and Cineon files,
    Rec.709 for other 10-, 12- and 16-bit integer formats, and sRGB for 8-bit
    formats.

Check **File Colorspace** before rendering, in particular when the file is
going to someone else: an EXR for another compositor should stay linear, a
DPX for a grading suite is usually expected in log, and a PNG or an H.264 video
for the web in sRGB or Rec.709. The **Input Premult** parameter tells the
writer whether its input is premultiplied, so that it can unpremultiply before
a non-linear conversion. See the
:ref:`Write node reference <fr.inria.built-in.Write>` and
:ref:`WriteOIIO <fr.inria.openfx.WriteOIIO>`.


Viewing images
##############

The Viewer displays the linear image through a simple **viewer process**,
chosen in the menu of the Viewer's top toolbar (next to the gain and gamma
controls):

- **Linear(None)**: no conversion. The linear values are sent to the screen
  as they are, which looks too dark and too contrasted.
- **sRGB** (the default): the sRGB curve, correct for most computer monitors.
- **Rec.709** and **BT1886**: for HD video monitors.

These are fixed curves built into Natron. They do **not** use the OpenColorIO
configuration, and they only change what you see: the images computed by the
nodes and written to files are not affected. The Viewer's **gain** and
**gamma** controls are display-only too: the gain is applied before this
conversion, and the gamma after it.

To see the image through a view transform of the configuration (a film
emulation, *Filmic*, an ACES output transform, a P3 display...), insert an
:ref:`OCIODisplay <fr.inria.openfx.OCIODisplay>` node between the last node
of your tree and the Viewer, choose its **Display Device** and **View
Transform**, and set the Viewer's process to **Linear(None)** so that the
image is not converted twice. Remember that this node is for viewing only:
connect the Write node above it, not below it, unless you really want the view
transform baked into the output.

Color pickers in the Viewer return linear values by default (**Edit >
Preferences > User Interface > Linear color pickers**), so the values you pick can be
typed directly into color parameters. See :doc:`getstarted-environment-color`.


The OCIO nodes
##############

The OCIO nodes are in the **Color > OCIO** menu of the
:doc:`toolbar <getstarted-environment-toolbar>`. Each of them uses the
configuration of its **OCIO Config File** parameter, which defaults to the
global configuration (see :ref:`ocio-node-config`), except OCIOFileTransform
and OCIOCDLTransform, which always use the global configuration.

:ref:`OCIOColorSpace <fr.inria.openfx.OCIOColorSpace>`
    Converts from one colorspace of the configuration to another. Use it in the
    middle of a tree, for example to do a key or a grain match in log and then
    go back to linear, or to convert an element whose colorspace was not set
    correctly in the Read node. Check **(Un)premult** if its input is
    premultiplied and one of the colorspaces is not linear.

:ref:`OCIODisplay <fr.inria.openfx.OCIODisplay>`
    Applies a display and view transform of the configuration (see above).

:ref:`OCIOLookTransform <fr.inria.openfx.OCIOLookTransform>`
    Applies one or several *looks* defined in the configuration, for example a
    show LUT or a per-shot grade that the configuration references.
    Its **Look** menu lists the looks of the node's configuration. The
    bundled configurations have no looks: the Filmic contrast looks and the
    film and camera response looks (Agfa, Kodak, Fujifilm, Eastman, Canon)
    come with the *blender* configuration, in its zip on the
    `OpenColorIO-Configs releases page
    <https://github.com/NatronGitHub/OpenColorIO-Configs/releases>`_. To use
    them in one node, unzip that file and set the node's **OCIO Config File**
    to its ``blender/config.ocio``, then check the node's input and output
    colorspaces: those that *blender* doesn't have are reset to its first
    colorspace, ``Linear`` (see :ref:`ocio-node-config`). Selecting *blender*
    as the global configuration instead (see :ref:`ocio-blender-config`) is
    only for projects that use it throughout.

:ref:`OCIOFileTransform <fr.inria.openfx.OCIOFileTransform>`
    Applies a LUT or color transform file (``.cube``, ``.3dl``, ``.csp``,
    ``.cc``...). Its **Working Space** is the colorspace, of the global
    configuration, in which the file is applied: the image is converted from
    ``scene_linear`` to the working space, the file is applied, and the result
    is converted back. With ``scene_linear``, the default, the file is applied
    to the image as it is, which must then be in the space the LUT expects.

:ref:`OCIOCDLTransform <fr.inria.openfx.OCIOCDLTransform>`
    Applies an ASC CDL grade (slope, offset, power and saturation), typed in or
    read from a ``.cc`` or ``.ccc`` file, and can export it. CDLs are the usual
    way to exchange simple grades with editorial and grading. Like
    OCIOFileTransform, it applies the grade in its **Working Space**, a
    colorspace of the global configuration (``scene_linear`` by default: the
    image as it is).

:ref:`OCIOLogConvert <fr.inria.openfx.OCIOLogConvert>`
    Converts between the ``scene_linear`` and ``compositing_log`` roles of the
    configuration. Both bundled configurations define ``compositing_log``
    (Cineon log), as does *blender*.

The nodes that have an **OCIO Config File** parameter also have an **OCIO
config help...** button that lists the colorspaces, displays or looks of the
node's configuration.

Natron also has color conversion nodes that do not use OpenColorIO, such as
:ref:`RGBToHSL <net.sf.openfx.RGBToHSL>` or
:ref:`RGB709ToLab <net.sf.openfx.RGB709ToLab>`: they change the color model
(HSV, HSL, Lab, YCbCr...), not the transfer curve, and are described in
:doc:`compositing-color`.


Typical setups
##############

sRGB stills and graphics
    JPEG, PNG and 8-bit TIFF files are read as sRGB and converted to linear.
    When the result is written to an 8-bit file in sRGB, the conversion is
    undone, so graphics that are only moved or merged keep their original
    colors.

Log camera footage
    Set **File Colorspace** to the log curve of the camera (for example
    ``ARRI LogC3 (EI800)`` or ``S-Log3 S-Gamut3`` in *natron*, or
    ``AlexaV3LogC`` or ``SLog3`` in *nuke-default*). If the configuration does not have the camera's curve, use a
    configuration that does, or convert with a LUT from the camera vendor in an
    OCIOFileTransform node.

CG renders
    Multi-layer EXR renders from Blender, Houdini or another renderer are
    usually linear already: keep **File Colorspace** linear. If the renderer
    used a different set of primaries (for example ACEScg), use a configuration
    that has that colorspace, so that the renders and the plates are converted
    to the same working space.

ACES
    The simplest is the ACES studio configuration built into OpenColorIO:
    enter ``ocio://studio-config-latest`` as the custom configuration (or set
    ``OCIO`` to it), and restart Natron. Otherwise, download an ACES
    configuration (for example from the
    `OpenColorIO-Config-ACES <https://github.com/AcademySoftwareFoundation/OpenColorIO-Config-ACES>`_
    project), select it as a custom configuration or with the ``OCIO``
    variable, and restart Natron. Each ACES configuration needs a minimum
    OpenColorIO version, given in its file name (``..._ocio-v2.1.ocio``) and
    in its release notes. Natron 2.6 uses OpenColorIO 2.6 on Linux, macOS
    and Windows: use a configuration made for OCIO 2.6 or earlier.
    Read each input with its ACES input
    colorspace (the camera's log colorspace, or the sRGB texture colorspace for
    sRGB images), keep the working space (ACEScg), view through an OCIODisplay
    node with the ACES output transform for your monitor, and write EXR files
    in ACES2065-1 or ACEScg for delivery.

Exchanging files with other applications
    Use the same configuration everywhere: point the ``OCIO`` variable of all
    the applications to the same file. For single files, putting the
    colorspace name right before the extension lets every application pick the
    right colorspace.

See also
########

- :ref:`tutorials-ffmpeg-di`: colorspace and bit depth of digital
  intermediates.
- :ref:`tutorials-ffmpeg-hevc`: color metadata and HDR10 in HEVC files.
