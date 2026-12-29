---
name: natron-maintainer
description: Domain knowledge for working on the Natron compositor's own C++ source code (Engine/Gui, and the OpenFX host in libs/OpenFX/HostSupport). Use when navigating, fixing, or extending the Natron codebase, doing Qt5/Qt6 work, building Natron, building its Sphinx docs, or triaging its GitHub issues.
version: 1.0.0
tags: [skill, natron, compositor, openfx, qt, cpp]
---

# Natron Maintainer

## Overview
Natron is a node-based OpenFX-host video compositor. Its code is a stack:
OpenFX host (``libs/OpenFX/HostSupport``, CMake target ``OfxHost``, alias
``HostSupport``) → engine (``Engine``) → Qt GUI (``Gui``), with thin
``App``/``Renderer``/``PythonBin`` entry points. Dependencies point
**downward only**: ``Engine`` must never include a ``Gui`` header (so the
headless ``NatronRenderer`` can link ``Engine`` without ``Gui``).

## Usage
Use this skill when:
- Navigating or modifying the Natron C++ source (Engine/Gui/Global, the OFX glue ``Engine/Ofx*``).
- Adding or fixing a node, knob (parameter), render behavior, or the cache.
- Doing Qt 5 / Qt 6 migration work or touching the Python (Shiboken/PySide) bindings.
- Building Natron, running its tests, or building the Sphinx documentation.
- Triaging or prioritizing Natron GitHub issues.

The authoritative long-form reference is the in-repo **Maintainer Guide** at
``Documentation/source/maintainers/*.rst``. Read the relevant chapter there for
depth; this skill is the quick map.

## Core Concepts

- **Runtime object tree:** ``appPTR`` (``AppManager`` singleton) → ``AppInstance``
  (one per project) → ``Project`` (a ``NodeCollection`` + ``KnobHolder``) →
  ``Node`` → ``EffectInstance``. A ``Node`` is the stable graph vertex; its
  ``EffectInstance`` is the (replaceable) behavior — either an
  ``OfxEffectInstance`` (an OpenFX plug-in) or a built-in C++ effect
  (``ViewerInstance``, ``RotoPaint``, ``TrackerNode``, ``ReadNode``/``WriteNode``,
  ``NodeGroup``, ``Backdrop``, ``Dot``, …).
- **Rendering is pull-based:** an output effect calls
  ``EffectInstance::renderRoI(RenderRoIArgs&, …)`` which recurses upstream by
  region of interest, time, view and mip-map level; results are stored in a
  hashed RAM/disk ``Cache``. Per-render context lives in thread-local
  ``ParallelRenderArgs`` installed by ``ParallelRenderArgsSetter``.
- **Params are "knobs":** ``KnobI`` → ``KnobHelper`` → concrete ``KnobInt`` /
  ``KnobDouble`` / … ; owned by a ``KnobHolder``; created with
  ``AppManager::createKnob<K>(holder, label, dimension)``. Knobs are NOT ``QObject`` —
  each has a ``KnobSignalSlotHandler`` companion for signals.
- **Natron IS an OpenFX host:** most nodes are OFX plug-ins; ``Engine/Ofx*`` glues
  the generic host of ``libs/OpenFX/HostSupport`` (namespace ``OFX::Host``) to
  Natron's node/knob/image model.

- **Three executables:** ``Natron`` (GUI) and ``NatronRenderer`` (headless)
  share the Engine (``Natron`` links ``Gui``, ``NatronRenderer`` links the
  Engine without ``Gui``). ``natron-python`` (``PythonBin/python_main.cpp``) is a
  plain Python interpreter (``runPythonMain``, the equivalent of ``Py_Main``) with Natron's Python environment: it
  does not link the Engine, so ``NatronEngine`` can't be imported there. Its main
  use is ``natron-python -m pip install <package>``, which installs PyPI
  packages into Natron's bundled Python.

## File-Naming Conventions (learn these first)

| Suffix | Meaning |
|--------|---------|
| ``FooFwd.h`` | Forward decls + ``FooPtr``/``FooWPtr`` typedefs. ``Engine/EngineFwd.h`` and ``Gui/GuiFwd.h`` are the master catalogs — start here for unknown types. |
| ``FooI.h`` | Abstract interface (pure virtual). The Engine↔Gui seam: ``NodeGuiI``, ``KnobGuiI``, ``OpenGLViewerI``, ``NodeGraphI``, ``DockablePanelI``. Engine holds these; Gui implements them. |
| ``FooPrivate.h/.cpp`` | PIMPL implementation of ``Foo`` (public header holds only ``_imp``). |
| ``FooSerialization.h`` | Boost.Serialization (XML) description; version with ``BOOST_CLASS_VERSION``. |
| ``PyFoo.h/.cpp`` | Python-facing facade (Shiboken-bound). |
| ``OfxFoo.h/.cpp`` | OpenFX host glue. |
| ``Gui20.cpp``, ``ViewerTab30.cpp`` … | One big class split across numbered files; numbers are grouping only. |

## Key Idioms

- Everything is inside ``NATRON_NAMESPACE_ENTER``/``_EXIT`` (macros in
  ``Global/Macros.h``); Python-exposed classes use ``NATRON_PYTHON_NAMESPACE``.
- **Include ``<Python.h>`` first** in every TU (the "PYTHON BLOCK"); it must
  precede standard headers.
- ``std::shared_ptr``/``weak_ptr`` everywhere; parent→child is ``shared_ptr``,
  child→parent is ``weak_ptr`` (avoid cycles). Add new types to the ``Fwd``
  catalog.
- An Engine object that keeps a pointer to a Gui object it observes (a ``*I``
  interface) must not rely on the Gui to clear it: if the Gui object is a
  QObject, keep a ``QPointer<QObject>`` (as ``KnobHolder`` does for its panel)
  or clear it in the Gui object's destructor (as ``~NodeGraph`` does), and
  check it before each use (#1618).
- ``QT_NO_CAST_FROM_ASCII`` is set: wrap literals in ``QString::fromUtf8("…")``
  or ``tr()``.
- Serialization and the ``Py*`` API are **backward-compatibility-critical** —
  version serialization changes; keep the Python API stable.

## Quick Reference

Build (CMake, the only build system; supports Qt6):
```bash
cmake -S . -B build -G Ninja -DNATRON_QT6=OFF # Qt5+PySide2 (default); always Ninja
cmake -S . -B build -G Ninja -DNATRON_QT6=ON  # Qt6.3+PySide6+OpenGLWidgets
cmake --build build -j4
ctest --test-dir build                        # unit tests (or -DNATRON_BUILD_TESTS=OFF)
```
Natron, its CI and the release scripts in ``tools/jenkins`` build with CMake (see ``INSTALL_*.md``).

Code style (enforced by ``.git-hooks/pre-commit``):
```bash
.git-hooks/pre-commit --fix path/to/File.cpp && git add path/to/File.cpp   # astyle, keeps the *_DIAG_* warning names
```
The hook (and the Linux CI job) also requires normalized ``SIGNAL()``/``SLOT()`` strings:
``python3 tools/normalize/normalize.py --modify path/to/File.cpp`` (the Qt 5 rules, or Qt 6's with ``--qt=6``;
standard Python 3.8+; the C++ ``normalize`` built with the tests is its reference). ``--fix`` runs it after astyle,
whose ``-p`` pads the commas in the strings.

Docs (Sphinx; sources in ``Documentation/source``):
```bash
cd Documentation && sphinx-build -b html source html
```
Do NOT hand-edit ``index.rst`` (except to add a whole new guide to the toctree),
``_``-prefixed files, or ``plugins/`` (generated by ``tools/genStaticDocs.sh``).

## Qt 6 Migration Status (as of 2026)

- **Done:** GL widgets already use ``QOpenGLWidget``; CMake has ``NATRON_QT6``
  option (Qt6.3/Shiboken6/PySide6); ``QtCompat.h`` has version shims;
  ``QRegExp`` → ``QRegularExpression``, ``QDesktopWidget`` → ``QScreen``,
  ``setMargin`` → ``setContentsMargins`` (PR #1084). For wildcards use
  ``QtCompat::wildcardToRegularExpression()`` (``*`` matches ``/``), not Qt's
  path-aware ``QRegularExpression::wildcardToRegularExpression()``; add
  ``UseUnicodePropertiesOption`` when a pattern uses ``\w``/``\b``/``\d``.
- **Done (#1186–#1188):** Engine, Gui and the bindings compile with Qt6
  (checked on Windows and Linux, Qt5 unchanged); CMake ``NATRON_QT6=ON``
  generates the Shiboken6/PySide6 bindings; ``QtCompat::QEnterEvent`` (for ``enterEvent``
  overrides) in ``Global/QtCompat.h``.
- **Locks:** inside ``namespace Natron``, ``QMutex``, ``QMutexLocker``, ``QReadWriteLock`` & co. are
  annotated wrappers (``Global/QtLocks.h``) for Clang's ``-Wthread-safety``: a recursive read/write
  lock is a ``QRecursiveReadWriteLock``; declare guarded members ``GUARDED_BY(mutex)`` (threading.rst).
- **Done (#1469, #1148):** C++20 with Qt6 (C++17 with Qt5).
- **To do:** validate PySide6 bindings and the Qt6 GUI at run time (enum/flag
  issue #854; ``QT_API`` is ``pyside6`` with Qt6, #1262); Qt6 CI build (weekly/on demand, not
  per PR). Qt5-preserving Qt6 work goes to RB-2.6;
  RB-2.7 is the Qt6 branch.
- Keep Qt 5.15 working: prefer APIs present in both; else shim in
  ``QtCompat.h``; else guard with ``#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)``.
- Full plan: ``Documentation/source/maintainers/qt6-migration.rst``.

## Issue Triage

The triage is the labels: every issue has one ``prio:`` and one ``difficulty:``
label (about a third each), plus ``type:*`` and ``func:*``. The method is in
the Project Guidelines' "Issues" section
(``Documentation/source/maintainers/guidelines.rst``). List a queue with
``gh``:
```bash
gh issue list -R NatronGitHub/Natron -l prio:high --limit 100
gh issue list -R NatronGitHub/Natron -l prio:high -l difficulty:easy
```

## Common Mistakes
- Including a ``Gui`` header from ``Engine`` (breaks the headless renderer). Use a
  ``…I`` interface instead.
- Reading live node state during a render instead of the captured hash/args in
  ``ParallelRenderArgs`` (causes inconsistent renders / stalls).
- Changing a ``*Serialization`` struct without a version bump (breaks users'
  project files).
- Making a core value-type a ``QObject`` for signals — use the
  ``KnobSignalSlotHandler`` companion pattern.
- Declaring a ``std::recursive_mutex`` or ``std::shared_mutex`` member: use
  ``RecursiveMutex`` (``Engine/Mutex.h``) or ``SharedMutex``
  (``Engine/SharedMutex.h``), which don't leak or fail on the MinGW builds
  (Maintainer Guide, threading chapter, "Mutex types").
