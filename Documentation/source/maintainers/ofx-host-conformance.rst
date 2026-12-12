.. _ofx-host-conformance:

OpenFX 1.5.1 host conformance
=============================

This chapter records how well Natron, as an OpenFX host, follows what the
OpenFX 1.5.1 specification asks of hosts. It is meant for maintainers who fix
OFX host bugs, review changes to the host glue, or prepare Natron to advertise a
newer OFX API version. Natron advertises OFX API 1.5
(``kOfxPropAPIVersion``).

.. note::

   These pages describe Natron RB-2.6 at commit 01c7767d1 (2026-12-03), with
   HostSupport at commit c7ffe369. They come from an audit of Natron 7dea437a6
   and HostSupport 93c21ed7 (2026-11-19). The rows of the deviations fixed
   after the audit were checked again at 01c7767d1. The Natron line numbers of
   the interacts, GPU and packaging page are those of 01c7767d1; on the other
   pages, those of the rows not checked again are the audit's. On every page,
   the HostSupport line numbers are those of HostSupport 2bddf052, and image
   effects rows 6 and 8.3 and colour management row C4 describe HostSupport
   2bddf052.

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
        - 82
        - 11
        - 1
        - 0
        - 5
        - 0
      * - :ref:`Parameters <ofx-host-conformance-params>`
        - 105
        - 93
        - 9
        - 1
        - 0
        - 0
        - 2
      * - :ref:`Image effects <ofx-host-conformance-imageeffect>`
        - 111
        - 85
        - 18
        - 3
        - 0
        - 4
        - 0
      * - :ref:`Interacts, GPU, colour, packaging <ofx-host-conformance-interact-gpu-packaging>`
        - 72
        - 58
        - 8
        - 0
        - 1
        - 5
        - 0
      * - **Total**
        - 387
        - 318
        - 46
        - 5
        - 1
        - 14
        - 2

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
  ``libs/OpenFX_extensions``, at the commits of the note at the top.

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
- **Line numbers** in the code references are those of the commit at which
  the row was written or last checked (see the note at the top); they are not
  updated when the code moves. When you re-check a row, update its code
  references, and the commit in the note.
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
details.

.. list-table::
   :header-rows: 1
   :widths: 24 76

   * - Rows
     - What remains
   * - Core C17
     - Contexts the host does not support are filtered out, but
       DescribeInContext is called only until one context succeeds, not once
       for each context both sides support (PARTIAL).
   * - Core P2
     - Parameter instances report kOfxTypeParameter instead of
       kOfxTypeParameterInstance (PARTIAL).
   * - Core A1
     - When a project loads, the nodes inside a PyPlug get the values saved
       in the project after CreateInstance, with no InstanceChanged
       (PARTIAL).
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
   * - Image effects 3.6
     - The clip-preference restrictions of the contexts are not enforced
       (PARTIAL).
   * - Image effects 3.8, 3.11, 4.7
     - A PAR mismatch is resampled only by a Reformat that the Node Graph
       proposes or that Python inserts, to the other inputs' PAR rather than
       the smallest of all (project loads and later upstream PAR changes keep
       it), and a frame-rate change is not mapped to
       the output frame range (PARTIAL).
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
   * - Interacts I16
     - An interact whose Draw fails is not ignored afterwards (MISSING).
   * - Interacts I29
     - kOfxParamPropInteractSizeAspect is not applied to custom parameter
       interacts (PARTIAL).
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
- ``paramGetNumKeys`` and ``paramGetKeyTime`` report two fake keys when
  dimension 0 has an expression, so that generators see the animation.
  Parameters S10, problem 4.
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
  contexts, and its default includes optional inputs, for GenArts plug-ins.
  Image effects 5.7.
- A project that already has several instances of a single-instance plug-in
  loads them all, with a warning, and moving nodes into or out of a group
  creates the copy before it deletes the original. Image effects 2.1.
- The plug-in lock of an Unsafe plug-in is released while one of its renders
  (CPU, OpenCL, Metal or CUDA; not OpenGL) waits for an upstream image in
  clipGetImage, so that two renders can't deadlock; its code still never runs
  on two threads at once. Image effects 6.1.
- PenUp and KeyUp are sent to every overlay even after one of them trapped
  the event, so that every overlay sees the release. Interacts I20.
