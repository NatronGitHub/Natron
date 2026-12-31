.. _ofx-host-conformance:

OpenFX 1.5.1 host conformance
=============================

This chapter records how well Natron, as an OpenFX host, follows what the
OpenFX 1.5.1 specification asks of hosts. It is meant for maintainers who fix
OFX host bugs, review changes to the host glue, or prepare Natron to advertise a
newer OFX API version. Natron advertises OFX API 1.5
(``kOfxPropAPIVersion``).

.. note::

   These pages describe Natron RB-2.6 and its HostSupport (the ``libs/OpenFX``
   submodule). They come from an audit of Natron 7dea437a6 and HostSupport
   93c21ed7 (2026-11-19); the rows of the deviations fixed since then were
   checked again with their fixes. Code references name the file and the
   function, method or variable, not line numbers, so that they stay valid when
   the code moves. Every name they give was checked against Natron RB-2.6 at
   70773e0132 (2026-12-20), with HostSupport at b405a80f.
   Packaging K14, image effects 7.1 and 7.6 and parameters S5 were checked
   again with HostSupport fa19ba4a.
   The rows of the maintainer decisions (core L2, image effects 3.6, 3.8, 4.8
   and 6.4, interacts I2, I19 and I29, parameters L5, the GPU re-probe) were
   checked again against the code at 93e031983b (2026-12-22), and the spec
   texts they quote against openfx ``main`` at 51de5a7e, where the quoted
   sentences are unchanged since 1.5.1. The headers on ``main`` no longer
   state the property defaults (for example kOfxParamPropInteractSizeAspect
   1.0, kOfxParamPropInteractMinimumSize 10,10 and
   kOfxImageEffectPluginPropHostFrameThreading 1); Natron keeps the defaults
   of 1.5.1.
   A second audit of every host statement of the 1.5.1 spec, of Natron at
   a1f1f018db (2026-12-25) with HostSupport at 005dec73, found that the rows
   of core G6, M1 and M3, parameters S8, S13, S14, L7, R5, R9 and R11, and
   image effects 1.12, 3.11, 3.15, 4.11, 4.12, 5.7, 5.10, 7.6, 7.8 and 7.9
   were stale or missed a deviation. Those rows now describe the code after
   the fixes that followed that audit, where the deviation was fixed, and the
   code as it was, where only the row was corrected; they were checked
   against that code.

   Verdict counts per area, over the table rows. A row with a mixed verdict is
   counted by its first word. The image-effect page has one row without a
   verdict (GetClipPreferences, whose details are in other rows); the
   interacts page does not count its DrawSuite section (section 3).

   .. list-table::
      :header-rows: 1
      :widths: 34 9 9 9 9 9 9 9

      * - Area
        - Rows
        - OK
        - PARTIAL
        - WRONG
        - MISSING
        - N/A
        - NEXT
      * - :ref:`Core <ofx-host-conformance-core>`
        - 99
        - 84
        - 10
        - 0
        - 0
        - 5
        - 0
      * - :ref:`Parameters <ofx-host-conformance-params>`
        - 105
        - 98
        - 6
        - 0
        - 0
        - 0
        - 1
      * - :ref:`Image effects <ofx-host-conformance-imageeffect>`
        - 111
        - 93
        - 13
        - 2
        - 0
        - 2
        - 0
      * - :ref:`Interacts, GPU, colour, packaging <ofx-host-conformance-interact-gpu-packaging>`
        - 72
        - 66
        - 1
        - 0
        - 0
        - 5
        - 0
      * - **Total**
        - 387
        - 341
        - 30
        - 2
        - 0
        - 12
        - 1

.. toctree::
    :maxdepth: 1

    ofx-host-conformance-core
    ofx-host-conformance-params
    ofx-host-conformance-imageeffect
    ofx-host-conformance-interact-gpu-packaging

Scope
-----

- **Specification:** OpenFX 1.5.1, the
  `OFX_Release_1.5.1 <https://github.com/AcademySoftwareFoundation/openfx/tree/OFX_Release_1.5.1>`__
  tag of AcademySoftwareFoundation/openfx: the headers in ``include/`` and the
  Reference and Guide pages in ``Documentation/sources/``.
- **Code:** Natron RB-2.6, HostSupport (the ``libs/OpenFX`` submodule, from
  NatronGitHub/openfx) and Natron's own extensions in
  ``libs/OpenFX_extensions``, as described in the note at the top.

The pages are split into four areas:

- :ref:`ofx-host-conformance-core`: ``ofxCore.h`` (loading sequence, instance
  actions, general properties), and the property, memory, multithread,
  message, progress, timeline and dialog suites.
- :ref:`ofx-host-conformance-params`: ``ofxParam.h`` and
  ``ofxParametricParam.h``, including undo, persistence and project load.
- :ref:`ofx-host-conformance-imageeffect`: ``ofxImageEffect.h``: contexts,
  descriptor properties, clip preferences, clips and images, actions, render
  thread safety and the image-effect suite.
- :ref:`ofx-host-conformance-interact-gpu-packaging`: ``ofxInteract.h``,
  ``ofxKeySyms.h``, ``ofxDrawSuite.h``, ``ofxGPURender.h``, ``ofxColour.h``,
  and plug-in packaging, binary loading and the plug-in cache.

Method
------

Every statement of the specification that is addressed to the host (MUST,
SHOULD and MAY, and the documented default values) is one row of a table, with
the spec reference, its level, what Natron and HostSupport actually do (with
code references), and a verdict: OK, MISSING, WRONG, PARTIAL, N/A or NEXT (seen
but out of scope). Obligations of plug-ins are skipped unless the host has to
check them.

The pages are based on reading the code, ``git grep`` for other callers and
overrides, and ``git log -S`` / ``git log -L`` for the history of a behaviour;
no plug-in is run.

Each problem is verified in **two passes**. The first pass writes the row. The
second pass (the "second check" in the problem lists) tries to prove the first
one wrong: it looks for other code paths, overrides, callers and settings that
could change the behaviour. Only the problems that survive the second pass are
kept, sorted by severity: crash or data loss, wrong results or behaviour
visible to plug-ins, and spec-only deviations (return codes, handle checks,
defaults).

Keeping these pages up to date
------------------------------

- **When a deviation is fixed**, check its rows on the area page again and
  write their new verdict, with what the code does now, and update its entry
  in that page's Problems list (or remove it). Update the counts in both places:
  the table at the top of this page, and the area page's own counts section
  ("Verdict counts", or "Counts" on the parameters page; the core page has
  none).
- **Code references** name a file and a function, method or variable (a
  property table such as ``effectDescriptorStuff``, for instance), never a line
  number, which goes stale as soon as the code moves. When you re-check a row,
  check that the names it gives still exist and still do what the row says.
- **Deliberate deviations** are marked "deliberate, won't fix". If one of them
  is changed after all, update its row like a fixed issue.
- **New spec versions:** when Natron moves to a newer OFX API, add rows
  for the new host statements and re-check the rows whose spec text changed.
- HostSupport fixes go to NatronGitHub/openfx first, followed by a submodule
  update in Natron; a row changes only once the submodule is updated.

Remaining deviations
--------------------

No crash or data loss is left on RB-2.6. The deviations that remain visible to
plug-ins, outside the spec-only ones, are listed here; the area pages give the
details. Where the spec is ambiguous or leaves a choice, Natron's decisions are
in :ref:`ofx-host-conformance-ambiguities`.

.. list-table::
   :header-rows: 1
   :widths: 24 76

   * - Rows
     - What remains
   * - Core C17
     - Contexts the host does not support are filtered out, but
       DescribeInContext is called only until one context succeeds, not once
       for each context both sides support (PARTIAL).
   * - Core A1
     - The script of a PyPlug or a toolset sets its nodes' values after their
       CreateInstance, and when a project loads, the nodes inside a PyPlug
       get the values saved in the project after CreateInstance too
       (PARTIAL). Most plug-ins get no InstanceChanged for these values; the
       decoders of Read nodes and the encoders of Write nodes are told of
       them by an InstanceChanged with kOfxChangeUserEdited.
   * - Core T10
     - The tracker's pattern-matching mode calls the kOfxActionInstanceChanged
       of its TrackerPM plug-in from the tracking threads, while the main thread
       may run it for the values that the previous step set (PARTIAL,
       deliberate).
   * - Core H1, C7
     - The host properties are read-only, but the deliberate
       ``ePluginReadOnlyWarn`` policy still lets plug-ins write them, with a
       warning (PARTIAL, deliberate).
   * - Image effects 2.1
     - A second node of a single-instance plug-in is refused; old projects
       and group moves are deliberate exceptions (PARTIAL).
   * - Image effects 3.8
     - A PAR mismatch is resampled only by a Reformat that the Node Graph
       proposes or that Python inserts, to the other inputs' PAR rather than
       the smallest of all (project loads and later upstream PAR changes keep
       it) (PARTIAL). Host-side resampling, which would cover every case, is
       deferred past 2.6.
   * - Image effects 4.10
     - Fielded clips are rendered as full frames: no field extraction, no render
       of each field (PARTIAL).
   * - Image effects 5.4, 5.21
     - Non-tiled input clips can get less than their RoD, and plug-ins
       without multi-resolution support get no padded inputs (PARTIAL,
       deliberate).
   * - Image effects 5.15, 5.16
     - The nodes upstream of a sequential plug-in render in frame order, but
       the Writer of a render on disk still renders its frames in parallel
       (PARTIAL).
   * - Image effects 6.1
     - The plug-in lock of an Unsafe plug-in is released while a CPU, OpenCL,
       Metal or CUDA render waits in clipGetImage (PARTIAL, deliberate).
   * - Parameters S16, S18
     - Edit blocks opened off the main thread are ignored (PARTIAL); plug-in
       writes in InstanceChanged outside an edit block are not undoable
       (PARTIAL, deliberate).

Spec-only deviations
~~~~~~~~~~~~~~~~~~~~

The other WRONG, PARTIAL or MISSING rows are spec-only deviations: wrong return
codes, handles that are not validated, wrong defaults, properties that are
accepted but ignored. A few of them change what plug-ins see; the area pages
say so in the row.

Deliberate deviations (won't fix)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

These deviations are kept on purpose, for compatibility with existing
plug-ins or projects.

- Read-only properties are writable with a one-time warning
  (``ePluginReadOnlyWarn``), for old third-party plug-ins. Core R2.
- The host ``kOfxPropName`` is a user setting, and is replaced per plug-in by
  the Nuke or Vegas name for some vendors. Core P5.
- Host-level (NULL or descriptor handle) Error, Fatal and Warning messages go
  only to the log, because of Sapphire. Core G5.
- Natron clears persistent messages itself (node deactivation, previews,
  viewer refresh, file reload), because most bundled plug-ins set a
  persistent error and never clear it; this stays until the plug-ins clear
  their own messages. Core G7.
- ``paramGetNumKeys`` and ``paramGetKeyTime`` report two fake keys when a
  parameter has an expression on any dimension and no key, so that generators
  see the animation.
  Parameters S10, problem 4.
- Every mask input is optional for Natron: a non-optional mask that is not
  connected, or whose mask checkbox is off, reads unconnected during a render,
  and the effect renders without the mask. Image effects 4.11.
- Plug-in writes made in kOfxActionInstanceChanged outside an edit block are
  not put on the undo stack: undoing the change that caused them makes the
  plug-in compute them again. Parameters S18, problem 2.
- GetClipPreferences is called with mandatory clips disconnected, so that the
  layer menus can be built. Image effects 3.2.
- The default output premultiplication is "premultiplied" rather than
  "opaque" when no input is premultiplied, so that generators are not opaque.
  Image effects 3.12.
- The default RoI of a non-tiled plug-in or clip is the input RoD, and plug-ins
  without multi-resolution support get their connection refused rather than
  padded inputs. Image effects 5.4, 5.21.
- GetTimeDomain is also called in the Generator (and Reader and Writer)
  contexts, for the frame range to generate, read or write. Image effects 5.7.
- A project that already has several instances of a single-instance plug-in
  loads them all, with a warning, and moving nodes into or out of a group
  creates the copy before it deletes the original. Image effects 2.1.
- The plug-in lock of an Unsafe plug-in is released while one of its renders
  (CPU, OpenCL, Metal or CUDA; not OpenGL) waits for an upstream image in
  clipGetImage, so that two renders can't deadlock; its code still never runs
  on two threads at once. Image effects 6.1.
- PenUp and KeyUp are sent to every overlay even after one of them trapped
  the event, so that every overlay sees the release. Interacts I20.
- SetableFrameRate is 1 and the output frame rate is honoured, but neither the
  output frame range nor the input times are mapped: a plug-in that changes the
  number of frames maps time itself, as the shipped readers, Deinterlace and
  NoOp do. Image effects 3.11 and 4.7.
- A continuous-sample clip keeps the frame rate of its input, or of the
  project, not 0, because the writers take their frame rate from their input.
  Image effects 4.8.
- On project load, each saved parameter gets the default saved in the project,
  not the plug-in's, so that the defaults set from Python or by a PyPlug
  survive a save. Parameters L5 and P13.

.. _ofx-host-conformance-ambiguities:

Spec ambiguities and Natron's decisions
---------------------------------------

Where the spec is ambiguous, leaves the choice to the host, or says "should"
where Natron does otherwise on purpose, this is what Natron does and why. The
spec links point to the upstream ``OFX_Release_1.5.1`` tag, as on the area
pages, which link here from these rows.

- **Core L2, gotoTime.** "Any side effects of the timeline change are also
  triggered and completed before this returns (for example instance changed
  actions and renders if the output of the effect is being viewed)"
  (`ofxTimeLine.h:32-46 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxTimeLine.h#L32-L46>`__). Natron takes the instance changed actions as the side effects that
  the plug-in waits for: gotoTime waits for every instance changed action of
  the time change, outside the instance's action lock, on the main thread and
  on the plug-in's own threads, with one exception, a deviation from that
  sentence: called in an instance changed action, it doesn't wait for the
  calling instance's own (see below). It is
  not reentrant: a gotoTime called while one is in progress returns
  kOfxStatFailed, so it can't deadlock on itself. When it returns, getTime
  gives the new time and every parameter has its value at that time. The
  viewer renders are started, not waited for: the host renders when it needs
  to. A gotoTime called from one of the plug-in's own threads waits at most
  2 seconds for the main thread to start the time change, then returns
  kOfxStatFailed ("the change failed for some host specific reason") without
  moving the timeline: a main thread that doesn't start it is busy, maybe
  waiting for the caller, and waiting longer could hang both. In a render
  action of the instance and in a thread function of the multithread suite,
  which must not wait for the main thread, gotoTime returns kOfxStatFailed at
  once (see the row). A gotoTime called
  in an instance changed action moves the timeline at once, but the calling
  instance's own kOfxChangeTime actions run after that action returns, as for
  every value change made in an action; the values that the rest of the
  action reads without a time are already those at the new time.
- **Image effects 3.6, default components in the General context.** The output
  gets "RGBA if any of the inputs is RGBA - otherwise A if the effect has any
  inputs - otherwise RGBA if there are no inputs" (`ofxClipPreferences.rst:165-170 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L165-L170>`__), which leaves out
  RGB inputs. Natron gives the output the union of the components of the
  inputs, masks aside: RGB inputs give RGB, and Alpha with a colour input gives
  RGBA, so that neither the colour nor the alpha is lost. The NatronGitHub
  HostSupport and Support library (``getDefaultOutputClipComponents``) do the
  same; upstream HostSupport takes the most chromatic components instead
  (RGB with Alpha gives RGB).
- **Image effects 3.11 and 4.7, SetableFrameRate.** A host that sets it to 1
  lets "a plugin ... change the output clip's frame rate in the
  kOfxImageEffectActionGetClipPreferences action" (`ofxImageEffect.h:691-703 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L691-L703>`__), and "If a plugin
  changes the frame rate, it is effectively changing the number of frames in
  the output clip" (`ofxClipPreferences.rst:242-246 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxClipPreferences.rst?plain=1#L242-L246>`__). Natron advertises 1 and honours the output frame
  rate, but maps neither the output frame range nor the input times: a plug-in
  that changes the number of frames maps time itself. The shipped plug-ins rely
  on this: the openfx-io readers set the frame rate of their file (the only way
  Natron learns it), Deinterlace doubles it, and NoOp shows its "Set Frame
  Rate" parameter only when the host says 1. A host-side mapping would apply
  Deinterlace's own mapping a second time.
- **Image effects 4.8, frame rate of continuous-sample clips.** "If this is set
  to true, then the frame rate of a clip is effectively infinite, so to stop
  arithmetic errors the frame rate should then be set to 0" (`ofxImageEffect.h:931-943 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L931-L943>`__). Natron
  keeps the frame rate of the clip's input, or of the project: the writers take
  their frame rate from their input, and 0 would break them. Deliberate.
- **Image effects 6.4, HostFrameThreading = 0.** The header defines 0 as "the
  plugin will perform any per frame SMP threading" (`ofxImageEffect.h:638-647 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L638-L647>`__); the Reference
  says that "the host only ever calls the render function once per frame"
  (`ofxRendering.rst:117-119 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxRendering.rst?plain=1#L117-L119>`__). Natron reads the header: it never splits one frame across
  threads. It may call the render action several times for one frame, one call
  after the other, each with a partial window (the identity split during paint
  strokes, the tiles missing from the cache, separate viewer requests), as a
  plug-in that supports tiles accepts.
- **Image effects 8.3, kOfxImageEffectPropPluginHandle.** "The plugin handle
  passed to the initial 'describe' action. [...] This value will be the same
  for all instances of a plugin" (`ofxImageEffect.h:587-594 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxImageEffect.h#L587-L594>`__). The
  "plugin handle" can be read as the descriptor handle that kOfxActionDescribe
  gets, or as the plug-in's ``OfxPlugin`` structure, which the binary hands to
  the host. Natron, like HostSupport for as long as it has had the property,
  gives the ``OfxPlugin*``: it is the same for all instances of the plug-in, as
  the text asks.
- **Interacts I2, PixelScale on HiDPI screens.** kOfxInteractPropPixelScale is
  "The size of a real screen pixel under the interact's canonical projection"
  (`ofxInteract.h:50-56 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxInteract.h#L50-L56>`__), and the DrawSuite says that "The host should adjust for screen
  density" (`ofxDrawSuite.h:119 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxDrawSuite.h#L119>`__). Natron's screen pixel is the logical pixel: PixelScale is
  1/zoom in Qt logical pixels, so that the overlays have the same size on every
  screen. The device pixel ratio is in the Natron extension
  kOfxInteractPropScreenPixelRatio, which SupportExt's overlays use for their
  line widths.
- **Interacts I19 and I23, focus.** "An interact instance should be issued a
  "gain focus" action before any key or pen actions are issued, and a "lose
  focus" action when it goes" (`ofxInteracts.rst:189-191 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxInteracts.rst?plain=1#L189-L191>`__). The spec doesn't say what the focus
  is. In Natron it is the keyboard focus of the viewer: of the viewer tab or one
  of its widgets. Natron follows this rule strictly:

  - Inside Natron the keyboard focus follows the mouse: hovering a viewer of an
    active Natron window gives it the keyboard focus, unless a text field keeps
    it (from the click that gives the field the focus until its text is
    committed with Return, and while text is typed there). So the OpenFX
    interacts get GainFocus first, then the pen actions of the hover. Natron's
    windows get the keyboard focus only when the system gives it to them.
  - An OpenFX interact gets no key or pen action while its viewer doesn't have
    the focus or its window isn't active: no pen motion of the hover then, and
    no key that Natron passes to a viewer without the focus (a modifier key, or
    a key that no other panel took).
  - A click that gives the viewer the focus sends GainFocus, then one pen
    motion at the click position, then the pen down, so that a plug-in that
    picks its handle on a pen motion finds it.

  Natron's own overlays (Roto, Tracker), which are not OpenFX interacts, get the
  pen motions of the hover also without the focus. An overlay that
  appears while its viewer has the focus (its node created, activated or
  enabled, its settings panel opened) gets GainFocus then if the viewer's
  window (the main window, or the floating window of a detached pane) is the
  active one; otherwise when that window is activated again, and in any case
  before its first key or pen action. The overlays get
  LoseFocus when the focus goes, after the pen up when it goes during a drag
  (never in the middle of the drag), once the dialog is gone when it goes while
  a dialog shows (even if the focus came back before the dialog closed: then
  GainFocus follows), and when their viewer is removed. A dialog that shows
  during a drag takes its release: once the dialog is gone, the overlays get a
  pen up at the last pen position, before that LoseFocus, so that they end the
  drag as on a release; no action reaches them while the dialog shows. A viewer
  removed during a drag sends its pen up too. A drag whose focus
  went keeps its pen actions until its LoseFocus but gets no key action: a held
  mouse button keeps the focus, so only a window deactivation, a dialog or a
  programmatic focus change moves it during a drag, and only the last one can
  bring the dragging viewer a key from elsewhere in Natron's window. Each
  overlay has one interact for all the viewers: the LoseFocus from one viewer
  comes before the GainFocus from the next. The overlays and the parameter
  interacts get the state of the modifier keys in every interact action (draw,
  pen, key and focus), in kOfxInteractPropKeyModifiers, the property proposed
  for OFX 1.6 and defined in the ofxInteract.h of Natron's openfx.
- **Interacts I29, size of a parameter interact.** "If set to anything other
  than 0.0, the custom interface for this parameter will be of a size with this
  aspect ratio (x size/y size)" (`ofxParam.h:209-218 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L209-L218>`__), and "A host should attempt to set a
  parameter's custom interface on a parameter to be this size if possible,
  otherwise it will be of kOfxParamPropInteractSizeAspect aspect but larger than
  kOfxParamPropInteractMinimumSize" (`ofxParam.h:231-240 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L231-L240>`__). Natron gives the interact its
  preferred size when the settings panel has room for it; otherwise the
  interact is narrower, keeps its aspect ratio (its height follows its width),
  and never goes below its minimum size. Near the height where a scroll bar
  appears, the aspect ratio may be off by at most the scroll bar's width, so
  that the layout settles. With an aspect of 0, only the minimum
  and the preferred sizes apply. With the default aspect, 1.0, a wide interact
  that sets no aspect is square when the panel is narrower than its preferred
  width.
- **Parameters L5 and P13, defaults on project load.** "When an host loads a
  set up it should do so in the following manner... 4. sets all those
  parameters to the defaults specified by the plugin" (`ofxParameter.rst:623-633 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/Documentation/sources/Reference/ofxParameter.rst?plain=1#L623-L633>`__). Natron restores
  the default saved in the project for each parameter it saved, so that the
  defaults set from Python or by a PyPlug survive a save. After a plug-in
  update that changes a default, "reset to default" in an old project gives the
  old default. Deliberate.
- **GPU, CPU fallback.** For a plug-in, OpenGL "true" means that "it is capable
  of CPU based rendering in the absence of a GPU", and "needed" that it "has to
  have OpenGL support, without which it cannot work" (`ofxGPURender.h:41-60 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L41-L60>`__);
  CPURenderSupported "false" means that it "does not support CPU rendering"
  (`ofxGPURender.h:153-168 <https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxGPURender.h#L153-L168>`__). In OpenFX 1.5.1, the CUDA, Metal and OpenCL properties take "true"
  or "false" only. Natron never renders on the CPU a plug-in whose
  CPURenderSupported is "false" or whose OpenGL is "needed", and a "needed" for
  CUDA, Metal or OpenCL counts as "true". After a failed GPU render, Natron
  renders the frame again on the CPU only when this rule allows it; otherwise
  the render fails with a persistent message.
