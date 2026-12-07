.. _maint-todo:

TODO and Recommended Fixes
==========================

This chapter collects recommendations that emerged from reviewing the code base
for this guide. It is meant as a living backlog of *technical* work — code
health, correctness and modernization — complementary to the user-facing
backlog analyzed in :ref:`maint-issue-triage`. Items are grouped by theme and
tagged with a rough priority (**P0** highest).

.. contents::
   :local:
   :depth: 1

Toolkit and build modernization
-------------------------------

**Complete Qt 6 support while keeping Qt 5 (P1).**
This is a first-class goal with its own chapter, :ref:`maint-qt6`, which is the
single source of truth for the audited work items and counts. In short: the
removed Qt APIs (``QRegExp``, ``QDesktopWidget``, ``setMargin``) have been
replaced, and Engine, Gui and the Python bindings compile with Qt 6:
CMake's ``NATRON_QT6`` generates the Shiboken6/PySide6
bindings, and
``Global/QtCompat.h`` has the ``QtCompat::MutexLock`` and ``QEnterEvent``
shims. What remains: validate the PySide6 bindings (including the enum/flag
conversions) and the GUI at run time, and build Qt 6 in CI on Windows and macOS
on RB-2.7 (Linux: RB-2.7's Linux job; RB-2.6 has no Qt 6 job). Qt 6 builds use
C++20. Qt 6 work that keeps Qt 5 unchanged goes to RB-2.6;
RB-2.7 is the Qt 6 branch.

**Complete the scheduled CI builds (P1).**
CI runs on GitHub Actions: each pull
request marked ready builds Qt 5 and runs the ``Tests`` suite on Linux, Windows
and macOS, and the weekly runs add the Debug and Release builds and the
packages (see :doc:`github-builds`). What is missing are the other builds that
the CI policy keeps out of pull requests: extra C++ standards (C++23), other
compilers or OS versions, and Qt 6 on Windows and macOS (on RB-2.7).

**Adopt a modern C++ baseline consistently (P3).**
The code compiles as C++17 with Qt 5 and C++20 with Qt 6, and has largely moved from
C++98 to ``std::shared_ptr`` etc. Finish the job opportunistically: prefer
``override``, range-based ``for`` (retiring ``foreach``/``Q_FOREACH``, ~70
uses), ``nullptr``, and ``enum class`` where it does not break the Python
bindings. Do this file-by-file alongside other work, not as a mass reformat
(which would fight the astyle hook and bloat diffs).

Stability and correctness (P0)
------------------------------

These are the code-level counterparts of the P0 kinds of report in
:ref:`maint-issue-triage`.

**Make the cache respect its limits (done).**
Natron 2.5 did not observe the disk cache size limits and crashed when the
disk filled. In 2.6, the disk cache counts its size correctly, and
``MemoryFile`` reserves the disk space of a cache file before writing it.

**Catch render stalls (done).**
The render stalls reported up to Natron 2.5 (rendering silently stopped after
a number of frames) are fixed in 2.6: a WriteFFmpeg stall, render threads that
waited for each other's tiles, a race in the reference count of the images
being rendered, a lost wake-up of the scheduler thread, and a blocking render
with one render thread (``noRenderThreads=-1``) that returned before the render
ended (and could crash NatronRenderer). The *Render soak* workflow
(``render_soak.yml``) renders for hours and saves the thread backtraces of a
render that stops making progress;
:ref:`maint-issue-triage` lists where to look for a new one.

**Fix the remaining Read/Write creation crash (P0).**
The startup crashes reported up to Natron 2.5 no longer happen with the 2.6
builds, or were inside AMD's proprietary OpenGL driver. The crash when a Read
or Write node is created with the 2.5 Linux binaries (``free(): invalid
pointer``, in OpenColorIO's config loading) is still open. Several startup
crashes involved OpenGL context creation: the startup probe
(``GPUContextPool::probe()``) is the place for defensive checks and clearer
diagnostics when a new one is reported.

**Invest in the crash-reporting pipeline (P1).**
A large tail of issues are "random crashes" with no stack trace. A crash
reporter that reliably delivers usable minidumps/symbols (sentry-native,
replacing the removed Breakpad one) converts that tail
into fixable, evidence-backed bugs. High leverage.

Robustness of critical subsystems
---------------------------------

**Guard the serialization format (P1).**
Project loading uses Boost.Serialization (see :ref:`maint-design`).
``Tests/ProjectFileFormat_Test.cpp`` round-trips the text and binary formats, and
the Natron-Tests render suite and ``project_python_roundtrip.yml`` load its old
``.ntp`` projects, but no test checks every ``BOOST_CLASS_VERSION`` of every
``*Serialization`` class. Recommendation: require a ``BOOST_CLASS_VERSION`` bump review for any
``*Serialization`` change. This directly protects users from data loss.

**Replace deprecated/removed Qt string and regex APIs (done).**
``QRegExp`` and the ``QDesktopWidget`` family, the concrete deprecated APIs that
were in use, were replaced with APIs that exist in Qt 5.15 (details
in :ref:`maint-qt6`).

**Reduce the size of the largest translation units (P3).**
Several files are enormous (``Node.cpp``, ``EffectInstance.cpp`` and
``EffectInstanceRenderRoI.cpp``, ``Knob.cpp``, ``RotoContext.cpp``,
``Settings.cpp``, ``OfxParamInstance.cpp`` — each 100–240 KB). They are hard to
navigate and slow to compile. Where a natural seam exists (as the numbered GUI
files already show), split them into cohesive units. Do this incrementally and
only when already working in the file.

Testing and documentation
-------------------------

**Broaden automated test coverage (P2).**
The ``Tests`` suite now also covers parts of the render pipeline, the caches,
the project formats, knob expressions and the OpenFX host (``Tests/*_Test.cpp``).
Keep adding targeted tests as these areas are touched; a headless
``NatronRenderer`` render of a known project compared against a golden image
would be a strong end-to-end regression test.

**Keep this Maintainer Guide current (P2).**
Update it when the architecture changes — especially the Qt 6 status in
:ref:`maint-qt6` and the investigation leads of :ref:`maint-issue-triage`.

**Label and prune the issue tracker (P2).**
Every open issue has a ``prio:`` and a ``difficulty:`` label (see
:ref:`maint-issue-triage`), but many are 2018 imports that may already be fixed.
A pruning pass makes the backlog trustworthy and surfaces genuinely actionable
work.
