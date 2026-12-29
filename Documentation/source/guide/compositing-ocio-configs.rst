.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _compositing-ocio-configs:

OpenColorIO configurations
==========================

TL;DR
#####

Each project saves its OpenColorIO configuration (**Project Settings > LUT >
OpenColorIO Configuration**) and uses it again when it is opened; the
preferences only give the configuration of new projects, and the ``OCIO``
environment variable, when it is set before Natron starts, overrides both.
Natron bundles *natron* (the default) and *nuke-default*; *blender*, the
default of Natron 2.5, is a separate download. For ACES, use a versioned
configuration built into OpenColorIO, such as
``ocio://studio-config-v5.0.0_aces-v2.1_ocio-v2.6``, never ``ocio://default`` or a
``-latest`` name.

Summary
#######

**What a configuration is.** OpenColorIO, the color management library of
Natron, reads the colorspaces, their roles (such as ``scene_linear``, the
working space), the displays and views of the monitors, and the looks from a
configuration: a ``config.ocio`` file with the look-up tables it uses, or a
configuration built into the library and named by an ``ocio://`` address. The
colorspace names that the nodes save in a project are names of that
configuration, so a project only renders as it was made with the configuration
it was made with.

**Which configuration is used.** A project saves its configuration, so that
it opens with the same one on another computer, or after a change of the
preferences. A new project gets the configuration of the preferences (**Edit
> Preferences > Color Management**). If the ``OCIO`` environment variable is
set when Natron starts, as studios and render farms usually do, it overrides
the configuration of every project of the session. The Read and Write nodes
and most OCIO nodes can also use their own configuration file, and otherwise
follow the configuration of the project. The OpenColorIO nodes read the
configuration once per session (one run of Natron, from its start to its
end): to open a project that has another configuration, restart Natron and
open that project first.

**Which configurations are available.** Natron bundles two configurations:
*natron*, the default, a small scene-linear configuration with the common
display encodings and camera log curves, which also accepts the most common
colorspace names of Natron 2.5 projects; and *nuke-default*, the colorspaces of Nuke's
default configuration. The *blender* configuration, which Natron 2.5 used by
default and which has the Filmic views and the film looks, is a separate
download. ACES needs no download: OpenColorIO 2.6, which the Natron packages
use on Linux, macOS and Windows, has the official ACES configurations built in, under names that
include their version, so that a project that names one keeps the same
colorspaces when OpenColorIO is upgraded.

**What to watch for.** Changing the configuration of a project doesn't
change the colorspace names that its nodes saved: a name that the new
configuration lacks is reported as missing, and its node fails to render
until another colorspace is chosen. Changing the configuration of a single
node resets its colorspaces that the new configuration lacks. A project of
Natron 2.5 has no saved configuration and opens with the configuration of new
projects; if it was made with *blender*, install *blender* and set it as the
configuration of the project.

Introduction
############

This page is about the OpenColorIO configuration: what it holds, how Natron
chooses it, and how to install and select another one. How the images are
converted with it, by the Read and Write nodes, the Viewer and the OCIO
nodes, is the subject of :doc:`compositing-color-management`, which this page
completes.

The first section explains what a configuration contains, and why a project
depends on it. The second describes how Natron chooses the configuration of a
session, from the project, the preferences, the ``OCIO`` environment variable
and the nodes. The third presents the two bundled configurations, and the
fourth explains how to install other ones, *blender* and its looks in
particular. The fifth is about ACES and the configurations built into
OpenColorIO. The sixth explains what happens to the colorspaces that a project
saved when a configuration changes, and the seventh what happens when a
project of Natron 2.5 is opened. The last section lists the environment
variables involved.


What a configuration is
#######################

An `OpenColorIO <https://opencolorio.org>`_ configuration is a text file,
usually named ``config.ocio``, in the YAML format (see OpenColorIO's `Config
syntax <https://opencolorio.readthedocs.io/en/latest/guides/authoring/overview.html>`_),
together with the look-up tables (LUT files) that it reads, usually in a
``luts`` folder next to it. It defines:

- the **colorspaces**, each with a name, a family that groups it in the menus,
  and the transform that converts it to and from the configuration's
  reference space;
- the **roles**, standard names that point to one of these colorspaces, so
  that an application can ask for "the working space" without knowing its
  name: ``scene_linear`` is the working space of compositing,
  ``compositing_log`` a log space, ``color_picking`` the space of the color
  pickers, ``data`` the space of non-color data, and ``default`` the
  colorspace that OpenColorIO uses for a name it doesn't know, if the
  configuration allows it;
- the **displays** (a type of monitor, such as ``sRGB``) and the **views**
  that each display offers (a plain view, a film emulation...);
- the **looks**, named creative transforms such as a show LUT or a film
  stock emulation.

Natron applies none of these transforms itself: the Read and Write nodes and
the OCIO nodes call OpenColorIO with names of the configuration, and save
these names in the project. That is why a project depends on its
configuration: opened with another one, a colorspace name may be missing, or
name another transform, and the same project renders differently.

A configuration can also be built into OpenColorIO. It is then named by an
address that starts with ``ocio://``, such as
``ocio://studio-config-v5.0.0_aces-v2.1_ocio-v2.6``, and needs no file (see
:ref:`ocio-aces-builtin`).

Natron gives the folder of the configuration file to the project as the
``OCIO`` project path (see :ref:`project-paths`), so that a file parameter can refer to a file of the
configuration as ``[OCIO]/...``, for example a LUT in ``[OCIO]/luts/``. A
built-in configuration has no folder: the ``OCIO`` project path then keeps
its value.


How Natron chooses the configuration
####################################

A configuration is chosen at three levels. The project saves the one it was
made with; the preferences give the one of new projects; and the ``OCIO``
environment variable, set before Natron starts, overrides both. Below them,
each Read, Write and OCIO node uses the configuration of the project, unless
its own **OCIO Config File** names another file. A session (one run of
Natron) can use only one configuration for its OpenColorIO nodes, which
limits these rules. The following diagram sums them up, and the next
sections explain them.

.. mermaid::
   :alt: If the OCIO environment variable was set when Natron started, the
         nodes use its configuration. Otherwise an opened project uses the
         configuration it saved, and a new project, or one saved without a
         configuration, uses the configuration of the preferences, provided
         that it is installed and that no OpenColorIO node of the session
         uses another one already; else the nodes keep the configuration
         that Natron already uses. A node whose OCIO Config File names
         another file uses that file instead.
   :caption: How the configuration of a node is chosen.

   flowchart TD
       S{"OCIO set when<br/>Natron started?"}
       S -- yes --> V["the configuration of OCIO"]
       S -- no --> P{"the project saved<br/>a configuration?"}
       P -- yes --> PC["the OpenColorIO Configuration<br/>of the project"]
       P -- "no (a new project,<br/>a Natron 2.5 project)" --> PR["the configuration of new projects,<br/>from the preferences"]
       PC --> I{"installed, and no OpenColorIO node<br/>of the session uses another?"}
       PR --> I
       I -- no --> K["the configuration that<br/>Natron already uses"]
       I -- yes --> C["that configuration"]
       V --> N{"the node's OCIO Config File<br/>names another file?"}
       K --> N
       C --> N
       N -- no --> U["the node uses that configuration"]
       N -- yes --> F["the node uses its own file"]

.. _ocio-project-config:

The configuration of a project
------------------------------

A project saves its OpenColorIO configuration, in its ``.ntp`` file and in
its Python script (``.py``), so that it opens with the same configuration on
another computer, or after a change of the preferences. It is the
**OpenColorIO Configuration** parameter of the **LUT** tab of the **Project
Settings** (its script name is ``ocioConfig``), whose value is one of:

- the name of a configuration bundled with Natron, ``natron`` or
  ``nuke-default``;
- the path of a ``config.ocio`` file, which may start with a project path,
  such as ``[Project]/blender/config.ocio`` for a configuration kept with the
  project;
- the address of a configuration built into OpenColorIO, such as
  ``ocio://studio-config-v5.0.0_aces-v2.1_ocio-v2.6``.

A file in the folder of the project (where the project file is) is saved as
``[Project]/...``, also when it was given by its full path, so that the
project, moved or copied with its folder, finds it again. A file elsewhere is
saved by its path, and must then be at the same place on every computer that
opens the project. A copy of the project saved in another folder by the
Python function ``App.saveProjectCopy()`` saves the full path of the
configuration instead, so that the copy finds it.

When a project is opened, Natron switches to its configuration before its
nodes are made. A project whose configuration is not installed, for example
a configuration that another installation bundles, keeps it and saves it,
but its nodes use the configuration that Natron already uses meanwhile (when
Natron has just started, the one of the preferences): a warning names
the missing configuration, and the project uses it again once it is
installed.

The configuration of new projects
---------------------------------

The preferences give the configuration of new projects only: changing them
changes neither the projects that exist nor the project that is open, unless
it is still new and empty (never saved, with at most a Viewer). Open **Edit
> Preferences** and go to the **Color Management** page:

**OpenColorIO configuration**
    One of the configurations of the folder of configurations of the Natron
    installation (see :ref:`ocio-bundled-configs`); ``ocio://default``,
    ``ocio://studio-config-latest`` or ``ocio://cg-config-latest``, which
    name the newest version of a configuration built into OpenColorIO, the
    ACES CG configuration for the first and the last, the Studio one for the
    second (see :ref:`ocio-aces-builtin`); or **Custom config** to use your own. A new
    project saves the entry as it is: the ``ocio://`` entries may therefore
    name another configuration after an upgrade of OpenColorIO, and to keep
    one, select **Custom config** and give the versioned name of a built-in
    configuration.

**Custom OpenColorIO configuration file**
    The configuration used when **Custom config** is selected: the path of a
    ``config.ocio`` file, or the address of a configuration built into
    OpenColorIO (see :ref:`ocio-aces-builtin`).

**Warn on OpenColorIO config change**
    Show a reminder, when the preferences are saved after a change of the
    configuration, that it is the configuration of new projects only.

**Warn on startup if OpenColorIO config is not the default**
    When Natron starts, offer to go back to the default *natron*
    configuration when another bundled configuration is selected, or when
    **Custom config** is selected but its file is not set or doesn't exist. A
    configuration built into OpenColorIO, chosen in the menu or given as the
    custom file, is kept without asking.

Click **Save** in the Preferences after the change: closing them without
saving discards it. :doc:`../_prefs` describes every preference.

.. _ocio-environment-variable:

The ``OCIO`` environment variable
---------------------------------

If the ``OCIO`` environment variable is set when Natron starts, its
configuration, a file or a built-in configuration
(``OCIO=ocio://studio-config-v5.0.0_aces-v2.1_ocio-v2.6``), overrides the
configuration of every project of the session, and the one of new projects.
This is the usual way for a studio or a render farm to give every application
(Natron, NatronRenderer, Nuke, Blender...) the same configuration
(`OpenColorIO's documentation of the variable
<https://opencolorio.readthedocs.io/en/latest/guides/using_ocio/using_ocio.html#environment-variables>`_).
For example, on Linux or macOS:

.. code-block:: bash

   export OCIO=/path/to/studio-config/config.ocio
   natron

The **Project Settings** then show the variable, read-only, as **OCIO
Environment Variable**, and the **OpenColorIO Configuration** of the project
can't be edited. The project doesn't save the variable, so that a project
opened and saved again under ``OCIO`` is the same file, without a path of
this computer: it keeps the configuration that it was opened with, and a new
project is saved without a configuration. There is one exception: a new
project, or one saved without a configuration, under a variable that names a
file in the folder of the project saves it as ``[Project]/...``, and the
project then uses that file when it is opened without the variable.

Two warnings follow from this rule. Like every warning of this page about a
configuration that a project doesn't get, they appear only if the project
has OpenColorIO nodes with a colorspace, a display, a view or a look that was
set, not left at its default. A project that was saved with a configuration
and is opened under an ``OCIO`` that names another one gets a warning that
its nodes use the variable's configuration. A project that was saved without
a configuration because of the variable, and is opened later without it,
gets the configuration of new projects, and a warning says that it was saved
without its configuration. Set its **OpenColorIO Configuration** to the one
the variable gave, and save it, so that it keeps it from then on.

When the variable is not set, Natron sets ``OCIO`` itself to the
configuration of the project, which is how the OpenColorIO plug-ins get it
(see :ref:`ocio-env-vars` for the processes that Natron starts).

.. _ocio-node-config:

The configuration of a node
---------------------------

The Read and Write nodes, and every OCIO node but OCIOFileTransform and
OCIOCDLTransform, have an **OCIO Config File** parameter, which shows the
configuration that the node uses. It defaults to the configuration of the
project, and a node left at this default follows it. Setting it to another
``config.ocio`` file loads that configuration for this node only: its
colorspace menus, and the display, view and look menus of the OCIO nodes
that have them, are rebuilt from it, and the other nodes keep the
configuration of the project. The node then saves the path of the file in
the project. To keep the project portable, keep the file with the project
and write its path as ``[Project]/...`` (for example
``[Project]/blender/config.ocio``): the project paths are expanded in this
parameter. Don't write it as ``[OCIO]/...``, since that project path follows
the configuration of the project, which the ``OCIO`` variable may override.

OCIOFileTransform and OCIOCDLTransform have no such parameter: their
**Working Space** menu always lists the colorspaces of the configuration of
the project.

A new Read node converts its file to the ``scene_linear`` role, and a new
Write node converts from it; the File Colorspace of both is guessed from the
file (see :doc:`compositing-color-management`). A new OCIOColorSpace,
OCIODisplay or OCIOLookTransform node starts with its colorspaces set to the
``scene_linear`` role, or, in a configuration that lacks it, to its
``default`` role, else to its first colorspace. The **Working Space** of
OCIOFileTransform and OCIOCDLTransform defaults to ``scene_linear``, in which
the transform is applied to the image as it is, and OCIOLogConvert converts
between the ``scene_linear`` and ``compositing_log`` roles.

One configuration per session
-----------------------------

The OpenColorIO plug-ins read the configuration once per session, when the
first OpenColorIO node (a Read, a Write or an OCIO node) is made, and keep it
until Natron quits. After that, a project opened with another configuration
keeps its configuration, and saves it, but its nodes use the one of the
session, and a warning says so. To use the configuration of that project,
restart Natron and open that project first, or render it with NatronRenderer
started without ``OCIO``, which uses the configuration of the first project
it opens. The same holds after a change of the **OpenColorIO Configuration**
of a project, after a change of the preferences once OpenColorIO nodes have
been made, and for a startup script that makes an OpenColorIO node before a
project is opened.

The configuration therefore belongs to the session, not to each window: when
two projects are open, the project opened or created last gives its
configuration to the session as long as no OpenColorIO node was made, and the
other project then makes its nodes with that configuration. Open a project
with another configuration in a new session instead.


.. _ocio-bundled-configs:

The bundled configurations
##########################

The rules above decide which configuration a project uses; this section and
the next ones are about the configurations themselves. Natron bundles two
configurations from the
`NatronGitHub/OpenColorIO-Configs <https://github.com/NatronGitHub/OpenColorIO-Configs>`_
repository, in the ``Resources/OpenColorIO-Configs`` folder of the Natron
installation (on Linux, the first that exists of ``Resources/OpenColorIO-Configs``
and ``share/OpenColorIO-Configs`` next to the ``bin`` folder of Natron, and
``/usr/share/OpenColorIO-Configs``). This is the folder of configurations:
each of its subfolders is an entry of the **OpenColorIO configuration** menu
of the preferences, which Natron builds when it starts.

**natron**, the default
    A small configuration whose working space (``scene_linear``) is
    ``Linear sRGB / REC.709 D65``. It has the sRGB, Rec.709, Rec.1886,
    Gamma 2.2 and Gamma 2.4 encodings, Display P3, AdobeRGB, the Cineon and
    Josh Pines log curves, the common camera log encodings (ARRI LogC3 and
    LogC4, Sony S-Log3, Panasonic V-Log, RED Log3G10, Canon Log 2 and 3,
    Blackmagic Film Generation 5), each as a curve alone or with the camera's
    gamut (Canon Log 2 and 3 only with the camera's gamut), ACES2065-1, and raw data. Its displays are ``sRGB``,
    ``Rec.1886 Rec.709`` and ``Display P3``, each with a ``Standard`` and a
    ``Raw`` view, and it has no looks. It also keeps the colorspaces of Natron
    2.5's *natron* configuration and its ``sRGB / REC.709 Reference`` and
    ``DCI-P3 Reference`` displays, with their views, so that projects made with
    it still find their names. It needs OpenColorIO 2.0 or later.

**nuke-default**
    The colorspaces of Nuke's default configuration: ``linear``, ``sRGB``,
    ``rec709``, ``Cineon``, gamma curves, and many camera log curves
    (``AlexaV3LogC``, ``SLog3``, ``REDLog``, ``CLog``...), and no looks. Use it
    to exchange projects and files with a facility that uses Nuke's defaults.

Both are distributed under the BSD 3-Clause license, like OpenColorIO itself;
their license is in the **Third-Party components** tab of Natron's **About**
window, as *OpenColorIO-Configs*. *natron* started as a configuration that
Troy Sobotka donated to Natron, and *nuke-default* comes from Sony Pictures
Imageworks' original OpenColorIO configurations; the `repository's README
<https://github.com/NatronGitHub/OpenColorIO-Configs/blob/Natron-v2.6_r2/README>`_
gives their sources.

So that projects of Natron 2.5 render with *natron*, the old names that have
the same transform as one of its colorspaces are aliases of it there:
``sRGB``, ``nuke_rec709``, ``Cineon``, ``V-Log``, ``AlexaV3LogC`` and
``SLog3`` of *blender*, and ``sRGB``, ``sRGBf``, ``rec709``, ``Cineon``,
``Gamma2.2``, ``Gamma2.4``, ``BT1886``, ``AlexaV3LogC``, ``SLog3`` and
``Log3G10`` of *nuke-default*. They match within 1.2e-4 (relative above 1), in
both directions, for encoded values from 0 to 1, as in every integer file, and
for the linear values that these encode. Outside that range they differ: the
sRGB, Rec.709 and Cineon curves of *natron* clip encoded values to 0 to 1,
where the old ones continue down to -0.125 and up to 1.125 (4.875 for
``sRGBf`` and for *blender*'s ``sRGB``); its Gamma 2.2 and 2.4 pass negative
values through, where *nuke-default*'s give 0; and its camera log curves
continue beyond -0.125 to 1.125, where the old look-up tables clamp. *natron*
also has, under the same names and with the same transforms, the linear and
raw colorspaces of both (``Linear``, ``Raw`` and ``Non-Color`` in *blender*,
``linear`` and ``raw`` in *nuke-default*), the ``ACES2065-1`` of both, and
*blender*'s ``V-Log - V-Gamut``.
The other colorspaces of these configurations, and the displays, views and
looks of *blender*, have no equivalent in *natron*; *blender*'s ``Linear
ACES``, for example, uses another matrix than *natron*'s ``ACES2065-1``.


Installing other configurations
###############################

Any configuration can be used in place of the bundled ones, as the
configuration of a project, of new projects, or of a single node. Its
``config.ocio`` file and its LUT files only need to stay together, as they
are in the configuration's folder.

.. _ocio-blender-config:

The *blender* configuration and its looks
-----------------------------------------

Natron 2.5 and earlier used the **blender** configuration by default. It is
based on the configuration of Blender 2.79 (the
``release/datafiles/colormanagement`` folder of `its source tree
<https://github.com/blender/blender/tree/v2.79b/release/datafiles/colormanagement>`_),
with ``Linear`` as the working space, the Filmic colorspaces and views, and
the looks: the Filmic contrast looks and the film and camera response looks
(Agfa, Kodak, Fujifilm, Eastman, Canon). Natron added to it the camera log
colorspaces (``AlexaV3LogC``, ``SLog3``, ``V-Log``...), the ``lgf`` film
log, ``ACES2065-1``, and the ``compositing_log`` and
``color_timing`` roles, which Blender's own folder doesn't have: projects of
Natron 2.5 need this version. Natron no longer bundles it, but it is published
as the `OpenColorIO-Configs-blender-Natron-v2.6_r2.zip
<https://github.com/NatronGitHub/OpenColorIO-Configs/releases/download/Natron-v2.6_r2/OpenColorIO-Configs-blender-Natron-v2.6_r2.zip>`_
asset of the `OpenColorIO-Configs releases
<https://github.com/NatronGitHub/OpenColorIO-Configs/releases>`_; the README
in the zip gives its origin and its licenses. Blender 2.79's manual describes
its `color management
<https://docs.blender.org/manual/en/2.79/render/post_process/color_management.html>`_;
the configuration of current Blender versions is a different one, with other
names.

To install it, unzip the download, then:

- to use it in a project, set the **OpenColorIO Configuration** of the
  project to the ``config.ocio`` file of the unzipped ``blender`` folder,
  save the project, then restart Natron and open the project again (see
  :ref:`ocio-project-config`); keeping the folder in the folder of the
  project makes the project portable;
- to make it the configuration of new projects, select **Custom config** in
  the preferences, and that file as the custom configuration file;
- to use it in every application, set the ``OCIO`` environment variable to
  that file;
- on Linux and Windows, unzipping it into the folder of configurations of the
  Natron installation (see :ref:`ocio-bundled-configs`), if you can write to
  it, also adds *blender* to the menu of the preferences, the next time
  Natron starts. This doesn't work on macOS, where that folder is inside the
  signed application.

Select *blender* as the configuration of a project only for a project that
uses it throughout. The *natron* and *blender* configurations share only two
main colorspace names, ``ACES2065-1`` and ``V-Log - V-Gamut`` (besides the
aliases above), and their roles name different colorspaces: ``color_picking``
is ``sRGB Curve`` in *natron* and ``Raw`` in *blender*, and *blender* has no
``default`` role. A project made with *natron* that switches to *blender*
therefore loses most of its colorspaces (see :ref:`ocio-config-changes`).

To use only the looks of *blender*, or a few of its colorspaces, in a project
made with another configuration, set the **OCIO Config File** of the nodes
that need them instead: for example an OCIOLookTransform whose **OCIO Config
File** is ``[Project]/blender/config.ocio`` lists the looks of *blender* in
its **Look** menu. Check the node's input and output colorspaces afterwards:
those that *blender* doesn't have are reset (see :ref:`ocio-config-changes`).

If the preferences, saved by an earlier version, select *blender* and it is
not installed, Natron says so when it starts (the command-line renderer writes
a one-line version of the message to its output at each start), uses the
default configuration meanwhile, and keeps *blender* in the preferences until
another configuration is selected or the default preferences are restored:
once *blender* is installed in the folder of configurations, it is used again. To keep the default configuration instead,
check **Do Not Show This Again** in that message. Nothing is said when the
``OCIO`` environment variable is set, since it is used instead of the
preferences.

Other configurations
--------------------

Other configurations are installed in the same way: download them, keep each
``config.ocio`` with its LUT files, and give the path of the ``config.ocio``
file to the project, to the preferences, to the ``OCIO`` variable or to a
node. The `README of OpenColorIO-Configs
<https://github.com/NatronGitHub/OpenColorIO-Configs/blob/Natron-v2.6_r2/README>`_
lists some sources, and the configuration of Natron 2.5.0 itself,
`OpenColorIO-Configs-Natron-v2.5.zip
<https://github.com/NatronGitHub/OpenColorIO-Configs/archive/refs/tags/Natron-v2.5.zip>`__,
is still available (see :ref:`ocio-natron25-projects`).


.. _ocio-aces-builtin:

ACES and the built-in configurations
####################################

ACES (the `Academy Color Encoding System
<https://acescentral.com>`_) needs no download. Since version 2.2,
OpenColorIO has the official ACES configurations, from the
`OpenColorIO-Config-ACES <https://github.com/AcademySoftwareFoundation/OpenColorIO-Config-ACES>`_
project, built in, and the Natron packages use OpenColorIO 2.6 on Linux,
macOS and Windows (a build with the system's libraries uses the system's
version). A built-in configuration is named by an ``ocio://`` address wherever
a configuration file is accepted: the **OpenColorIO Configuration** of a
project, the **Custom OpenColorIO configuration file** of the preferences, and
the ``OCIO`` environment variable. OpenColorIO 2.6 has these:

.. list-table::
   :header-rows: 1

   * - Address
     - Configuration
   * - ``ocio://cg-config-v5.0.0_aces-v2.1_ocio-v2.6``
     - ACES 2.1 CG configuration (recommended)
   * - ``ocio://studio-config-v5.0.0_aces-v2.1_ocio-v2.6``
     - ACES 2.1 Studio configuration (recommended)
   * - ``ocio://cg-config-v4.0.0_aces-v2.0_ocio-v2.5``
     - ACES 2.0 CG configuration
   * - ``ocio://studio-config-v4.0.0_aces-v2.0_ocio-v2.5``
     - ACES 2.0 Studio configuration
   * - ``ocio://cg-config-v2.2.0_aces-v1.3_ocio-v2.4``,
       ``ocio://cg-config-v2.1.0_aces-v1.3_ocio-v2.3``,
       ``ocio://cg-config-v1.0.0_aces-v1.3_ocio-v2.1``
     - ACES 1.3 CG configurations
   * - ``ocio://studio-config-v2.2.0_aces-v1.3_ocio-v2.4``,
       ``ocio://studio-config-v2.1.0_aces-v1.3_ocio-v2.3``,
       ``ocio://studio-config-v1.0.0_aces-v1.3_ocio-v2.1``
     - ACES 1.3 Studio configurations

The CG configurations have the colorspaces of computer graphics work; the
Studio configurations add the camera colorspaces, which plates need. In both,
the working space (``scene_linear``) is ACEScg.

**Use the versioned names**, never ``ocio://default``, ``ocio://cg-config-latest``
or ``ocio://studio-config-latest``, although the preferences list these three
for convenience (give a versioned name as the custom configuration instead).
They name the newest configuration
of the OpenColorIO that reads them (in 2.6, ``cg-config-v5.0.0_aces-v2.1_ocio-v2.6``
or its Studio version). A project saves the address as it is written, so
after an upgrade of OpenColorIO it would open with another configuration,
with other colorspaces and other output transforms, and render differently;
OpenColorIO's `2.2 release notes
<https://opencolorio.readthedocs.io/en/latest/releases/ocio_2_2.html>`_ also
warn that ``ocio://default`` may name another configuration in a later
version. A versioned configuration needs at least the OpenColorIO version at
the end of its name (``ocio-v2.6``), and OpenColorIO 2.2, the first with
built-in configurations.

A typical ACES setup reads each input with its ACES input colorspace (the
camera's log colorspace, or the sRGB texture colorspace for sRGB images),
keeps the working space, ACEScg, views through an OCIODisplay node with the
ACES output transform of the monitor, and writes EXR files in ACES2065-1 or
ACEScg for delivery. A downloaded ACES configuration (from the
`OpenColorIO-Config-ACES releases
<https://github.com/AcademySoftwareFoundation/OpenColorIO-Config-ACES/releases>`_)
works too: give the path of its ``.ocio`` file, and use one made for
OpenColorIO 2.6 or earlier, as its file name says (``..._ocio-v2.1.ocio``).


.. _ocio-config-changes:

When the configuration changes: the saved colorspaces
#####################################################

A node saves names: the name of its colorspaces, and in an OCIO node the
name of its display, view and look. A node saves a colorspace that is a role
of its configuration under the role's name (``scene_linear``,
``compositing_log``...), so that it means "the working space" in any
configuration. What happens to these names depends on which configuration
changes.

**The preferences.** They are the configuration of new projects only, so
changing them changes no saved name (see the previous sections).

**The configuration of a project.** No name is changed. The nodes, including
the **Working Space** of OCIOFileTransform and OCIOCDLTransform, keep the
names that the project saved. A role name takes the colorspace of that role
in the new configuration. A name that the new configuration doesn't have is
unknown: the node shows it as text instead of the menu, and fails to render
until one of the new configuration's colorspaces is chosen. Change the
configuration of a project only to one that has the colorspaces it uses, and
restart Natron after the change (see the section on sessions above).

**The configuration of a node.** When the **OCIO Config File** of a node
changes, its colorspaces that the new configuration doesn't have are reset to
the new configuration's ``default`` role or, if it has none, to its first
colorspace (``Linear`` in *blender*). In an OCIODisplay node, a display or a
view that it doesn't have is replaced by its default display or view. A role
name takes the colorspace of the role in the new configuration if it has that
role, and is reset otherwise. Check the node's parameters after the change.

When a project is opened, the *Plug-in versions and color spaces* window lists
the nodes whose color space, display or view is not in their configuration (or
whose view is not a view of their display), one parameter per line, with the
missing name, and the nodes whose configuration doesn't load (a missing file,
or one that OpenColorIO can't read), one node per line, with the names that
they use: they may not render, or not as they did, until another name is selected
in the parameter, the **OCIO Config File** of the node is fixed, or the
configuration of the project is installed. That window shows at each opening
of such a project, and the Script Editor gets the same text; it names the
missing configuration of the preferences in one sentence, and the message at
startup tells how to install it. The command-line renderer doesn't list these
nodes: it prints only the one-line warning of a configuration of the
preferences that is not installed.


.. _ocio-natron25-projects:

Projects of Natron 2.5
######################

A project saved by Natron 2.5 or earlier has no saved configuration. It opens
with the configuration of new projects (or the one of the ``OCIO`` variable),
as in 2.5, and saves that configuration from then on (none while the ``OCIO``
variable overrides it). Since Natron 2.5 used *blender* by default, a
project made with it may name colorspaces, displays, views or looks that the
new default, *natron*, doesn't have: if its OpenColorIO nodes have a
colorspace, a display, a view or a look that was set, a warning says so,
unless the session uses *blender* or the ``OCIO`` variable was set when Natron
started (as it may have been for 2.5). If the names are not found, install
*blender* (see :ref:`ocio-blender-config`), set the **OpenColorIO
Configuration** of the project to its ``config.ocio`` file, save the project,
then restart Natron and open it again.

The aliases of *natron* (see :ref:`ocio-bundled-configs`) let most nodes of
such a project render the same without *blender*. One more difference needs a
repair: Natron 2.5's nodes saved the role of a colorspace instead of the
colorspace, when it was the one of a role. Under *blender*, they saved
``color_picking`` for ``Raw``, ``scene_linear`` for ``Linear``, ``data`` for
``Non-Color``, ``compositing_log`` for ``lgf`` and ``color_timing`` for
``lg10``. In *natron* some of these roles name other colorspaces
(``color_picking`` is ``sRGB Curve``, ``compositing_log`` and
``color_timing`` are ``Cineon Log Curve``), so such a project would render
differently, without an error.

So when a project saved by Natron 2.5 or earlier under *blender* opens under
another configuration, Natron replaces each of these role names that the
configuration in use gives another colorspace by the colorspace that it named
in *blender*. It recognizes such a project by its ``[OCIO]`` project path,
which these versions set to the folder of their configuration: it is a
``blender`` folder, or there is none. Natron lists the replacements in the
Script Editor (the command-line renderer writes them to its output) and marks
the project modified: save it to keep them. A colorspace that the
configuration in use doesn't have, such as ``lg10`` and ``lgf`` in *natron*,
gets a warning, and its nodes report it as missing: choose another
colorspace in these nodes, or install *blender* as above (while the ``OCIO``
variable overrides the configuration, set the variable to the ``config.ocio``
of *blender* instead). That warning then replaces the warning about a project
without a configuration.

Some names are kept as they are. ``scene_linear`` stays in *natron*, where it
names the colorspace that has ``Linear`` as an alias, and ``data`` stays in
every configuration that has that role, since it always means non-color data.
The names are also kept under *blender*, under a built-in configuration (an
``ocio://`` address, whose names Natron can't read), in projects saved under
another configuration (*natron* or *nuke-default* of Natron 2.5, or a custom
one), in nodes that have their own configuration file, and in projects saved
by this version, including a project of Natron 2.5 opened under *blender* and
saved again. The OCIOLogConvert node saves no colorspace: it converts through
the ``compositing_log`` role of the configuration in use, which is the Cineon
curve in *natron* instead of *blender*'s ``lgf``, so its result differs from
Natron 2.5's under *natron*.

The *natron* configuration also has fewer LUT files than Natron 2.5's: it no
longer has the film response curves (``luts/film_response/``) or
``luts/rec709_to_linear.spi1d``. *blender* has the same film response curves
under the same path, so a project made with *blender* whose node (for example
an OCIOFileTransform) reads ``[OCIO]/luts/film_response/<file>`` gets them
back when *blender* is installed. A project made with Natron 2.5's *natron*
configuration whose node reads one of these files under ``[OCIO]/luts/`` has
two repairs:

- point the node at another copy of the file: for ``rec709_to_linear.spi1d``,
  ``[OCIO]/luts/rec2020_to_linear.spi1d``, which is the same curve; for a
  film response curve, unzip the *blender* download and set the node's file to
  the full path of ``blender/luts/film_response/<file>`` in the unzipped folder
  (keep *natron*: switching to *blender* would break the project's colorspace
  names);
- or use the configuration of Natron 2.5.0: download
  `OpenColorIO-Configs-Natron-v2.5.zip <https://github.com/NatronGitHub/OpenColorIO-Configs/archive/refs/tags/Natron-v2.5.zip>`__,
  unzip it, and set the **OpenColorIO Configuration** of the project to its
  ``OpenColorIO-Configs-Natron-v2.5/natron/config.ocio``.


.. _ocio-env-vars:

Environment variables
#####################

The configuration can be given from outside Natron by one environment
variable, and Natron passes it to the processes it starts with two more.
:doc:`../_environment` describes them with the other environment variables of
Natron.

``OCIO``
    The configuration file, or the ``ocio://`` address of a built-in
    configuration. Set when Natron starts, it overrides the configuration of
    the projects and of the preferences (see :ref:`ocio-environment-variable`).
    When it is not set, Natron sets it to the configuration of the project,
    for the OpenColorIO plug-ins and the processes that Natron starts.

``NATRON_OCIO_AT_STARTUP`` and ``NATRON_OCIO_SET_BY_NATRON``
    Set by Natron, never by the user: they record the value of ``OCIO`` when
    the first Natron process started, and the value that Natron gave it, so
    that a process started by Natron knows whether its ``OCIO`` is an
    override.

The processes that Natron starts inherit the ``OCIO`` that Natron set, which
doesn't count as an override there: NatronRenderer started by a Python script
of Natron uses the configuration of the project it opens, unless ``OCIO`` was
set before the first Natron process started (the one that the user, a script
outside Natron or a farm job starts), or the script sets ``OCIO`` to another
value for the process it starts. A render in a separate process (the **Render
in a separate process** preference) uses the configuration of the nodes of
the Natron that starts it, so that it renders what the Viewer shows.


See also
########

- :doc:`compositing-color-management`: the working space, the colorspaces of
  the Read and Write nodes, the Viewer and the OCIO nodes.
- :doc:`compositing-projects-setup`: the Project Settings, where the
  configuration of the project is set.
- `OpenColorIO's documentation <https://opencolorio.readthedocs.io>`_, for
  writing a configuration.
