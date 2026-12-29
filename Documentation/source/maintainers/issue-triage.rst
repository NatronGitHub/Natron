.. _maint-issue-triage:

Issue Triage
============

This chapter explains how the open issues of the
`GitHub tracker <https://github.com/NatronGitHub/Natron/issues>`_ are
labelled and ranked, to help maintainers decide what to work on. The current
triage is the ``prio:`` and ``difficulty:`` labels of the open issues (see
:doc:`guidelines`, "Issues"); this chapter is about the method, and the places
in the code to look at for the most serious kinds of report.

How the tracker is labeled
--------------------------

Issues are labeled along several axes, which makes triage tractable:

- **Type** — ``type:bug``, ``type:feature``, ``type:task``,
  ``type:support``, ``type:idea``.
- **Functional area** — ``func:gui``, ``func:engine``, ``func:plugins``,
  ``func:viewer``, ``func:nodegraph``, ``func:roto``, ``func:readers``,
  ``func:writers``, ``func:python``, ``func:buildsystem``, ``func:tracker``,
  ``func:crashreport``.
- **Priority** — ``prio:high``, ``prio:normal``, ``prio:low``.
- **Difficulty** — ``difficulty:easy``, ``difficulty:medium``,
  ``difficulty:hard``.
- **Status** — ``status:confirmed``, ``status:in-progress``,
  ``status:fix-commited``.
- **Questions and decisions** — ``question``: something to find out
  before any code change (why a behaviour happens, how to test it), which
  anyone can answer; ``decision-needed``: a choice that only the maintainer
  makes. An issue carries one of the two at a time.

Every open issue has one ``prio:`` and one ``difficulty:`` label, each value
on about a third of the open issues, and all open issues are triaged again
whenever ``prio:high`` or ``difficulty:easy`` becomes empty. Many old issues
come from a 2018 bulk import from the previous tracker and should be
re-validated against the current release: some may already be fixed.

Prioritization framework
------------------------

Rank work by user impact, using this order:

- **P0 — Stability & data integrity.** Crashes, failures to launch, failures to
  render, hangs, and anything that loses a user's work. These erode trust the
  fastest and should be fixed first.
- **P1 — Sustainability.** Keeping Natron buildable, packaged and current: the
  Qt 6 migration, CI, and binary distribution. Without these the project cannot
  ship fixes at all.
- **P2 — High-demand functional bugs & features.** Confirmed bugs and
  frequently-requested features in core workflows (viewer, roto, tracker,
  color).
- **P3 — Polish & niche features.** Low-priority UX and specialized requests.

Within a tier, weight by engagement (comments + reactions) and by whether a fix
is confirmed/scoped. A simple engagement score of ``comments + 2×reactions``
surfaces what users actually care about.

Many crash reports are *random / hard-to-reproduce crashes* without a stack
trace. Natron 2.6 ships without a crash reporter (the Breakpad one was
removed; sentry-native will replace it), so ask the reporter for a backtrace
(a debugger or the system crash log).

Investigation starting points for P0 reports
--------------------------------------------

These are code-level leads for the most serious kinds of report, correlated
with the source during the writing of this guide. They are where to start, not
confirmed root causes.

**OpenGL "won't open" / startup crashes.**
Such reports often come from AMD GPUs or particular Linux GL stacks, and the
failure is at launch, before a project loads. The render contexts are openfx
HostSupport's, probed once at startup (``GPUContextPool::probe()``): a failed
probe disables OpenGL rendering with a message instead of aborting, and the
viewer's OpenGL is checked separately, in a context of Qt's
(``GuiApplicationManager::initializeQApp()``).

Reproduce with a forced software/GL-fallback path (the README documents
``LIBGL_ALWAYS_SOFTWARE=1`` on Linux), and check the order of the startup
probe and of the viewer's OpenGL check relative to the main window.

**Silent render stall with CPU→0.** The render stalls reported up to
Natron 2.5 are fixed in 2.6 (listed below); this is where to look for a new
one, with the tools of :ref:`maint-debugging`. A render that stops with CPU
near zero is waiting, not busy: the signature of a **deadlock or a lost
wake-up** (check the stuck threads against the lock order of
:ref:`maint-threading`). Three loci are worth checking together:

- the scheduler threads — ``OutputSchedulerThread`` / ``GenericSchedulerThread``
  (the render-thread task queue and its condition variables) and
  ``AbortableRenderInfo``;
- cache-entry locking — ``CacheEntry`` / ``ImageLocker`` (a thread waiting on an
  entry that never becomes ready);
- the "being rendered elsewhere" wait in ``renderRoI``
  (``waitForImageBeingRenderedElsewhere``, see the worked trace in
  :ref:`maint-rendering`), where a thread can block on another thread's tile that
  never completes.

The stalls fixed in 2.6 were of these kinds: a render thread that waited for
its own tiles (with several parallel renders, two such threads waited for each
other forever), a race in the reference count of the images being rendered
that left tiles marked as being rendered forever, a lost wake-up of the
scheduler thread (``OutputSchedulerThread`` waiting on its buffer condition
without re-checking it), and a WriteFFmpeg stall.
Reproduce headless (``NatronRenderer``), under a thread sanitizer or with a
stuck-thread backtrace; the *Render soak* workflow (``render_soak.yml``, see
:doc:`github-builds`) renders for hours and saves the backtraces of all the
threads of a render that stops making progress.

**Teardown / repeated-open crashes.** These are lifecycle bugs (closing a
project, or opening and closing repeatedly). Suspect
destruction-order issues in the ``shared_ptr`` graph (a ``weak_ptr`` that
should be a strong ref during teardown, or vice-versa) and GUI objects
outliving the engine objects they reference through the ``…I`` interfaces. A
debug build with ASan (``-DCMAKE_BUILD_TYPE=Debug -DNATRON_SANITIZE=address``)
is the fastest way in. A crash when a Read or Write node is created (or its
file dialog is dismissed) is a different bug: it is in OpenColorIO's config
loading, while the plug-in is described.

Maintenance recommendation
--------------------------

1. **Keep the triage current.** Label each new issue with its ``prio:`` and
   ``difficulty:``, and re-triage when ``prio:high`` or ``difficulty:easy`` is empty.
2. **Re-validate the 2018 import.** Verify the issues imported in 2018 against
   the current release and close the stale ones.
3. **Close the loop** on ``status:fix-commited`` / ``status:in-progress``:
   verify and close, or unblock stalled work.
4. **Bring back a crash reporter.** Usable crash reports (sentry-native)
   would turn the long tail of "random crash" issues into fixable,
   stack-trace-backed bugs.
