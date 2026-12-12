.. _maint-evol-ocio-display:

OCIO display and view in the Viewer
===================================

TL;DR
-----

Natron 2.6 can add the OpenColorIO display, view and look choices to its
Viewer by calling OpenColorIO from the Viewer itself: on the CPU for 8-bit
viewer textures, and as a GLSL shader for floating-point textures. The
Viewer offers these choices only when OCIO is turned on; otherwise it keeps
today's curves and today's sRGB default, so nothing changes for existing
projects, scripts or users. The work is about three to four weeks on RB-2.6,
in an Engine and Python API pull request followed by a Gui one.

Summary
-------

Natron 3.0, the unreleased branch, made the Viewer a group node whose
internal graph ends in a hidden "viewer process" node, and shipped a preset,
ViewerOCIO, that puts two OCIODisplay nodes of openfx-io in that graph. The
idea is elegant but the preset is thin: its display and view menus are
hard-coded from one configuration, the Viewer's gain is applied after the
display transform instead of before it, and the whole design rests on the
3.0 engine, which cannot be ported. What 3.0 contributes is the user-facing
goal, not code.

Natron 2.6 has a Viewer whose colour handling is small and fast. The image
arrives linear; the Viewer multiplies it by the gain, applies one of four
fixed curves (Linear, sRGB, Rec.709, BT1886) and then the gamma. With 8-bit
viewer textures the CPU does this and the result is cached; with 32-bit
float textures the cached texture stays linear and a fragment shader does it
at draw time. Natron does not link OpenColorIO at all: the OCIO nodes are
openfx-io plug-ins, and Natron only chooses the configuration and publishes
it in the ``OCIO`` environment variable. Every 2.6 package already ships
OpenColorIO 2 for those plug-ins.

The recommended design keeps that structure and replaces the fixed curve by
an OpenColorIO processor when the user picks an OCIO display and view: the
same processor runs on the CPU for 8-bit textures, and its GPU shader is
compiled into the existing fragment shader for float textures. The
alternatives, a hidden OCIODisplay node inside the Viewer (the 3.0 way) or a
GPU-only path, are weaker: the first makes every gain change a re-render and
puts display-referred pixels in the image cache, the second leaves 8-bit
textures and software OpenGL without OCIO.

The project's rule is that the Viewer offers the OCIO displays and views
only when OCIO is turned on. When it is off, the Viewer keeps exactly
today's menu, curves and default. The per-viewer choice is saved in the
string field that already holds the Viewer's colorspace, which older Natron
versions read back as sRGB, so projects stay compatible in both directions
without a serialization version bump.

Introduction
------------

The document first describes how Natron 3.0 shows OCIO displays and views,
because that is where the request comes from and because its weaknesses
shape the design. It then describes what 2.6 has today: the Viewer's
pipeline, the OCIO plug-ins, how the configuration is found, and the OCIO
versions of the packages; that section ends with the rule on when the
Viewer offers OCIO. With both pictures in place, the design
section weighs the three ways to bring OCIO into the 2.6 Viewer and then
works through the details of the chosen one: defaults, saving, Python,
performance, Qt and the licence. The next two sections check compatibility
and lay out the plan, and the last one lists the decisions it still needs.

The design depends on 3.0's render engine only through its Viewer group,
and :ref:`maint-evol-render-engine` explains why that engine cannot be
ported as it is; the recommended design therefore needs none of it.

Code references point to fixed commits: `Natron 3.0`_ (``master``, which
holds the 3.0 work), `Natron 2.6`_ (RB-2.6), `openfx-io`_ and `openfx`_.

How Natron 3.0 does it
----------------------

3.0's OCIO support is not a feature of its own but a use of its new Viewer,
so this section first describes that Viewer, then the preset built on it,
where its transform runs, and which OpenColorIO it used.

The viewer as a group
~~~~~~~~~~~~~~~~~~~~~

The 3.0 branch replaced the Viewer node by a group, in the `viewer-group
merge`_ of 2016-09-15 (433 files). The group, ``ViewerNode``
(`ViewerNode.cpp`_), creates internal ``ViewerProcess`` nodes, of the hidden
plug-in ``fr.inria.built-in.ViewerInternal``, in
``ViewerNode::createViewerProcessNode()`` (`createViewerProcessNode`_), and
links their layer, alpha channel and display-channel choices to the group's
own parameters. ``ViewerInstance`` (`ViewerInstance.h 3.0`_) became an
ordinary effect with a ``render()`` action: it applies the channel choice,
the gain and the gamma, and the "Device Colorspace" curve
(``deviceColorspace``, `ViewerNodePrivate.h`_), and writes an 8-bit BGRA or
a float image. Because the Viewer is a group, the user can open it
(shift + double-click) and put any node tree before the viewer process.

ViewerOCIO
~~~~~~~~~~

The `ViewerOCIO commit`_ of 2016-09-30 used that freedom. It added a preset,
`ViewerOCIO.nps`_, a Viewer group whose internal graph is:

.. mermaid::
   :alt: In the 3.0 ViewerOCIO preset, Input1 feeds two OCIODisplay nodes of
         openfx-io, one of them a clone of the other, which feed inputs A and
         B of the internal ViewerProcess node. ViewerProcess applies the
         channels, gain and gamma, with the device colorspace set to
         Linear(None), and its 8-bit or float output goes to the OpenGL
         viewer.
   :caption: The internal graph of the 3.0 ViewerOCIO preset.

   flowchart LR
       I["Input1 (the user's node)"] --> A["OCIODisplay_A<br/>(openfx-io, premult on)"]
       I --> B["OCIODisplay_B<br/>(clone of OCIODisplay_A)"]
       A -->|"A"| P["ViewerProcess (ViewerInternal)<br/>channels, gain, gamma<br/>deviceColorspace = Linear(None)"]
       B -->|"B"| P
       P --> G["8-bit BGRA or float image<br/>→ OpenGL viewer"]

The preset sets the Viewer's own curve to ``Linear(None)``, so that the image
is not converted twice, and adds two user parameters, "Display Device" and
"View Transform", to the Viewer's toolbar. Three things about it matter for a
port.

- **The menus are fixed.** Their entries, ``[None, Rec709, XYZ, sRGB]`` and
  ``[Default, RRT, Film, Raw, Log]``, are written into the preset: they are
  the displays and views of one configuration, not of the configuration the
  user loaded. In the first version they were aliases of the OCIODisplay
  node's menus (``MasterIsAlias``). The later `WIP commit`_ of 2016-12-07
  rewrote the file, and in the version on master the OCIODisplay nodes no
  longer refer to the group's parameters, so, as far as the file shows, the
  menus no longer drive anything. The preset also wires a single
  ``ViewerProcess`` node, while the later ``ViewerNode`` creates two
  (``ViewerProcess1`` and ``ViewerProcess2``), so the file alone does not
  show that the preset still loads as intended.
- **The gain comes after the display transform.** The Viewer's gain and
  gamma are applied by ``ViewerProcess`` (`3.0 gain and gamma`_), which sits
  after the OCIODisplay nodes: the exposure change is applied to
  display-referred values. For a filmic or ACES view this is not an exposure
  change at all, because the view's tone curve has already been applied.
  OCIODisplay has its own scene-linear gain, which the preset leaves at 1.
- **No look.** OCIODisplay has no look parameter (looks are a separate
  plug-in, OCIOLookTransform), so ViewerOCIO has none either.

A small bug in the same WIP code is worth remembering: ``isIdentity()``
compares the gain, stored in f-stops, with 1 instead of 0
(`3.0 isIdentity`_), so a gain of exactly one f-stop is skipped when the
other settings are neutral.

Where the transform runs, and the cache
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In 3.0 all of this is ordinary rendering. The OCIODisplay nodes render on the
CPU (or through OpenFX OpenGL rendering, which OCIODisplay supports), and
``ViewerProcess`` converts on the CPU: the 3.0 tree still has the 2.x fragment
shader in ``Gui/Shaders.cpp``, but nothing in ``Gui`` uses it any more. Every
result, including the OCIODisplay output and the viewer process output, is a
node output, cached by the 3.0 tile cache
(:ref:`maint-evol-render-engine-tile-cache`) like any other image. A gain or
gamma change therefore re-renders the viewer process from the cached
OCIODisplay output, and a display or view change re-renders the OCIODisplay
nodes.

How the configuration is found, and which OCIO
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

3.0 finds the configuration the same way as 2.x: the preferences choose a
bundled or custom configuration, and ``tryLoadOpenColorIOConfig()``
(`3.0 Settings.cpp`_) puts it in the ``OCIO`` environment variable, which the
openfx-io plug-ins read. Natron 3.0 itself never calls OpenColorIO. The
version is whatever openfx-io linked at the time: OpenColorIO 1. The 3.0
build scripts pin OpenColorIO 1.0.9 (buildmaster) and later 1.1.1
(`3.0 opencolorio.sh`_), so the OCIODisplay of the 3.0 days used the OCIO 1
``DisplayTransform`` API.

What 2.6 has today
------------------

3.0 shows the goal; 2.6 sets the constraints. Its Viewer is not a group, its
colour pipeline is small, and Natron does not link OpenColorIO.

The Viewer's colorspace menu and how the Viewer converts
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Each Viewer's toolbar has a gain (in f-stops), a gamma and a "viewer color
process" menu with four entries, ``Linear(None)``, ``sRGB`` (the default),
``Rec.709`` and ``BT1886`` (`ViewerTab.cpp menu`_). The choice reaches
``ViewerInstance::onColorSpaceChanged()``, and
``ViewerInstance::lutFromColorspace()`` (`lutFromColorspace`_) turns it into
one of the ``Color::Lut`` tables of ``Engine/Lut.cpp``
(`LutManager::sRGBLut`_), or none for Linear.

The pixels follow one of two paths, chosen by the "Viewer textures bit depth"
preference (`texturesBitDepth`_):

- **8-bit textures.** ``renderFunctor()`` calls ``scaleToTexture8bits()``
  (`renderFunctor`_), which multiplies by the gain, adds the auto-contrast
  offset, applies the curve as an 8.8 fixed-point lookup, then the gamma
  through a lookup table, and dithers by error diffusion along each row
  (`8-bit conversion`_). The 8-bit tiles go into the viewer cache
  (``FrameEntry``), and their key, ``FrameKey``, hashes the gain, gamma and
  curve (`FrameKey hash`_), so a change of any of them renders the tiles
  again (`refreshAfterDisplayTransformChange`_).
- **32-bit float textures.** ``scaleToTexture32bits()`` copies the linear
  values; the key leaves the gain, gamma and curve out, and the fragment
  shader ``fragRGB`` (`Shaders.cpp`_) applies them at draw time, with the
  same order and a noise dither. ``ViewerGL`` binds it and sets its uniforms
  (`shader uniforms`_). A gain or curve change only redraws.

.. mermaid::
   :alt: In 2.6, the input node renders a linear float image with renderRoI.
         With 8-bit textures, the CPU applies the gain and offset, the fixed
         curve, the gamma and a dither, and the 8-bit tile is cached with a
         key that includes the gain, gamma and curve. With float textures,
         the linear tile is cached without them and the fragment shader
         applies the gain and offset, the curve, the gamma and a dither.
         Both end in the ViewerGL texture on screen.
   :caption: Today's 2.6 viewer pipeline (ViewerInstance.cpp, Shaders.cpp).

   flowchart LR
       In["Input A or B<br/>renderRoI(): linear image"] --> D{"Viewer textures<br/>bit depth"}
       D -->|"8-bit"| C8["CPU: gain·x + offset<br/>→ curve (sRGB, Rec.709, BT1886)<br/>→ gamma → dither"]
       C8 --> K8["8-bit tile, viewer cache<br/>(key: gain, gamma, curve)"]
       D -->|"32-bit float"| KF["linear float tile, viewer cache<br/>(key without them)"]
       KF --> S["fragRGB shader: gain·x + offset<br/>→ curve → gamma → dither"]
       K8 --> T["ViewerGL texture → screen"]
       S --> T

The arithmetic is the same on both paths, except for the constants of the
Rec.709 curve: the shader uses the 1.099 and 0.018 of the formula below, and
the CPU lookup table the more precise 1.0993 and 0.0181 of Rec.2020
(``Engine/Lut.cpp``), a difference far below one 8-bit code value. With
:math:`x` the linear value,
:math:`e` the gain in f-stops, :math:`o` the auto-contrast offset (0 unless
auto-contrast is on, when the gain and offset come from the image's minimum
and maximum), :math:`D` the chosen curve and :math:`\gamma` the gamma, the
displayed value is

.. math::

   y = \Bigl( D\bigl( 2^{e}\,x + o \bigr) \Bigr)^{1/\gamma},
   \qquad
   D_{\mathrm{sRGB}}(c) =
   \begin{cases}
     12.92\,c & c \le 0.0031308,\\
     1.055\,c^{1/2.4} - 0.055 & c > 0.0031308,
   \end{cases}

with :math:`D` the identity for Linear, :math:`D(c) = 1.099\,c^{0.45} -
0.099` above 0.018 (and :math:`4.5\,c` below) for Rec.709, and
:math:`D(c) = c^{1/2.4}` for BT1886. A gamma of 0 or less is a step:
:math:`y = 1` where :math:`2^{e}x + o \ge 1`, 0 elsewhere. The gamma is
therefore applied *after* the curve. The tooltip of the gamma box says the
opposite, "applied after gain and before colorspace correction"
(`gamma tooltip`_), while the user guide says, correctly, that the gamma
comes after; the tooltip is a small bug to fix with this work.

The colour pickers read the last rendered source image, not the texture
(`ViewerGL::getColorAt`_). In their default linear mode they return linear
values; in the other mode they convert with the same fixed curve. A display
transform that changes only the texture therefore leaves the linear pickers
correct.

The OCIO plug-ins in openfx-io
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The OCIO nodes come from openfx-io: OCIOColorSpace, OCIODisplay,
OCIOLookTransform, OCIOFileTransform, OCIOCDLTransform and OCIOLogConvert.
OCIODisplay is the one that matters here. Its processor (`OCIODisplay
getProcessor`_) is OpenColorIO's ``LegacyViewingPipeline``: a scene-linear
gain (``linearCC``, "Exposure adjustment, in scene-linear, prior to the
display transform"), the ``DisplayViewTransform`` from the input colorspace
to the chosen display and view, a gamma after the display transform
(``displayCC``), and a channel swizzle. Its view menu lists the views that
the configuration's viewing rules allow for the input colorspace. It caches
its processor (`OCIOProcessorCache.h`_) and has an OpenGL render path that
compiles OpenColorIO's GLSL 1.2 shader (`GenericOCIOOpenGL.cpp`_). So
openfx-io already contains, in a plug-in, everything the Viewer needs; the
question of the design section is where that logic should live.

Today, the user guide tells users who want a view transform to insert an
OCIODisplay node before the Viewer and set the Viewer to ``Linear(None)``
(`user guide, Viewing images`_).

The OCIO configuration and the ``OCIO`` variable
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The configuration is a preference, not a project setting. The
"Color Management" page of the preferences has "OpenColorIO configuration",
a menu of the configurations bundled in ``Resources/OpenColorIO-Configs``
(default ``blender``) plus "Custom config", and a custom configuration file
or ``ocio://`` URI (`ocioConfig`_). At startup,
``Settings::tryLoadOpenColorIOConfig()`` (`tryLoadOpenColorIOConfig`_)
picks, in order, the ``OCIO`` environment variable, then the custom file,
then the menu's choice, and sets ``OCIO`` for the whole process; the
plug-ins read it. A change takes effect at the next start.

The project's only OCIO setting is derived from that: an ``OCIO`` entry in
the project's **Project Paths**, which ``Project::onOCIOConfigPathChanged()``
(`onOCIOConfigPathChanged`_) keeps equal to the configuration's folder, so
that file paths can be written ``[OCIO]/luts/...``. There is no per-project
configuration.

One consequence matters for the design: a packaged Natron always has a
configuration, the bundled ``blender`` one, unless the user's choice fails to
load. "Is a configuration set?" is therefore not a usable switch for the
Viewer: almost every user has one without ever having asked for OCIO.

Which OCIO each platform builds against
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Natron's own CMake never looks for OpenColorIO; only the configuration files
are installed (`App/CMakeLists.txt`_). The library is in the packages for
openfx-io, whose CMake requires OpenColorIO 2.5 or later
(`openfx-io CMakeLists.txt`_).

.. list-table::
   :header-rows: 1
   :widths: 18 30 52

   * - Platform
     - Source
     - Version
   * - Linux
     - Rocky Linux 9 SDK, `opencolorio.sh`_
     - OpenColorIO 2.6.0, with pystring, minizip-ng and sse2neon built in
   * - macOS
     - MacPorts overlay, `opencolorio Portfile`_ (pinned)
     - OpenColorIO 2.6.0, "VFX Reference Platform CY2027", ahead of
       upstream MacPorts; an ``opencolorio1`` port (1.1.1) is also installed
       by INSTALL_MACOS.md
   * - Windows
     - MSYS2's own package, listed in `natron-build-deps-common`_
     - MSYS2's current OpenColorIO 2, not pinned by Natron; openfx-io's
       CMake refuses anything older than 2.5

So 2.6 is on OpenColorIO 2 everywhere, and the design can rely on its API:
``DisplayViewTransform``, ``LegacyViewingPipeline``, viewing rules,
``getProcessorCacheID``, ``GpuShaderDesc`` with ``GPU_LANGUAGE_GLSL_1_2``,
and the built-in ``ocio://`` configurations that the preferences already
accept.

When the Viewer offers OCIO
~~~~~~~~~~~~~~~~~~~~~~~~~~~

The rule is decided: **the Viewer offers the OCIO displays and views only
when OCIO is turned on. Otherwise the Viewer keeps today's curves (sRGB,
Rec.709, Linear, and BT1886) and today's default.** This is the rule the
design follows.

It matches the one other opt-in in Natron's colour handling, the OpenFX
colour management of parameters. HostSupport implements it as a host
capability that is off by default, in these words
(`supportsParamColourManagement`_):

    Override this and return true if the host implements
    kOfxParamPropColourManagement (next OFX release, after 1.5.1) on RGB and
    RGBA params, i.e. if it converts the kOfxParamColourManagementManaged
    (ACES2065-1) and kOfxParamColourManagementSRGB values for its swatches
    and colour pickers, stores them as such in its projects, and converts the
    values of legacy projects. [...] Default: false: the property is absent,
    a plug-in's set fails (kOfxStatErrUnknown), and the plug-in falls back
    to None ("A host that does not implement it will fail the set").

and the guide's conformance pages record the same state for OFX 1.5 colour
management in a heading: "ofxColour.h (Natron advertises no colour
management)" (:doc:`/maintainers/ofx-host-conformance-interact-gpu-packaging`).
Both say the same thing: colour
management changes nothing until someone deliberately turns it on, and
existing projects keep their meaning.

Since a configuration is almost always loaded (see above), "turned on" has
to be a deliberate switch, not the presence of a configuration. The design
uses a preference on the "Color Management" page, off by default; if
Natron gains a broader OCIO switch, the Viewer reads that one instead.

Design for 2.x
--------------

The goal is now precise: when OCIO is turned on, a Viewer can show its image
through a display, view and optional look of the loaded configuration, with
the gain applied in scene-linear before the transform and the gamma after it,
as OCIODisplay does; when OCIO is off, nothing changes. Three designs can
deliver that.

Option A: the Viewer calls OCIO directly
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Natron links OpenColorIO 2. A small Engine class loads the configuration
named by ``OCIO`` once at startup, lists its displays, the views of each
display allowed for the Viewer's input colorspace, and its looks, and builds
and caches one processor per (display, view, look). The Viewer then uses
that processor where it uses the fixed curve today: on the CPU in
``scaleToTexture8bits()`` (``CPUProcessor::apply`` on each row, before the
existing gamma and dither), and on the GPU by compiling the processor's
GLSL 1.2 function into ``fragRGB`` and binding its lookup textures.

This keeps the 2.6 pipeline intact. The pickers keep reading the linear
source image; A and B inputs and the wipe go through the same transform; the
float path keeps its "gain change only redraws" property; and the cache keys
change in one place. The costs are a new link dependency for Natron (the
library is already in every package) and a GPU path to write, which
openfx-io's ``GenericOCIO::applyGL()`` shows how to do.

Option B: an internal OCIODisplay node
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The Viewer creates hidden OCIODisplay nodes, one per input, the way the Read
and Write nodes already embed hidden reader and writer nodes
(``kCreateNodeArgsPropNoNodeGUI`` and ``kCreateNodeArgsPropOutOfProject``,
`ReadNode.cpp`_), sets its own curve to Linear, and renders its input
through them. Natron would not link OCIO, and the menus, viewing rules and
gain semantics would come from openfx-io as they are.

The price is high, though. The Viewer's render would become a two-stage
render (input, then the hidden node), with its own hash and abort handling.
The display-referred output would be cached in the image cache as a node
output, a second full-size float copy of every viewed frame. The Viewer's
gain would have to be forwarded into the node's gain parameter to be applied
in scene-linear, and then every gain change re-renders the node, on the
float path too. The pickers would read display values unless the Viewer kept
the upstream image as well. And without openfx-io, or with an openfx-io
older or newer than the Viewer expects, the feature breaks in ways the
Viewer cannot see. This is the 3.0 design without the 3.0 engine that made
it natural (:ref:`maint-evol-render-engine`).

Option C: a GPU shader path only
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The shader half of option A alone: the OCIO function is compiled into
``fragRGB``, and the CPU path is left alone. It is the fastest to write and
the fastest to run, but it covers only float textures. 8-bit textures are the
answer for machines without float texture support (the preference is hidden
there), and the 8-bit path is also what the viewer cache stores most
compactly; with option C those users would get a menu that does nothing, or
no menu. Option C is therefore not an alternative to A but its second half.

Comparison and recommendation
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. list-table::
   :header-rows: 1
   :widths: 28 24 24 24

   * -
     - A: Viewer calls OCIO
     - B: internal OCIODisplay
     - C: GPU only
   * - Natron links OCIO
     - yes (already shipped)
     - no
     - yes
   * - Works with 8-bit textures
     - yes (CPU)
     - yes
     - no
   * - Gain change, float textures
     - redraw only
     - re-render the node
     - redraw only
   * - Extra cache memory
     - none (8-bit key grows)
     - a float copy per frame
     - none
   * - Linear pickers
     - unchanged
     - need the upstream image
     - unchanged
   * - Depends on openfx-io
     - no
     - yes
     - no
   * - Effort
     - 3–4 weeks
     - 3–4 weeks, riskier engine work
     - 1–2 weeks, partial

**Option A, with both its CPU and GPU halves, is the recommendation.** The
rest of this section designs it.

.. mermaid::
   :alt: Proposed 2.6 viewer pipeline. The input renders a linear image.
         With 8-bit textures, the CPU applies the gain and offset, then
         either the built-in curve or, when OCIO is on and an OCIO display
         is chosen, the OCIO CPU processor for the look, display and view,
         then the gamma and the dither; the 8-bit tile is cached with a key
         that also includes the OCIO transform. With float textures, the
         linear tile is cached as today, and the shader applies the gain and
         offset, then either the built-in curve or the OCIO GPU function
         with its lookup textures, then the gamma and the dither.
   :caption: The proposed pipeline (option A). Unchanged when OCIO is off.

   flowchart LR
       In["Input A or B<br/>renderRoI(): linear image"] --> D{"Viewer textures<br/>bit depth"}
       D -->|"8-bit"| G8["CPU: gain·x + offset"]
       G8 --> X8{"viewer process"}
       X8 -->|"built-in"| B8["curve (sRGB, Rec.709, BT1886)"]
       X8 -->|"OCIO on, display chosen"| O8["OCIO CPUProcessor<br/>look → display/view"]
       B8 --> Q8["gamma → dither"]
       O8 --> Q8
       Q8 --> K8["8-bit tile, viewer cache<br/>(key: gain, gamma, curve,<br/>OCIO transform ID)"]
       D -->|"32-bit float"| KF["linear float tile, viewer cache<br/>(key unchanged)"]
       KF --> S["fragRGB: gain·x + offset<br/>→ curve or OCIO GPU function<br/>(+ lookup textures) → gamma → dither"]
       K8 --> T["ViewerGL texture → screen"]
       S --> T

The arithmetic keeps the structure of today's formula, with the curve
replaced by the OCIO transform :math:`T_{d,v,\ell}` from the Viewer's input
colorspace through the look :math:`\ell` to display :math:`d` and view
:math:`v`:

.. math::

   y = \Bigl( T_{d,v,\ell}\bigl( 2^{e}\,x + o \bigr) \Bigr)^{1/\gamma}.

This is exactly OCIODisplay's ``LegacyViewingPipeline`` with
``linearCC`` :math:`= 2^{e}` and ``displayCC`` :math:`= 1/\gamma`, so the
exposure is a real scene-linear exposure, and the Viewer and an OCIODisplay
node with the same settings agree. The gain and offset stay outside the OCIO
processor, applied by Natron's code as today, so that a gain change never
rebuilds a processor or a shader, and the gamma stays Natron's lookup table
on the CPU and ``pow`` in the shader. Both paths must clamp negative values
before the gamma in the same way.

Defaults, and the OCIO switch
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The rule fixes the defaults. A new preference on the
"Color Management" page, "Show OpenColorIO displays and views in the
Viewer", is off by default and read at startup, like the configuration
itself. While it is off, the Viewer's menu has exactly today's four entries
with sRGB selected, and no OCIO code runs in the Viewer.

When it is on and a configuration loaded, the viewer-process menu gains an
"OCIO" entry, and two menus appear next to it, "Display" and "View", plus a
"Look" menu with "None" first. The display and view menus are filled from
the configuration, with the views filtered by its viewing rules for the
Viewer's input colorspace (the ``scene_linear`` role), and the active
displays and views of the configuration (and the ``OCIO_ACTIVE_DISPLAYS``
and ``OCIO_ACTIVE_VIEWS`` variables, which OpenColorIO applies itself) come
first. Turning the switch on does not change any Viewer by itself: an
existing or new Viewer stays on sRGB until the user picks OCIO. If the
configuration fails to load, the switch has no effect and the Viewer shows
today's menu, with the error OpenColorIO gave in the log.

Per-viewer settings and the ``.ntp`` file
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The choice is per Viewer, like today's curve, and is saved with the other
Viewer settings in the GUI part of the project, ``ViewerData``
(`ProjectGuiSerialization.h`_). ``ViewerData`` already saves the curve as a
string, ``ColorSpace``, and ``ViewerTab::setColorSpace()`` selects the menu
entry of that name and ignores a name it doesn't know (`setColorSpace`_),
in 2.5 as in 2.6.

The design keeps that field and that version. A built-in choice is saved as
today (``sRGB``, ``Linear(None)``...). An OCIO choice is saved in the same
string as ``ocio:`` followed by the display, view and look, each
percent-encoded so that any name round-trips, for example
``ocio:display=sRGB&view=Filmic&look=``. The consequences are the ones
wanted:

- **Backward compatibility.** Old projects have built-in names and load
  unchanged. ``VIEWER_DATA_SERIALIZATION_VERSION`` and
  ``BOOST_CLASS_VERSION`` don't change, because the archive's layout doesn't.
- **Forward compatibility.** Natron 2.5 and earlier 2.6 releases don't know
  the ``ocio:`` name, so their Viewer stays on sRGB, and the rest of the
  project loads normally. A new ``ViewerData`` version with extra fields
  would instead make those versions fail to read the project's GUI part.
- **A project opened with OCIO off, or with another configuration.** The
  Viewer shows sRGB and logs which display or view it could not find; the
  string is kept, so that saving the project does not lose the choice. The
  Viewer only falls back for display, it never rewrites the project on its
  own.

The texture cache needs one change: the 8-bit ``FrameKey`` must also hash
the OCIO transform, as the configuration's cache ID plus the processor's
cache ID, next to ``_lut``. The viewer cache is persistent on disk, so this
format change bumps ``NATRON_CACHE_VERSION`` (`GlobalDefines.h`_), which
clears the caches once at the first start of the new version.

The Python API
~~~~~~~~~~~~~~

``PyViewer`` (`PyGuiApp.h`_) has no colour API today: it can read the
linear pixels (``getPixel``, ``getImage``) but not the curve, the gain or the
gamma. The proposal adds methods only, so no script breaks:

- ``getColorSpace()`` and ``setColorSpace(name)``: the saved string, built-in
  name or ``ocio:`` form;
- ``getOCIODisplays()``, ``getOCIOViews(display)``, ``getOCIOLooks()``:
  empty lists when OCIO is off;
- ``setOCIODisplayView(display, view, look="")``, which raises an error when
  OCIO is off or a name is unknown;
- ``getGain()``, ``setGain(fstops)``, ``getGamma()``, ``setGamma(gamma)``,
  which the tests need anyway.

They are declared in ``PyGuiApp.h`` and ``Gui/typesystem_natronGui.xml`` and
documented in the PyViewer reference. NatronRenderer has no Viewer, so the
headless API is unchanged.

Performance, the cache and OpenGL
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

On the float path, an OCIO transform costs a few texture lookups per pixel
in the shader; a display, view or look change rebuilds the shader and
uploads its lookup textures, which happens on a user action, not per frame.
Gain and gamma changes only redraw, as today. The shader uses
``GPU_LANGUAGE_GLSL_1_2``, which matches the GLSL of ``fragRGB`` and the
compatibility context of ``ViewerGL``, including macOS's OpenGL 2.1 and
software rendering; the lookup textures go to texture units 1 and up through
the ``glad`` loader that Natron already uses, and the units are released
before the overlays are drawn.

On the 8-bit path, the OCIO processor runs on the render threads, row by
row; ``CPUProcessor`` is thread-safe for ``apply``. A view built on a large
3D lookup table costs more than today's curve, so this path should be
measured at 4K with an ACES configuration; if it is too slow for playback,
float textures are the answer, as they are today for heavy viewing. The
processors are cached per (display, view, look) for the session, so a
frame never builds one.

The non-linear mode of the colour pickers applies the same CPU processor to
the picked value, so that it shows what is on screen; the linear mode is
unchanged.

Qt 5 and Qt 6
~~~~~~~~~~~~~

Nothing here depends on the Qt version. ``QOpenGLShaderProgram`` and the
``ViewerGL`` code are the same on Qt 5 and Qt 6, OpenColorIO is plain C++,
and the toolbar menus are the existing ``ComboBox`` widgets. The work fits
RB-2.6 and merges forward to RB-2.7 unchanged.

The licence
~~~~~~~~~~~

OpenColorIO is under the BSD 3-Clause licence, which is compatible with
Natron's GPL 2 or later; its dependencies (yaml-cpp, pystring, minizip-ng,
expat, Imath) are under permissive licences too, and all of them are already
in the packages for openfx-io, with their licence texts: the bundled-licence
check (``tools/license/bundled-libraries.txt``) maps OpenColorIO, yaml-cpp,
pystring and minizip-ng to ``LICENSE-OpenColorIO.txt``, which holds all
four, and expat and Imath to their own files. Linking them into Natron
itself adds no new licence and no new library to ship. If code is adapted from openfx-io's
``GenericOCIOOpenGL.cpp``, it is GPL 2 like Natron. COMMERCIAL builds are
not affected.

Compatibility
-------------

The change is non-breaking for projects, scripts and users.

- **Projects** render exactly as before: the Viewer is display-only, and no
  node, Write or render changes. Their Viewer settings load as before; a
  project saved with an OCIO view opens in older versions with an sRGB
  Viewer and nothing else lost, and no serialization version changes.
- **Scripts** keep working: the Python API only gains methods.
- **Users** see no change until they turn OCIO on in the preferences, and
  then only new menu entries; the default stays sRGB. The only visible side
  effect of the upgrade is the one-time cache clear from the
  ``NATRON_CACHE_VERSION`` bump.
- **Builds** gain a dependency on OpenColorIO 2.5 or later, which every
  supported platform already provides.

The plan
--------

With the design chosen and its compatibility checked, the work splits into
steps and two pull requests, each with its tests, its risks and its effort.

Steps
~~~~~

1. **Build.** Natron's CMake finds OpenColorIO (2.5 or later, as openfx-io)
   and links it into the Engine. The packaging checks (Linux bundle check,
   macOS bundle fix-ups, the Windows DLL copy) see one more dependent of a
   library they already ship.
2. **Engine.** A small class owns the configuration, the menus' contents and
   the processor cache; ``scaleToTexture8bits()`` applies the processor;
   ``FrameKey`` hashes the transform and ``NATRON_CACHE_VERSION`` goes up;
   the preference is added to the "Color Management" page.
3. **Python API.** The ``PyViewer`` methods above, with their reference
   documentation. Steps 1 to 3 are one Engine and Python API pull request.
4. **Gui.** The viewer-process menu's OCIO entry and the Display, View and
   Look menus; the shader built from ``fragRGB`` plus OpenColorIO's
   function, and its lookup textures; the non-linear picker; the
   ``ocio:`` string in ``getColorSpace()`` and ``setColorSpace()``; and the
   gamma tooltip fixed. This is a second pull request, stacked on the first.
5. **Documentation.** The user guide's "Viewing images" section and the
   maintainer guide's viewer pipeline in ``gui.rst``.

Tests
~~~~~

- An Engine unit test (GoogleTest) with the bundled ``blender``
  configuration: the CPU path's output for a ramp and a few colours matches
  OpenColorIO's own processor with the same gain and gamma, within one 8-bit
  code value; the transform's cache ID changes with the display, view and
  look and not with the gain.
- A ``FrameKey`` test: two OCIO transforms give two keys on the 8-bit path
  and the same key on the float path.
- GUI tests (label ``gui``): with OCIO off, the menu has today's four entries
  and sRGB; with it on, the menus list the configuration's displays and
  views; a project saved with an ``ocio:`` choice loads back to it, and loads
  as sRGB with OCIO off; an old project loads unchanged; the Python methods
  round-trip and raise where they should.
- A CPU and GPU parity test in the GUI suite: the same frame drawn from 8-bit
  and float textures, read back from the framebuffer with dithering off,
  agrees within a tolerance of a few 8-bit code values, never one-to-one, as
  the guide asks of parity tests.

Risks
~~~~~

- **The GPU path** is the largest and least familiar piece: lookup
  textures, texture units and OpenGL state in a widget that also draws
  overlays. openfx-io's implementation reduces the risk; the parity test
  catches divergence.
- **8-bit performance** with heavy views, to be measured before release.
- **Configuration mismatch** between the machine that saved a project and
  the one that opens it; handled by the fallback to sRGB with a log message,
  and by keeping the saved string.
- **Windows** takes MSYS2's rolling OpenColorIO; a minor-version change is
  caught by the weekly runs, as it is for openfx-io today.

Effort and branch
~~~~~~~~~~~~~~~~~

About three to four weeks for one developer: one week for the build, Engine
and cache, one for the shader, a few days each for the menus, the saving and
the Python API, and a week of tests and documentation. The work goes to
RB-2.6: it keeps Qt 5 fully working and merges forward to RB-2.7. Both pull
requests are in the CI tier (build files, Engine and Python API, more than a
few hundred lines).

Decisions for the maintainer
----------------------------

The rule on when the Viewer offers OCIO is decided (see above). These
decisions remain:

1. **The design.** Option A (the Viewer calls OCIO, CPU and GPU), as
   recommended, or option B (a hidden OCIODisplay node).
2. **OpenColorIO as a Natron dependency.** Required for every build, or a
   CMake option (on in the packages) that, when off, builds the Viewer with
   today's curves only.
3. **The switch.** A preference of its own on the "Color Management" page,
   off by default, as proposed, or a broader OCIO switch shared with other
   OCIO features, if one is planned.
4. **Saving.** The ``ocio:`` string in the existing ``ColorSpace`` field, as
   proposed (older versions show sRGB), or new ``ViewerData`` fields with a
   version bump (older versions then fail on the project's GUI part).
5. **The menus.** An "OCIO" entry plus Display, View and Look menus, as
   proposed, or flat "display / view" entries in the existing menu.
6. **Looks and the input colorspace.** Whether the Look menu is included,
   and whether the Viewer's input is always the ``scene_linear`` role or
   gets a per-viewer input colorspace menu.
7. **The cache.** Whether the one-time cache clear from the
   ``NATRON_CACHE_VERSION`` bump is acceptable in a 2.6 point release, or
   the work waits for a release that bumps it anyway.
8. **Timing.** Whether this goes into 2.6.0 or a later 2.6 release.

.. Code references

.. _Natron 2.6: https://github.com/NatronGitHub/Natron/tree/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3
.. _Natron 3.0: https://github.com/NatronGitHub/Natron/tree/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7
.. _openfx-io: https://github.com/NatronGitHub/openfx-io/tree/815d49dfa94a579c41c3bad5b814171f763b1530
.. _openfx: https://github.com/NatronGitHub/openfx/tree/a1501469c5ffbd8f70fd16c499d114014b563d3b

.. _viewer-group merge: https://github.com/NatronGitHub/Natron/commit/ee5bf72451c383baa6ebdd8222832558d8a8fe2e
.. _ViewerOCIO commit: https://github.com/NatronGitHub/Natron/commit/82ee9f9bdbdc705f8d9cbaaf943929ba5117fafd
.. _WIP commit: https://github.com/NatronGitHub/Natron/commit/6d3556d3d0ded1ddf491d2fbc2846417c5a8fd78
.. _ViewerOCIO.nps: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Gui/Resources/PyPlugs/ViewerOCIO.nps
.. _ViewerNode.cpp: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ViewerNode.cpp
.. _createViewerProcessNode: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ViewerNode.cpp#L318
.. _ViewerNodePrivate.h: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ViewerNodePrivate.h#L157
.. _ViewerInstance.h 3.0: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ViewerInstance.h#L95
.. _3.0 gain and gamma: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ViewerInstance.cpp#L1110
.. _3.0 isIdentity: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ViewerInstance.cpp#L452
.. _3.0 Settings.cpp: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/Settings.cpp#L2653
.. _3.0 opencolorio.sh: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/tools/jenkins/include/scripts/pkg/opencolorio.sh#L9

.. _ViewerTab.cpp menu: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/ViewerTab.cpp#L495-L507
.. _gamma tooltip: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/ViewerTab.cpp#L483
.. _lutFromColorspace: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/ViewerInstance.cpp#L103
.. _LutManager::sRGBLut: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Lut.cpp#L895
.. _texturesBitDepth: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Settings.cpp#L1322
.. _renderFunctor: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/ViewerInstance.cpp#L1944
.. _8-bit conversion: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/ViewerInstance.cpp#L2303-L2337
.. _FrameKey hash: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/FrameKey.cpp#L94
.. _refreshAfterDisplayTransformChange: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/ViewerInstance.cpp#L3055
.. _Shaders.cpp: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/Shaders.cpp#L32
.. _shader uniforms: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/ViewerGLPrivate.cpp#L831
.. _ViewerGL::getColorAt: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/ViewerGL.cpp#L4592
.. _user guide, Viewing images: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Documentation/source/guide/compositing-color-management.rst#L235
.. _ocioConfig: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Settings.cpp#L901
.. _tryLoadOpenColorIOConfig: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Settings.cpp#L2455
.. _onOCIOConfigPathChanged: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Project.cpp#L4253
.. _App/CMakeLists.txt: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/App/CMakeLists.txt#L71
.. _opencolorio.sh: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/tools/jenkins/include/scripts/pkg/opencolorio.sh#L7
.. _opencolorio Portfile: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/tools/MacPorts/graphics/opencolorio/Portfile#L10
.. _natron-build-deps-common: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/tools/MINGW-packages/mingw-w64-natron-build-deps-common/PKGBUILD#L40
.. _ProjectGuiSerialization.h: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/ProjectGuiSerialization.h#L173
.. _setColorSpace: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/ViewerTab30.cpp#L152
.. _GlobalDefines.h: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Global/GlobalDefines.h#L100
.. _PyGuiApp.h: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/PyGuiApp.h#L45
.. _ReadNode.cpp: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/ReadNode.cpp#L570

.. _OCIODisplay getProcessor: https://github.com/NatronGitHub/openfx-io/blob/815d49dfa94a579c41c3bad5b814171f763b1530/OCIO/OCIODisplay.cpp#L452
.. _OCIOProcessorCache.h: https://github.com/NatronGitHub/openfx-io/blob/815d49dfa94a579c41c3bad5b814171f763b1530/IOSupport/OCIOProcessorCache.h#L21
.. _GenericOCIOOpenGL.cpp: https://github.com/NatronGitHub/openfx-io/blob/815d49dfa94a579c41c3bad5b814171f763b1530/IOSupport/GenericOCIOOpenGL.cpp#L79
.. _openfx-io CMakeLists.txt: https://github.com/NatronGitHub/openfx-io/blob/815d49dfa94a579c41c3bad5b814171f763b1530/CMakeLists.txt#L154-L162
.. _supportsParamColourManagement: https://github.com/NatronGitHub/openfx/blob/a1501469c5ffbd8f70fd16c499d114014b563d3b/HostSupport/include/ofxhImageEffect.h#L114-L123
