.. _maint-guidelines:

Project Guidelines
==================

These are the working rules of the Natron maintainers, for Natron and for the
OpenFX repositories built with it: `openfx
<https://github.com/NatronGitHub/openfx>`_, `openfx-supportext
<https://github.com/NatronGitHub/openfx-supportext>`_, `openfx-misc
<https://github.com/NatronGitHub/openfx-misc>`_, `openfx-io
<https://github.com/NatronGitHub/openfx-io>`_, `openfx-arena
<https://github.com/NatronGitHub/openfx-arena>`_ and `openfx-gmic
<https://github.com/NatronGitHub/openfx-gmic>`_. Unless a rule says otherwise,
it applies to all of these repositories; `Differences between the
repositories`_ lists the exceptions. The details are in other chapters:
:doc:`contributing` (branches, tests, the CHANGELOG) and :doc:`github-builds`
(the CI and the packages).

The project has a single maintainer, so most of these rules exist to save
review time and CI runs, and to keep the release branches mergeable.

**The rules live here.** Read the section that a task touches before acting.
A maintainer decision that changes a rule is recorded here, in a
documentation pull request, and its date goes into `History of the rule
decisions`_. Any other copy of the rule (a checklist, a script's comment) is
updated with it.

.. _maint-guidelines-branches:

Branches, Qt 5 and Qt 6 (Natron)
--------------------------------

- **RB-2.6 is the release branch** (bug fixes and features). ``master`` holds
  older work and is not used. *Why: one branch to review and release.*
- **Qt 5 must keep working 100% on RB-2.6**: same behaviour, same build. Add
  as much Qt 6 support there as possible. A change that adds Qt 6 support but
  breaks, degrades or removes anything under Qt 5 goes to RB-2.7.
- **RB-2.7 is the Qt 6 branch.** While RB-2.6 is maintained, RB-2.7 keeps as
  much Qt 5 support as possible (builds, guards, shims), so that RB-2.6
  changes keep merging into it.
- **RB-2.8 drops Qt 5 entirely.** A change that only removes Qt 5 support
  (guards, shims, the Qt 5 builds) waits for it, as an issue rather than a
  pull request.
- **Open pull requests on RB-2.6 only**, Qt 5-specific changes included
  (PySide2 fixes, the ``aqua/qt5`` ports, Qt 5 workarounds). Open one on
  RB-2.7 only for Qt 6 work that can't keep Qt 5 working.
- **Review Qt 6 pull requests commit by commit** against these rules, and
  split large mixed ones.
- **Forward merge:** every RB-2.6 change that isn't Qt 5-specific must reach
  RB-2.7. A workflow keeps one "Merge RB-2.6 into RB-2.7" pull request open.

  - Merge it with a merge commit: never squash it, never rebase it.
  - Before merging, revert or adapt the Qt 5-only changes to Natron itself
    (PySide2 code, Qt 5 workarounds).
  - The SDK definitions are merged as they are: the MacPorts overlay (its
    ``aqua/qt5`` ports included), the Linux SDK scripts, the Windows package
    repository and ``tools/sdk-pins.txt``. RB-2.6 and RB-2.7 keep them
    identical.
  - Resolve conflicts on a ``merge-RB-2.6-into-RB-2.7`` branch made from
    RB-2.7, keeping RB-2.7's Qt 6 code. Never use GitHub's "Resolve
    conflicts" button.

  See :ref:`maint-forward-merge`.
- **Qt 6 builds are verified on RB-2.7.** Fix the problems that RB-2.7's Linux
  Qt 6 CI finds on RB-2.6 (keeping Qt 5 working), then forward-merge again.
  Natron's own Qt 6 builds and CI stay on RB-2.7, and Natron is built with
  Qt 6 locally only there.
- **RB-2.6 holds both SDK definitions** (Qt 5 + Python 3.11, and Qt 6 +
  Python 3.13) and their pins, kept identical on RB-2.7.
- **Every Qt 5-only section needs its Qt 6 counterpart**, and the other way
  round. This covers a change in code under ``QT_VERSION <
  QT_VERSION_CHECK(6, 0, 0)`` (or the Qt 5 side of an ``#if``/``#else``),
  CMake code under ``NOT NATRON_QT6``, PySide2-only code, typesystem entries
  or patches, a Qt 5-only CI job, or an ``aqua/qt5`` port. Such a change
  comes, in the same commit, with the equivalent change on the Qt 6 side, or
  with a hard failure there (``#error "TODO(Qt6): port <commit> <summary>"``;
  in CMake, ``message(FATAL_ERROR "TODO(Qt6): …")``). Reviewers check every
  Qt-version-conditional hunk. Exception: a Qt 5-only bug fix whose bug the
  Qt 6 code path doesn't have; say so in the commit message. *Why: otherwise
  the Qt 6 side silently misses fixes.*

Build system: CMake replaces qmake
----------------------------------

- **Everything is built with CMake**: every build, CI job and
  installer script, for Natron and the plug-ins.
- **Every CMake build uses Ninja:** CI, weekly runs, releases, and the
  documented and local builds.

  - Configure with ``-G Ninja`` (on macOS, MacPorts' ``/opt/local/bin/ninja``).
  - Build with ``cmake --build <dir> -j<N>``. ``<N>`` is the number of cores
    in the ``INSTALL_*.md`` files (``-j$(nproc)`` on Linux,
    ``-j$(sysctl -n hw.ncpu)`` on macOS and FreeBSD), and ``-j4`` on the
    `shared build machine`_.
  - CMake builds no longer use MacPorts' ``gmake``. CMake can't switch the
    generator of a build directory, so an old Unix Makefiles build directory
    is configured again in a new directory.
  - The IDE generators (Xcode, Visual Studio) are only documented
    alternatives.
- **Natron has no qmake build** (decided 2026-12-01):
  no ``*.pro`` or ``*.pri`` file, and the release scripts in ``tools/jenkins``
  have no qmake path. A new source or test file goes into ``CMakeLists.txt``
  only.
- **Natron builds the plug-ins with CMake only** (decided 2026-11-28): its
  release scripts have no Makefile fallback, and openfx-supportext,
  openfx-misc, openfx-io, openfx-arena and openfx-gmic remove their Makefiles
  (openfx keeps its upstream ``Makefile``). No hand-written Makefiles, Xcode
  or Visual Studio projects.
- **The plug-ins' CMake builds use the shared helpers,** openfx's
  ``cmake/OpenFX.cmake`` and SupportExt's ``cmake/SupportExt.cmake``, never
  copies or forks of them. A missing feature is reported to the repository
  that owns the helper (openfx or openfx-supportext).

Code (Natron)
-------------

- **Engine never includes Gui headers**: the headless ``NatronRenderer`` links
  Engine alone. Engine talks to Gui through the ``*I.h`` interfaces
  (``NodeGuiI``, ``KnobGuiI``, …).
- **Code that runs during a render reads the captured per-render state**
  (``ParallelRenderArgs``), not the live node state. *Why: the user may change
  the node while it renders.*
- Knob signals go through ``KnobSignalSlotHandler``.
- **Idioms** (see :doc:`design-techniques`):

  - all code inside ``NATRON_NAMESPACE_ENTER``/``NATRON_NAMESPACE_EXIT``;
  - ``<Python.h>`` first in every translation unit;
  - ``QT_NO_CAST_FROM_ASCII``: use ``QString::fromUtf8()`` or ``tr()``;
  - parent-to-child ``shared_ptr``, child-to-parent ``weak_ptr``;
  - new types registered in the ``*Fwd.h`` headers.
- **Keep saved projects and scripts working.** The ``*Serialization`` classes
  and the ``Py*`` Python API are backward-compatibility-critical.

  - Bump ``BOOST_CLASS_VERSION`` on the first serialization change since the
    last official release. A version that no release saved changes in place.
  - Keep the Python API stable (see :doc:`python-bindings`).

  Which files count is in the next rule; for the plug-ins, see `Differences
  between the repositories`_.
- **Compatibility only with official releases,** in every repository (Natron,
  openfx and the plug-ins).

  - Projects, presets, saved file formats, plug-in identifiers and versions,
    settings and APIs stay compatible with what an official release saved or
    exposed.
  - An official release is a final ``vX.Y.Z`` tag. Beta and rc tags don't
    count, and neither do the ``natron_testing`` and ``natron-weekly``
    releases.
  - Nothing that only development builds, weekly packages or unmerged
    branches produced gets conversion code, aliases, fallbacks or version
    checks. When a change breaks such files, the pull request description
    says so, and the user re-checks or re-creates them.
  - Deprecated things are removed, unless they are upstream OpenFX API or the
    public API of an official release.

  *Why: compatibility code for files that no release wrote protects no user,
  and it stays in the code for good.*
- **Qt 5 and Qt 6 must both build**: prefer APIs that both have, then the
  shims of ``Global/QtCompat.h``, then ``QT_VERSION_CHECK`` guards.
- **Never silence deprecation warnings** (no pragmas, ``-Wno-deprecated*`` or
  ``QT_NO_DEPRECATED_WARNINGS``). Port the code to the replacement API, or
  leave the warning visible and open an issue with the migration plan
  (behaviour differences, call sites, Qt version). *Why: a silenced warning
  becomes a build break at the next major version.*
- **Style:** astyle, enforced by ``.git-hooks/pre-commit`` (see
  :doc:`building`).
- **Licence headers:**

  - Every Natron source file with a licence header says ``(C) 2018-2027 The
    Natron developers`` (the year of the next release). The exception is a
    file with nothing added since 2018, which keeps only the INRIA line.
  - ``NATRON_COPYRIGHT`` in ``Global/Macros.h``, ``LICENSE_SHORT.txt`` and the
    banner of ``Engine/CLArgs.cpp`` follow it.
  - The ``(C) 2013-2018 INRIA and Alexandre Gauthier-Foichat`` line covers
    only the code written until 2018. Keep it in the files that existed then,
    and in the files whose content was moved or copied from them.
  - A new file gets only the Natron developers line (templates in
    ``tools/license/``).
  - The documentation footers carry their own notice, and third-party files
    keep theirs.
- **Docs:** don't hand-edit the generated ``_*.rst`` files, ``plugins/``, or
  ``index.rst`` (except to add a guide to its table of contents). The
  documentation and the user-facing files at each repository's root cite no
  issues or pull requests (see `Descriptions and the CHANGELOG`_).

- **Tutorial projects:** every Natron tutorial (the User Guide's tutorial
  pages, and the tutorials that Natron includes from the plug-in
  repositories) comes with a downloadable project and its assets.

  - The project is saved in the Natron 2.6.0 format: one ``.ntp`` file, or
    two (a start and an end state).
  - The assets are shipped with it, or fetched from their origin (the Tears
    of Steel footage, for example), with instructions on where to put them.
  - Every file path in a tutorial project is relative to the project
    (``[Project]/…``), never absolute.
  - The projects are generated, for every tutorial where it can be done. A
    headless ``make_*.py`` generator in git next to the tutorial, in a folder
    whose path has ``tutorial`` in it, builds them under NatronRenderer. No
    ``.ntp`` is kept in git.
  - The tutorial's download is the zip file that the generator writes, or
    ``<name>.zip`` for ``make_<name>.py``.
  - A Natron workflow runs the generators at each release and every week, and
    publishes one zip file per tutorial on a GitHub release, which the pages
    link. That release is replaced at every tag of the series until its first
    stable release, then at stable tags only (see
    :ref:`maint-tutorial-projects`).

  *Why: the reader starts from the tutorial's own state instead of
  rebuilding it from the pictures, and a generated project keeps up with the
  nodes of each release.*
- **OpenFX:** see `OpenFX specification and ABI`_.

.. _maint-guidelines-code-plugins:

Code (plug-ins)
---------------

- **Look in openfx-supportext first.** Before writing a helper in a plug-in,
  check whether SupportExt already has it. A new helper that more than one
  plug-in could use goes into SupportExt.
- **Use** ``OFXS_PI`` (from SupportExt), never ``M_PI`` or the other ``M_*``
  constants: they aren't standard C++, and MSVC needs ``_USE_MATH_DEFINES``
  for them.
- **Compatibility only with official releases:** see `Code (Natron)`_; the
  plug-in versions are in `Differences between the repositories`_.
- **Output within a few ulp, not bit for bit:** refactors and speed changes
  keep the rendered output within a few units in the last place (ulp) of the
  old code's.

  - This is checked numerically, on more than one compiler where fused
    multiply-adds differ (Apple clang, GCC for x86-64-v2 and v3, or aarch64).
  - A few ulp of difference between platforms is fine.
  - A plausible output change beyond rounding still needs the plug-in's
    version switch (see `Differences between the repositories`_).

  *Why: compilers and instruction sets fuse multiply-adds differently, so
  the same code doesn't give the same bits on every platform, and
  differences of a few ulp are invisible in a render.*
- **Parity tests: each comparison with its own threshold.** Parity tests
  check the CPU render against the reference host (see `Reference host: its
  features, not its bugs`_), and the GPU render against the CPU render. Each
  comparison has its own threshold, since a GPU's precision may be lower.

  - GPU against CPU defaults to a relative :math:`10^{-5}` with an absolute
    floor of :math:`10^{-6}`: a GPU value :math:`g` and the CPU value
    :math:`c` of the same channel of the same pixel satisfy
    :math:`|g - c| \le \max(10^{-5}\,|c|,\ 10^{-6})`. The threshold is looser
    only where the plug-in's precision analysis says why.
  - Every channel of every pixel has the same class of value (finite, NaN,
    +inf or -inf) on both paths.
  - The kernels are deterministic: no atomic sums.
  - A GPU path within its threshold needs no version switch. A refactor of a
    GPU kernel keeps the output within a few ulp on the same device.
  - The compatibility options and the ``<PLUGIN>_<XX>_COMPAT`` blocks (see
    `Reference host: its features, not its bugs`_) get no GPU path: they
    render on the CPU.

  The plan for the GPU renders is in :ref:`maint-gpu-plugins`. *Why: the
  few-ulp rule covers changes to one path, not a second one; a GPU path
  often sums in float where its CPU path sums in double, and a render that
  changed from run to run couldn't be tested.*
- **GPU renders follow animated parameters:** a GPU render supports animated
  parameters as much as possible.

  - The values of floating-point parameters (Double, RGB and RGBA, in any
    dimension) are never compiled into a kernel. They are read at the
    render's time and passed to the kernel (arguments, uniforms, or a buffer
    computed from them), so a new value compiles nothing.
  - An animated parameter doesn't send the node to the CPU by itself: only
    the frames whose values the GPU can't render go there. For them, the GPU
    render returns ``kOfxStatGPURenderFailed`` (see :ref:`maint-gpu-plugins`).
  - Each GPU port has render tests with keyed parameters, on several frames.
    They check that the output changes between the frames, and that the
    frames that the GPU can render were rendered there.

  *Why: where the driver compiles the kernels, a value compiled into one
  makes it compile again at each new value, so at each frame of an
  animation, which takes from a fraction of a second to many seconds. A node
  that leaves the GPU as soon as a parameter is animated loses the speed of
  its GPU render for the whole animation.*
- **Tutorials:** a plug-in's tutorial that Natron includes follows the
  tutorial-projects rule of `Code (Natron)`_.

.. _maint-reference-host-parity:

Reference host: its features, not its bugs
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Where a plug-in matches a reference-host node, it reproduces its features,
never its bugs (with two exceptions, below).

- **No option or code path that reproduces a defect** of the reference host,
  with two exceptions.

  - **"Rows (compat)":** the "Rows (compat)" option of the transform
    plug-ins' Downscale Filtering (SupportExt's Transform3x3 family)
    reproduces the reference host's Rows filter, its known defects included,
    within a few ulp (see `Code (plug-ins)`_). It sits next to Rows, which
    keeps the fixed filter. It may compute in float where a reproduced defect
    comes from the reference's float arithmetic. SupportExt's
    ``doc/filtering.md`` lists every defect it reproduces. The option's
    parity tests are strict passes at the standard tolerance, with no twin;
    Rows keeps its pairs of tests.
  - **Compatibility macros:** any plug-in may reproduce the reference host's
    behaviour, its defects included, inside the ``#ifdef`` blocks of its own
    compatibility macro, with no further approval. The macro is named
    ``<PLUGIN>_<XX>_COMPAT``, where ``<XX>`` is a short code of the reference
    host's plug-in (such as ``SCREENKEYER_KL_COMPAT``,
    ``MATCHGRADE_NX_COMPAT`` and ``ZDEFOCUS_NK_COMPAT``). The code inside
    these blocks may use float-only arithmetic or split statements to match
    the reference host's results. The macro is off by default, and no build
    option or parameter sets it. The default build keeps its strict xfails
    and passing twins for those differences.
- **No bit-exact parity code:** no ``-ffp-contract=off``, no ``volatile``
  variables or split statements to stop fused multiply-adds, no float-only
  arithmetic to land on the reference's ties. Only the two exceptions above
  relax this, and only in part: "Rows (compat)" may compute in float, and
  the code inside a compatibility macro's blocks may use float-only
  arithmetic or split statements.
- **Production builds keep all their optimizations, but never**
  ``-ffast-math``: the handling of NaNs and infinities relies on its absence.
- **Reference-host parity tests allow for rounding:** they compare with a
  tolerance for rounding differences, never pixel for pixel or to 1 ulp.
- **Every known difference from the reference host is a pair of tests,** a
  defect of the reference host included: a strict test at the standard
  tolerance, which stays an expected failure, and a twin that passes.

  - The twin's threshold is looser, or it allows a count of pixels past the
    standard tolerance, or both. These are set just above the largest
    deviation measured on the CI platforms (it differs between platforms and
    compilers).
  - Or the twin is a case on a region that leaves out the deviation.
  - A twin that leaves out the pixels past the standard tolerance also
    bounds those pixels (``outliers`` with ``outlier_tolerance``). A NaN
    always fails.

  *Why: the strict test notices when the deviation goes away, the twin
  notices when it grows, and a known difference doesn't hide a regression in
  the rest of the output.*
- **Only a case whose compared pixels all fail is a strict expected failure
  alone,** and its note says that every pixel fails. Even then, the
  difference still gets a twin with a value bound when that bound is tight
  (well below the signal range, about 10 %).
- **A case that Natron can't set up,** because it lacks the feature, has no
  twin either, like a case whose compared pixels all fail.
- **Parity tests cover only the latest major version of each plug-in,** not
  the obsolete ones.

OpenFX specification and ABI
----------------------------

These rules apply to every repository: Natron as an OpenFX host, openfx, and
the plug-ins.

- **Follow the specification.** Before writing or reviewing code that touches
  the OFX API (properties, coordinate systems, render scale, pixel aspect
  ratio, RoD and RoI, isIdentity, frames needed, time, interacts and
  overlays, clip preferences, multiview, multiplane), read the `OpenFX
  specification <https://openfx.readthedocs.io>`_: the headers and the
  reference of `AcademySoftwareFoundation/openfx
  <https://github.com/AcademySoftwareFoundation/openfx>`_. Not memory, not
  what a host happens to do, not comments in plug-in code.
- **Which version:**

  - HostSupport and the hosts (Natron) target OFX 1.5.1.
  - Upstream ``main`` is the authority for clarifications and for what was
    added after 1.5.1. Such additions are used only as optional features,
    with a 1.5.1 fallback.
  - The plug-ins use the 1.5 features only as optional ones, with a 1.4
    fallback, so that they keep working in OFX 1.4 hosts.
  - The NatronGitHub fork and the submodules may lag behind upstream.
- **Quote it** when a decision depends on it: the 1.5.1 text, and the upstream
  ``main`` text, named as such, when the change relies on a later addition.
  Long quotes go in the ``<details>`` block of the description.
- **Offer only options that follow it.** An option that deviates is named as a
  deviation, with the quote. Don't invent host behaviour where the
  specification defines it, and don't silently repair what it calls
  undefined behaviour of a plug-in.
- **openfx pull requests** have a ``### Spec conformance`` section. It lists
  each OFX behaviour the change touches, the text it follows (file and
  quote), and each deviation with its reason (a host quirk with its source,
  or a fork extension); or it says "none: no OFX behaviour touched". A
  missing or wrong section blocks the merge.
- **The OFX ABI is fixed:** plug-in binaries keep working. Never change the
  layout of a suite struct; version a suite you extend.
- **Deprecated things are removed:** see the compatibility rule in `Code
  (Natron)`_, which covers every repository and lists the exceptions.
- **Overlays:** keep an overlay's OpenGL drawing (V1), and add a DrawSuite
  version (V2) where possible. Natron uses the V1 overlay of a plug-in that
  has both. The details are in :doc:`openfx-host`.

Review standards
----------------

Review the way Bjarne Stroustrup and Herb Sutter would.

- **C++:** against the `C++ Core Guidelines
  <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines>`_, citing rule
  IDs, each linked to its section, e.g. `R.3
  <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rr-ptr>`_,
  `F.20 <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rf-out>`_,
  `C.21 <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rc-five>`_,
  `CP.42 <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-wait>`_,
  `ES.48 <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#res-casts>`_,
  `I.4 <https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#ri-typed>`_.
- **Python:** our own Python (tests, PyPlugs, ``tools/`` scripts, examples in
  the docs; not generated or third-party code) against the `Google Python
  Style Guide <https://google.github.io/styleguide/pyguide.html>`_, citing
  section names, e.g. `3.8 Comments and Docstrings
  <https://google.github.io/styleguide/pyguide.html#s3.8-comments-and-docstrings>`_.
- **Link every citation to its exact section.** Take the anchors from the
  guides' own headings (the ``<a name="…">`` of ``CppCoreGuidelines.md``, the
  ``#s…`` ids of ``pyguide.html``), lowercase as on the published page; never
  guess them.
- **Check:** correctness; ownership and lifetimes; exception safety; thread
  safety (which data each mutex guards, lock order, waits with a predicate, the
  GIL: see :ref:`maint-threading`); interfaces (no bool soup, no
  out-parameters where a return value works); duplication; data structures;
  readability (function size, nesting); documentation.
- **Review the test results, not only the diff:** skips, expected failures,
  warnings, runtimes that look wrong, and every change of a golden or
  benchmark metric, each traced to the commit that explains it.
- **Scope:** new and changed code must follow these rules; code only touched in
  passing is not a blocker, but note the improvements with file:line.
- **Constraints win** over the guidelines:

  - Qt 5 and Qt 6 both build;
  - the C++ standards below;
  - the fixed OFX ABI, and OFX 1.4 hosts for the plug-ins (see `OpenFX
    specification and ABI`_);
  - the ``*Serialization`` format and the Python API;
  - the saved projects of the plug-ins (see `Differences between the
    repositories`_);
  - vendored code and the patches to it (G'MIC, CImg, ``libs/``), which keep
    the upstream style.

  When a guideline gives way to one of them, say so.
- **No over-engineering.** A guideline citation alone doesn't justify work.
  Keep real bugs, crashes, hangs, leaks, spec violations and cheap safety fixes;
  don't ask for churn in stable code, unmeasured optimisations, cosmetic
  changes, or new API and test machinery that nobody needs.

C++ and Python versions
-----------------------

- **C++ on RB-2.6:** C++17 for Qt 5 builds, C++20 for Qt 6 builds, for Natron
  and every plug-in built with it. Code must compile as both; the build
  scripts pick the standard from the Qt major version.
- **C++ on RB-2.7:** C++20 everywhere.
- **Python:** Qt 5 builds use Python 3.11 with Qt 5.15.19 and
  PySide2/Shiboken2 5.15.19. Qt 6 builds use Python 3.13 (VFX Reference
  Platform CY2026/CY2027) with PySide6. Python 3.10 (end of life) is not
  used. The exceptions:

  - the Windows Qt 5 packages use Python 3.13, which the Windows package
    repository builds, with the PySide2 and Shiboken2 built for it, since
    MSYS2 only has a newer Python (see `CI and packages`_);
  - RB-2.7's Windows Qt 6 packages use MSYS2's Python (3.14 today) and
    PySide6;
  - the Windows CI uses MSYS2 UCRT64's rolling Python and its PySide2
    (Python 3.14 today);
  - the Linux CI uses Ubuntu 24.04's Python 3.12 and PySide2;
  - RB-2.7's Linux Qt 6 CI uses Ubuntu 26.04's Python 3.14 and PySide6 6.10.

.. _maint-guidelines-ci-and-packages:

CI and packages
---------------

The workflows are described in :doc:`github-builds`; the rules are:

- **CI runs only for code that CI compiles or runs.** A pull request whose
  files CI neither builds nor runs (documentation, an SDK, a packaging
  repository, and the like) gets no pull-request CI.

  - It is tested locally (for documentation, the docs build) and carries the
    ``ci:skip`` label.
  - Where there is no merge queue, it is never marked ready only to get CI,
    and documentation and SDK pull requests don't wait for CI to merge
    either (see `Pull requests`_).
  - On a base branch with a merge queue (see `Merge queue`_), it is marked
    ready and queued like any other pull request. When no job reads its
    files (documentation), its run and its merge group skip every build job,
    and its required checks pass within minutes. An SDK pull request whose
    files a job reads
    (Natron's ``tools/docker/``, ``tools/MINGW-packages/``,
    ``tools/MacPorts/``) runs the Linux and Windows jobs in its merge group.
  - Once a platform builds against its pinned SDK (see the frozen SDKs
    below), a pull request that changes what defines that SDK, or its line
    in ``tools/sdk-pins.txt``, is no longer an SDK pull request in this
    sense. It changes what every build of that platform compiles against,
    and is in the CI tier.
- **Two tiers for the other pull requests.**

  - The **local tier** is tests, scripts, and small fixes to a single
    plug-in. Such a pull request is tested locally, plus a Linux build and
    test on the shared EC2 hosts (see `Shared build machine`_). It skips the
    pull-request CI, and carries the ``ci:skip`` label.
  - The **CI tier** runs the full pull-request CI below. It is everything
    else, and every change on this list, even when it is also a test, a
    script or a small fix:

    - Natron's SDK definitions and ``tools/sdk-pins.txt``, for the platforms
      that build against their pinned SDK;
    - build, CMake, workflow or packaging files (a test that only adds its
      file to an existing CMake list stays in the local tier);
    - shared code: the openfx public API and HostSupport, SupportExt,
      openfx-io's IOSupport, and submodule bumps;
    - Natron's Engine and Python API;
    - openfx-io's FFmpeg code;
    - the G'MIC and CImg sources, and the G'MIC parser;
    - code that handles integer widths or paths;
    - anything over about 300 lines across several components;
    - pull requests from external contributors, unless the maintainer allows
      the local tier for that pull request.

  - **Who decides:** the author proposes the tier, the third reviewer
    confirms it in the final reconciled review, and the maintainer may move
    a pull request to the other tier.
  - **Every C or C++ change** (sources or headers) keeps at least the
    Windows jobs, in either tier. On a local-tier pull request, the
    ``ci:skip`` label skips the Linux and macOS jobs, and the Windows jobs
    still run when it changes what the repository's CI counts as C or C++
    code (Natron's list is in :doc:`github-builds`). *Why: the MSVC and
    MinGW headers define macros, such as* ``near``, *that break code which
    builds everywhere else.*
  - **Until a repository checks** ``ci:skip``: each repository adds the
    ``ci:skip`` check to its workflows in its next workflow pull request.
    Until then, its local-tier pull requests run the full CI, which must
    then be green too.
  - **On a base branch with a merge queue,** a local-tier pull request still
    runs every Linux and Windows job once, in its merge group. ``ci:skip``
    saves only the pull request's own run, and its EC2 Linux run is a check
    before the queue.
- **Frozen SDKs: builds never update their toolchain.** Natron's package
  builds and its CI (its pull-request runs and its weekly run) build
  against the SDK that their commit's ``tools/sdk-pins.txt`` names:

  - on macOS, an archive of ``/opt/local`` with OSMesa and LLVM;
  - on Linux, the Rocky Linux 9 image (by its digest);
  - on Windows, an archive of the MSYS2 tree with Natron's package
    repository and Inno Setup.

  A build downloads that SDK and checks it against the SHA-256 that the pin
  records (one pass over the archive). It installs, upgrades or syncs
  nothing: no ``port sync``, ``upgrade`` or ``rev-upgrade``, no
  ``pacman -Syu`` or ``pacman -S``, no ``dnf``, ``apt`` or ``choco`` for the
  build. It fails, with the way out in its error, when the pinned SDK is
  missing, or when it is stale. The SDK is stale when the SDK definition at
  the build's commit (the files that define it, hashed) is not the one that
  the pinned SDK was built from.

  - **Only the SDK workflows install and upgrade packages.** Each publishes
    an SDK under an id that is never rebuilt: its definition key, its build
    date and its run. After an update, the macOS SDK workflow rebuilds from
    source, once, every port with broken links, a build tool included, and
    fails only if one is still broken after that.
  - **A change of an SDK's definition** (the MacPorts overlay, the Windows
    package repository, the Linux SDK scripts) runs the SDK workflow on its
    branch, and pins the SDK it built in the same pull request.
  - **One pin file for every branch.** ``tools/sdk-pins.txt`` has a line
    per branch, platform and architecture, ``<branch> <platform>-<arch>
    <id> <sha256>``, and is forward-merged as it is. A build uses the lines
    of its branch and ignores the others. The branch of a pull request is
    its base branch; that of a release tag, the branch it was made from.
  - **A newer branch's lines are added once its SDKs are built on it.** The
    SDK workflows run on the result of the forward merge into that branch
    (with the newer branch as their ``pins_branch``), so that the SDKs have
    the definitions that the newer branch will have. A pull request on the
    oldest maintained branch adds the lines they print, and the forward
    merge then brings them to the newer branch. Until then, and again after
    each change of an SDK definition on the older branch, the newer
    branch's builds fail, with the way out.
  - **A scheduled refresh job,** monthly, updates each pinned SDK against
    the current MacPorts, MSYS2 and Rocky Linux 9 packages. It builds a
    package with it, runs Natron-Tests on that package, and opens a draft
    pull request that bumps the pin. That run is the draft's evidence: a
    pull request that a workflow opens starts no workflow runs itself, and
    marking it ready runs the pull-request CI that the merge queue
    requires.
  - **Pinned SDKs are never pruned** (see `Weekly runs, build keys and
    retention`_).
  - **The test jobs that stand in for a user's machine** still install their
    runtime packages at run time: Natron-Tests on the latest runners, in the
    Rocky Linux 9 container (dnf) and on the Ubuntu runner (apt).

  *Why: a package or a CI result then depends only on its commit, and a
  toolchain change arrives as a reviewed pull request with its own package and
  test run.*

  **Status:**

  - The macOS and Linux packages follow this rule. ``tools/sdk-pins.txt``
    pins their SDKs (the macOS archives by their SHA-256, the Linux images by
    their digest), and only their SDK workflows build them
    (:doc:`github-builds`). The Linux SDK has no refresh job yet.
  - The CI's macOS job builds against the pinned arm64 macOS SDK too.
  - The Windows packages, and the CI's Linux and Windows jobs, install their
    dependencies at run time.
  - Each platform switches in turn. Until it has, the toolchain exceptions
    under `C++ and Python versions`_, the SDK's definition key as its
    build-key input, and the 30-day SDK retention still hold for it.
- **No version newer than the VFX Reference Platform in what we ship.**
  Release and weekly binaries, and the SDKs they are built with, use no
  version newer than the one that the `VFX Reference Platform
  <https://vfxplatform.com/#reference-platform>`__ gives for the year of the
  release.

  - **The rule rolls with the calendar.** A release published in 2027 stays
    within CY2027 (Python 3.13, Boost 1.91, OpenEXR 3.5, OpenColorIO 2.6,
    oneTBB 2023, NumPy 2.4, and, on Linux, gcc 14.2 and glibc 2.34). One
    published in 2028 stays within CY2028. This includes the patch releases
    of an older branch.
  - **Weekly binaries and the SDKs** stay within the platform of the year
    that the branch's next release is planned for, or of the current year
    when none is planned: CY2027 for 2.6 today.
  - **Not covered:** the components that the platform doesn't list (FFmpeg,
    ImageMagick, LibRaw, and the like); the build-time tools that aren't
    linked or shipped (meson, a Python that only runs scripts); and CI
    (pull-request runs, test jobs, unpublished builds), which is done the
    easiest way, without the platform's versions.
  - **Older versions are fine** where a branch needs them (RB-2.6: Qt 5,
    PySide2, Python 3.11, C++17).
  - **A compiler that the platform lists only for another OS** (gcc 14.2 is
    Linux's) doesn't cover MinGW.
  - **An SDK update,** the scheduled refresh included, keeps to these
    versions. On Linux, that includes keeping gcc at 14.2 when
    ``gcc-toolset-14`` is updated.
  - **Exception, Qt 6:** Natron's Qt 6 SDKs use the latest Qt 6.x release
    (6.12 today), and the PySide6 and PyQt6 of the same release, not the
    platform's Qt 6.8. The Qt 6.8 LTS patch releases reach open source only
    months after the commercial ones, and Qt is used only inside Natron.
  - **The caps are in** ``tools/vfx_caps.py``. CI checks the versions that
    the SDK definitions pin against them, and each platform's installer
    script checks the package that it makes.

  *Why: studios and plug-in developers build their Python modules and
  libraries for a platform year, and a package that ships newer versions
  can't load them.*

  **Status:**

  - The pinned Linux SDK image conforms (Python 3.11, Boost 1.91, OpenEXR
    3.5, OpenColorIO 2.6, gcc 14.2).
  - The pinned macOS SDKs, and the packages built with them, conform too
    (Python 3.11, Boost 1.91, OpenEXR 3.5, OpenColorIO 2.6; they have no
    NumPy). The Python 3.13 and 3.14 that MacPorts installs there are build
    tools only. OpenColorIO is an overlay port, but OpenEXR comes from
    upstream MacPorts without a pin, so a macOS SDK update must check its
    version.
  - The qt6 SDKs, which only RB-2.7's Qt 6 builds use, conform as well, with
    Python 3.13 as the Python that they ship on macOS and Linux. Qt and
    PySide6 6.12 are the Qt 6 exception above.
  - The Windows Qt 5 packages conform too. They take Boost 1.91
    (``natron_boost``, which replaces MSYS2's newer Boost) and Python 3.13
    (3.13.18), with the PySide2 and Shiboken2 built for it, from the Windows
    package repository (``tools/MINGW-packages``). That Python is installed
    next to MSYS2's newer one, which only the build tools use.
  - The Windows Qt 6 packages (RB-2.7) don't conform for Python yet: they
    take MSYS2's Python, 3.14 today, and its PySide6.

- **The weekly runs are the safety net** for the local tier: a weekly failure
  traced to a local-tier pull request becomes an issue, and that kind of
  change moves to the CI tier.
- **Three full builds with tests per CI-tier pull request,** one per
  operating system. On Natron, they are macOS 15 arm64 (the system Xcode
  clang and MacPorts libraries), Ubuntu 24.04 (until the Linux CI builds in
  the Rocky Linux 9 SDK image) and MSYS2 UCRT64. A repository adds a job to
  these three only if `Differences between the repositories`_ lists it, next
  to the repository's own targets. A merge group never builds macOS (see
  `Merge queue`_).
- **macOS is informative.** macOS runners are scarce. In every repository, a
  pull request's macOS job runs only after both its Linux and its Windows
  builds pass (they run in parallel), and it is never a required check.

  - Don't re-run a macOS job that was cancelled or got no runner (the package
    runs' exception: `Runner shortages`_ below).
  - Informative doesn't mean ignored. A macOS job that ran and failed is read
    before the merge, and its failure is fixed or explained in the final
    reconciled review of its cycle.
  - Since the macOS job runs only once the pull request is ready, its failure
    usually comes after that cycle's review. It is then a later finding, and
    the new cycle ends with its own final reconciled review.
  - A red macOS job alone isn't step 5's "CI fails" (see `Pull requests`_).
    The pull request stays ready when the failure is only explained (one
    post, no push). It goes back to draft as in step 5 only when it needs a
    fix.
  - A macOS job that is still queued or running doesn't hold the merge or the
    queue. If it fails after the merge, it is read all the same, and its
    failure is fixed in a follow-up pull request or explained in a comment on
    the merged pull request.

  *Why: the macOS job starts only after the Linux and Windows builds pass,
  and macOS runners are scarce, so it often finishes long after the required
  checks; waiting for it would make macOS blocking in practice.*
- **Green CI means Linux and Windows passed**, judged by the latest run of
  each job on the pull request's head.

  - **With a merge queue,** green is the branch's required checks (one Linux
    and one Windows check, see `Merge queue`_): on the pull request's head to
    queue it, and on its merge group to merge it. The queue tests every pull
    request again on top of the base and of the pull requests ahead of it, so
    it needs no rebase and no CI re-run there.
  - **Without a queue,** when none of the base's commits since the pull
    request's merge base touches a file of the pull request, the run on its
    head still counts. The pull request merges without a rebase, or after a
    rebase that touches none of its files, with no new CI run (see `Pull
    requests`_).
  - **For a local-tier pull request,** green means its local and EC2 Linux
    results, recorded in the final reconciled review (the commands, their
    results and the sha they ran on), and its Windows jobs for a C or C++
    change. These results, too, still count in the case above.
  - **A Windows job that didn't run for lack of a runner** counts as green if
    Linux passed (for the local tier, its EC2 Linux run). Such a job is
    still queued after 3 hours, or was cancelled or timed out before its
    first build step (within 2 minutes of starting).
  - **A required check can't count that way.** When its job gets no runner,
    it fails or never reports, and the queue doesn't take the pull request
    or drops its group (see `Merge queue`_ for what to do then).
  - **A job cancelled because a newer run superseded it** (``concurrency``)
    doesn't count: judge the newer run.
  - **A job that ran and failed is red.**
- **In the package workflows (weekly, on demand, pre-release tags), the macOS
  DMGs are also tested on macOS 15,** besides the latest runner. That test
  blocks publishing when it runs and fails (known failures excepted). It
  doesn't block when it gets no runner (none assigned after 2.5 to 3 hours,
  or the job ended without one).
- **Test locally before every push, but only what the change affects.**

  - Build the changed targets and run the tests that cover the changed code.
    Where CI lacks them, also run the GUI tests, plug-ins or Natron-Tests
    that it touches.
  - For a docs-only change, build the docs.
  - On RB-2.6 that is a Qt 5 build; Qt 6 is checked through RB-2.7.
  - The full suite on every platform is GitHub CI's job for CI-tier pull
    requests; the weekly runs cover the local tier.
  - Push a test together with its fix, not before it.
- **Everything else is weekly, never nightly,** or run by hand: extra C++
  standards, Qt 6, Debug builds, other compilers and OS versions, and the
  packages. When a weekly run builds, and what it keeps, is in
  :ref:`maint-weekly-runs`.
- **Dispatch the weekly-only jobs when they matter:** when a pull request
  changes what only a weekly or package workflow builds, run that workflow by
  hand on its branch. Never dispatch a run on a commit that already has one.
- **Watching a run:** one watcher per run, and every wait has a deadline
  (``timeout``).

  - Wait with ``gh event listen`` (a preview command, only on accounts
    enabled for event subscriptions), or else on a process id or a file.
  - Never wait with a short sleep loop, and never on ``pgrep -f`` with a
    pattern that also matches the waiting shell itself.
  - Polls are at least 5 minutes apart.
- **Workflow hygiene:**

  - **Path filters** (``paths`` or ``paths-ignore``) for documentation go on
    ``push`` only. Never put one on pull requests or merge groups in a
    workflow with required checks: a workflow that a filter skips reports no
    check, and a required check that is never reported blocks the pull
    request and the merge queue. A first job skips the build jobs instead.
  - **The required checks are jobs that always report,** not matrix jobs. A
    skipped matrix job reports its check under its unexpanded name, which
    never matches.
  - **A required check must never be skipped by accident:** a skipped job
    reports success, so it would count as passed. Natron's gate jobs run with
    ``always()`` and fail on a cancelled or unexpectedly skipped build.
  - ``concurrency`` with ``cancel-in-progress`` for pull requests, never for
    merge groups.
  - Read-only ``permissions``, and one dependency cache per OS.
  - Workflow artifacts (not published on a release) are kept at least 14
    days. Published weekly assets follow the retention below.
- **Pre-release packages** (macOS DMG, Linux portable archive, Windows
  installer and portable zip) are built weekly, on demand and on pre-release
  tags, never on pull requests.

  - Only Natron attaches them to a pre-release tag. The plug-in repositories
    publish their weekly builds on their ``natron_testing`` release.
  - Each Natron pre-release tag is also created on the plug-in repositories,
    and every package workflow builds the plug-ins at that tag (see
    :doc:`github-builds`).
- **macOS deployment target:** CI builds, which aren't shipped, target the
  runner's macOS; only the release builds target macOS 14.0. Natron 2.6
  supports macOS 14 and later, arm64 and x86_64.
- **macOS compiler:** the system (Xcode or Command Line Tools) clang, when
  two conditions hold:

  - it supports the C++17 that Natron and the plug-ins use: Apple clang 15
    (from Xcode 15 or its Command Line Tools) or later, at the macOS 14.0
    target; the Qt 6 builds also need its C++20;
  - it has no blocking bug that a newer clang fixes.

  A MacPorts clang is used only otherwise. MacPorts builds some of its own
  ports with its own clang, ``-fopenmp`` ones included. That's fine, since
  both link with the same system libc++ and are ABI-compatible. The minimum
  versions, the parts of C++17 that need more, and why our code isn't built
  with MacPorts' clang 22 are in :ref:`maint-macos-compiler`.
- **Windows toolchains:**

  - Natron, openfx-io and openfx-arena are never built with MSVC: they use
    MSYS2 UCRT64, and MSYS2 CLANGARM64 for native ARM64.
  - openfx, openfx-misc (without OSMesa) and openfx-gmic may use MSVC or
    UCRT64 per pull request (one fast C++17 build; openfx-misc adds an MSVC
    one, see `Differences between the repositories`_).
  - The weekly Windows packages of openfx-misc and openfx-gmic use MSVC, for
    x86-64 and Arm64X (or, if Arm64X isn't possible, Arm64EC and AArch64);
    their weekly runs also test an MSYS2 UCRT64 build. openfx's weekly run
    builds with MSVC for x86-64 only, and publishes no package.
  - openfx-supportext uses MSVC per pull request (x64, with its functional
    and regression tests), and MSYS2 UCRT64 in its weekly run.
- **x86-64 baseline:** on x86-64, Natron 2.6 and its plug-ins need an
  x86-64-v2 processor (SSE4.2, POPCNT), on Windows as on Linux. Windows 10
  stays supported.

  - MinGW builds use ``-march=x86-64-v2 -mtune=generic``: in Natron,
    ``CMakeLists.txt``, the package repository's
    ``tools/MINGW-packages/makepkg_natron.conf`` and ``build-plugins.sh``;
    the plug-in repositories' MinGW builds likewise.
  - MSVC builds use ``/arch:SSE4.2``.
  - Linux builds use the default of the Rocky Linux 9 compilers, which is
    x86-64-v2.
  - The packages that come from MSYS2 keep MSYS2's baseline.
  - ARM64 and macOS keep their compilers' defaults.

  The user guide states the requirement and how to check a processor.
- **No COMMERCIAL builds** (``NATRON_LICENSE`` or ``OFX_LICENSE`` set to
  ``COMMERCIAL``) in CI, weekly runs or releases; scripts may keep a manual
  option. COMMERCIAL work is labelled ``commercial`` and ``prio:low``. GPL
  builds never drop their GPLv3 components.

- **No crash reporter in 2.6 releases** (no Breakpad); one comes back only with
  Sentry.

Runner shortages
~~~~~~~~~~~~~~~~

GitHub publishes no availability signal for its hosted runners: its status
page stayed "operational" during a shortage of macOS arm64 runners.

- **Package, SDK, refresh, weekly and release jobs that never got a runner are
  retried on a bounded schedule.** Such a job has the annotation "The job was
  not acquired by Runner of type hosted even after multiple attempts" and ran
  no step. Re-run it with ``gh run rerun <run> --failed`` at 02:00 and 14:00
  UTC, at most 6 times (3 days), and stop as soon as the job runs or its output
  is published. One scheduler per run, never a tight loop.
- **After the sixth failure,** tell the maintainer, who chooses between a
  local build and waiting.
- **This is the only exception to "never re-run a macOS job".**
- **Pull-request runs are not retried:** there, a job that got no runner
  counts as green when Linux passed (see "Green CI" above). The exception
  is a required check on a branch with a merge queue, which doesn't count
  that way: its run's failed jobs are re-run once (see `Merge queue`_).
  That re-run also starts the macOS job, which waits for the Linux and
  Windows builds: it is that job's first run, not a re-run.

.. _maint-weekly-runs:

Weekly runs, build keys and retention
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

These rules hold in every repository: Natron, openfx, openfx-supportext,
openfx-io, openfx-misc, openfx-arena, openfx-gmic and osmesa-install. They
were agreed on 2026-11-30.

- **Status:** Natron follows these rules (its workflows, the
  ``sdk_release.sh`` script and the reusable ``weekly_key.yml`` and
  ``weekly_release.yml``: see :doc:`github-builds`). Each other repository
  switches when it calls them. Until then, it keeps its current weekly runs
  and artifacts:

  - a weekly run is skipped only if the default branch's head is the commit
    that the last scheduled run tested, and never for jobs that build against
    a moving upstream or use a rolling toolchain;
  - openfx-gmic's weekly runs are never skipped;
  - artifacts are kept at least 14 days.
- **When:** scheduled runs are weekly, never nightly.

  - The plug-in repositories and openfx run on Saturday (03:17 UTC), Natron
    on Sunday, so that Natron's weekly packages use Saturday's plug-in
    builds.
  - On top of that come manual runs (``workflow_dispatch``) and pre-release
    and release tags.
  - openfx-misc's weekly workflow keeps its file name, ``nightly.yml``, for
    its artifact and badge links. Its ``smoketest.sh`` keeps its command line
    and environment variables, which SupportExt's pull-request CI uses.
- **What a weekly run covers:** the repository's packages on every platform
  and architecture it ships, its tests on them, and Natron-Tests on the
  packages that Natron-Tests can exercise.
- **Publishing:** packages are published only if their tests passed, and
  always together with their test results. A failed run leaves the previously
  published assets in place.
- **On failure:** the run is red, and its job summary names the failing step
  and test.

  - File (or update) an issue in the repository where the cause is, with
    ``type:bug`` and the run's link, and link it from the repository whose
    weekly broke.
  - Known failures go into Natron-Tests' known-failure lists (`Natron-Tests
    known failures`_).
  - Never re-run a macOS job (except a job that got no runner, see `Runner
    shortages`_).
  - Green is judged as for pull requests (see above).

**The build key.** Every weekly run computes a build key: a SHA-256 over a
sorted list of ``name=value`` lines, one per input. Its inputs:

- the repository's own commit (``self``) and its submodules
  (``submodule.<path>``);
- the SDK and OSMesa keys of the jobs that use them (``sdk.<platform>-<arch>``,
  ``osmesa``);
- pinned libraries that are not in the SDK, with a hash of their patch files,
  and downloaded or patched pinned sources (``lib.<name>``);
- the workflow file and the scripts it runs (``workflow``);
- for Natron, also the commits of the plug-ins it packages, the Windows
  package repository version and the Natron-Tests commit that the published
  results depend on.

The SDK is an input by its pinned id (``sdk.<platform>-<arch>``), which
fixes everything its SDK workflow installed. Rolling package sources are
never inputs (MSYS2 packages, MacPorts binary archives, apt or dnf), and
neither are the hosted runner images: a macOS build selects the SDK's Xcode
by its path, and the other compilers come from the SDK.

- **Pinned jobs skip.** A pinned job is one that builds against a pinned SDK
  (an SDK archive, or a container image by its digest) from pinned sources,
  and installs nothing at run time. It skips its weekly when the key is
  unchanged, that is, equal to the key recorded with the latest published
  weekly of that workflow. A hosted macOS or Windows runner image doesn't
  make a job rolling. The job summary then says "unchanged since <date>
  (<key>)", and the published ``-build-inputs.txt`` lists the inputs.
- **Rolling jobs run every week,** even with an unchanged key, so that drift
  shows up within a week. They are the jobs that still install a toolchain
  at run time (most plug-in jobs today), and the test jobs that stand in for
  a user's machine, which install runtime packages (dnf, apt) or run on the
  latest runner image.

  - A rolling test job still runs on a week whose pinned build skips, on the
    latest published build that matched the key. It catches the operating
    system and library updates that break an existing package without a
    change in Natron.
  - A failure fails the run and gets an issue as usual, and nothing is
    republished.
  - In Natron, the Linux ``package`` job and the macOS DMG builds may skip.
    Their test jobs then test the latest published package of each
    architecture that matched the key. The Windows packages rebuild every
    week until they build against a pinned SDK.
- **Each workflow says which of its jobs are pinned,** in a comment.
- **A manual run or a tag always builds everything.**
- **The key is recorded on every run,** also by jobs that never skip: as
  ``-build-key.txt`` and ``-build-inputs.txt`` next to the published package,
  or, in a repository that publishes nothing (openfx, openfx-supportext,
  osmesa-install's weekly), as a ``weekly-key`` workflow artifact.

**Releases and retention.** These apply only to the repositories that
publish weekly packages or SDKs.

- **Release names:** a repository's dated weekly assets go on its
  ``natron_testing`` rolling pre-release, which a repository without one
  creates under that name. Natron is the exception: its dated assets go on
  ``natron-weekly``, and ``natron_testing`` keeps the stable names.
- **A missing release** is created by the first publication, with its tag
  at the head of the default branch. If that fails, the job stops and prints
  the ``gh release create`` command that creates it by hand, with the same
  title and notes.
- **Dated assets** are named
  ``<Package>-<branch>-<OS>-<arch>-<YYYYMMDD>-<shortsha>.<ext>``, the date
  being the UTC date of the build, for example
  ``Natron-RB-2.6-macOS-arm64-20261206-f5b14d4.dmg``. Each comes with its
  ``.sha256``, ``-build-key.txt``, ``-build-inputs.txt`` and test results.
- **Stable names** (without date or commit, for example
  ``Natron-RB-2.6-Linux-x86_64.tar.xz`` or the plug-in builds that Natron's
  CI downloads) always hold the latest published weekly, and are never
  pruned.
- **Retention:** dated assets older than 30 days (by their upload date) are
  deleted, except the two latest of each platform and architecture, which are
  always kept. The files of one build (its ``.sha256``, key and test results)
  are kept or deleted together.

**SDKs.**

- **Natron's SDKs** (macOS: an archive of ``/opt/local``; Linux: the Rocky
  Linux 9 ``SDK_HOME``; Windows: the MSYS2 package repository zip, and an
  archive of the MSYS2 tree) are published as release assets with their
  ``.sha256``, under the same retention. The exception: an SDK that a line
  of ``tools/sdk-pins.txt`` pins (the file has the lines of every maintained
  branch), or that a release tag's copy of it pins, is never deleted,
  whatever its age. Only the SDK workflows build and update them (see `CI
  and packages`_).
- **The intermediate stage images of the Linux SDK** on GHCR
  (``:<key>-<arch>-stage<N>``) are pruned automatically.

  - Once the SDK workflow has pushed its final images, it deletes its own
    stages, and those that failed or cancelled builds left 2 days ago or
    more.
  - A weekly run deletes what a prune left, at most 200 package versions per
    run.
  - The prune never deletes an SDK image or a manifest that a kept image
    lists, and deletes nothing while another SDK build is queued or running
    (see "The SDK image" in :doc:`github-builds`).
- **A full SDK** is osmesa-install's OSMesa/LLVM archive plus the
  repository's SDK archive (Natron's macOS SDK has OSMesa and LLVM inside).
- **The plug-in repositories:**

  - those with external dynamic dependencies (openfx-io, openfx-arena) build
    against Natron's macOS, Linux and Windows SDKs (on Linux, the SDK archive
    or the matching GHCR image);
  - openfx-gmic's macOS packages build against Natron's macOS SDK and target
    macOS 14.0;
  - openfx and openfx-misc need no SDK;
  - openfx-misc and openfx-gmic build their weekly Windows packages with
    MSVC, and openfx, which publishes none, its weekly Windows builds (for
    their pull requests, see "Windows toolchains" in `CI and packages`_);
  - a plug-in repository publishes its own SDK only for libraries that
    Natron's SDK doesn't have, as an archive of just those prefixes.
- osmesa-install's archives are pinned releases: they follow osmesa-install's
  own release policy and are never pruned.

**One shared script.** The key, the upload, the pruning and the SDK lookup
are done by one script, whose canonical copy is in Natron's
``.github/workflows/``. The other repositories call it through Natron's
reusable workflows, pinned to a commit:

- ``weekly_key.yml`` computes the key and records it (read-only, the
  ``weekly-key`` artifact). A repository that publishes nothing passes no
  ``pattern``, and its key is never "unchanged".
- ``weekly_release.yml`` publishes the ``pkg-*`` artifacts and prunes. It is
  the only job that needs ``contents: write``, and its caller's ``needs``
  lists the test jobs.

They pin a commit of RB-2.6, never one of a pull request (a pull request's
commits can still be rebased or folded before it merges). They bump the pin
when the script changes, as they bump a submodule, and never copy it (see
`Build system: CMake replaces qmake`_).


.. _maint-guidelines-releases:

Releases
--------

Tagging and publishing are described in :doc:`github-builds` (:ref:`its
Releases section <maint-github-releases>`). A stable release also needs
these steps, in several repositories, in this order:

1. **Tag the plug-in repositories** ``Natron-X.Y.Z``, as for a pre-release.
2. **Regenerate Natron's plug-in documentation pages** with
   ``tools/genStaticDocs.sh`` (see :doc:`contributing`), from a build with the
   plug-ins at their ``Natron-X.Y.Z`` tags (the last rc build, if the
   plug-ins haven't changed since), and commit them, so that the Natron tag
   documents the plug-ins it releases.
3. **Tag Natron** ``vX.Y.Z``.
4. **Commit the new baseline** of openfx-misc, openfx-io and openfx-arena, in
   one small pull request per repository, with the release tag fetched.
   Each runs the shared script of its SupportExt submodule, which reads the
   repository's configuration::

       SupportExt/tools/released_versions.py tests/released-versions.json > tests/released-versions.txt

   The script reads the majors from the sources at the ``Natron-X.Y.Z`` tag,
   without building them, and the file starts with a line ``# release
   Natron-X.Y.Z <date>`` that names it.

**The plug-in major check.** A saved project records each node's major, and
a major that no release has shipped can still change in place, so a plug-in
gets at most one new major per release cycle (when it needs one: see "Saved
projects" in `Differences between the repositories`_).

- No plug-in's major may be more than 1 above its highest major in the
  previous release.
- A plug-in that the previous release didn't ship must be at major 1.
- Only the bundles that the release shipped count: a plug-in of a bundle that
  it didn't ship (a test bundle, an optional one) is a new plug-in.

The tests of openfx-misc, openfx-io and openfx-arena check the plug-ins that
their built bundles register against their baseline: openfx-misc in
``.github/tools/smoketest.sh``, openfx-io in the ctest test ``io-majors``,
openfx-arena in ``regression_plugin_majors``. Each violation is printed with
the identifier, the major found and the allowed major, and the check fails.
When the history has a ``Natron-X.Y.Z`` tag newer than the baseline's
``# release`` line, the check also prints a warning, not a failure, that the
baseline must be regenerated; a clone without tags prints nothing.

- openfx-gmic: every plug-in's version is the major.minor of the G'MIC it is
  built with (4.1 for G'MIC 4.1.1, ``GMICVER`` in ``gmic_sources.txt``), so
  only a new G'MIC major is a new plug-in major. Its describe test
  (``.github/workflows/describe_plugins.sh``, which runs
  ``check_versions.sh``) fails on any other version; there is no baseline.
- openfx ships no plug-ins and has no baseline.

Pull requests
-------------

The process, for every pull request, code or documentation:

1. **Open it as a draft.** Drafts run no CI. A reproduction that must run on
   CI on its own goes into a separate draft marked "[do not merge]", which is
   never marked ready.
2. **Two independent reviewers** review the branch locally, and a third
   reconciles (a week-review pull request also gets a fourth, Reviewer D).
   The author fixes the findings locally and the reviewers review
   again, until all say "merge" on the same head (see `Reviews`_).
3. **Rebase if needed, test and push once.**

   - **Rebase** it on the latest base branch (RB-2.6 for Natron, ``master``
     for the openfx repositories) if it conflicts with it. A branch with a
     merge queue needs no other rebase; where there is no queue, step 4 says
     when the merge needs one. Never rebase the RB-2.6 to RB-2.7 forward
     merge.
   - **After a rebase:** if the rebase resolved a conflict, the reviewers
     review the rebased head again. A rebase without conflicts keeps their
     verdicts, which then apply to the rebased head.
   - **Test** the affected code locally on the head to push (see `CI and
     packages`_).
   - **Push once:** all the changes of the review cycle in one push
     (force-push with lease, on the pull request's branch only).
   - **Post the final reconciled review**, which names the pushed sha (see
     `Reviews`_).
   - **Mark it ready.** If the push started a workflow run on the draft
     (skipped), wait until it has finished, then mark the pull request
     ready, which runs CI on the pushed head. Don't start a CI run by hand
     before that.
   - **Check that a real (not skipped) CI run started.** If not, undo
     "ready" and mark it ready once more. *Why: where the draft runs share
     the pull request's concurrency group, a "ready" run started seconds
     after a push is cancelled by the push's skipped draft run. The
     workflows of Natron, openfx, openfx-misc, openfx-io and openfx-arena
     give the draft runs a group of their own (openfx-gmic's don't), and the
     check stays there because a lost run still leaves the draft run's
     skipped checks, which look green.*
   - **Without pull-request CI:** a local-tier pull request, or one without
     CI (see `CI and packages`_), gets the ``ci:skip`` label before it is
     marked ready. Its local tests (and, in the local tier, its Linux run on
     the EC2 hosts) take the place of CI, except for the Windows jobs of a C
     or C++ change. Without a C or C++ change, no real run is expected, and
     the check above doesn't apply. The exception is a base branch with a
     merge queue: there, every pull request needs a run whose ``Changed
     files`` job ran, to report its required checks (see `Merge queue`_).

   If CI fails, the pull request goes back to draft (step 5).
4. **CI passes** (for a local-tier pull request, its local and EC2 results;
   see `CI and packages`_): the maintainer reviews it.

   - **Only after the maintainer's approval** is it merged: an approval that
     names the pull request (or a listed set of them), given by the
     maintainer directly. An approval relayed by someone else doesn't count.
     A condition ("merge when CI passes") is fine, for the pull requests it
     names.
   - **A pull request that changes after the approval** needs the
     reviewers' re-check, not a new approval. The exception is a pull request
     that the merge queue removed: once fixed, it is queued again only on a
     new approval (see `Merge queue`_).
   - **It is merged only when** the reviewers say "merge" on the final head,
     every finding they raised is fixed or answered, CI passes on that head,
     and a red macOS job on it has been read and fixed or explained. A macOS
     job still queued or running doesn't hold it (see `CI and packages`_).
   - **Documentation and SDK pull requests, where there is no merge queue,**
     don't wait for CI. They merge once the reviewers say "merge" and the
     maintainer's approval names them. The run on the base branch after the
     merge catches a breakage, which is repaired at once.
   - **On a base branch with a merge queue,** merging is adding the pull
     request to the queue, which tests it again and merges it,
     documentation and SDK pull requests included (see `Merge queue`_).
     Nothing below about rebases, or about merging one pull request after
     another, applies there.
   - **Where there is no queue,** it must also be rebased on the latest base
     branch, or need no rebase.
   - **It needs no rebase** when GitHub reports it mergeable and none of the
     base's commits since its merge base touches a file of the pull request
     (``git diff --name-only --no-renames $(git merge-base origin/<base>
     HEAD) origin/<base>`` shares no file with it). It then merges as it is,
     without a new CI run. The base branch's run after the merge catches a
     combined breakage, which is repaired at once.
   - **A rebase that touches none of its files** needs no new CI run either.
     It is the special case of the same rule for a pull request that is
     rebased anyway: none of the base's new commits changes a file of the
     pull request (``git diff --name-only --no-renames <old base> <new
     base>`` shares no file with it), so every commit is "=" in ``git
     range-diff``. The push of that rebase may start a run, but the
     reviewers judge green from the run before the rebase (or, for the local
     tier, from the local and EC2 results before it), and the final
     reconciled review says so. The merge doesn't wait for that new run, but
     if it fails before the merge, it counts (step 5).
   - **Approved, green pull requests that share no file** are merged one
     after another in the same way, each as it is (or rebased on the merge
     before it) without a CI re-run. Each still needs the maintainer's
     approval.
   - **Who merges:** only the person coordinating the reviews merges or adds
     to the queue. Other reviewers and authors report the pull request ready
     to merge.
   - **Never enable auto-merge.** The administrator override is used only
     for the approving review that the maintainer's own account can't give
     (GitHub doesn't let an author approve their own pull request), only
     where there is no merge queue. It is never used to bypass a queue, unless
     the maintainer decides to, in an emergency (see `Merge queue`_).
5. **CI fails:** CI is red (a red macOS job alone doesn't count, see `CI and
   packages`_); or, in the local tier, a local or EC2 test fails; or the
   merge queue removes the pull request, except when a Windows job got no
   runner (see `Merge queue`_).


   - Put it back to draft (``gh pr ready N --undo``), and cancel its run if
     it is still going (``gh run cancel <run>``). Going back to draft doesn't
     stop the run. In the workflows where a draft's runs have a concurrency
     group of their own (all but openfx-gmic's), the next push doesn't
     either.
   - Fix it, and go back to step 2.


Merge methods: every merge queue (see `Merge queue`_) merges with a merge
commit, so a pull request's commits land as they are: one commit per issue,
with the review fixes folded in before the push. The CHANGELOG collection
merges the same way, which keeps the commit message that the next collection
reads (see :ref:`maint-changelog`). The forward merge into RB-2.7, which has
no queue, is also a merge commit. The other differences are in `Differences
between the repositories`_.

**Stacked pull requests:** before a merged branch is deleted, retarget the
pull requests stacked on it to the base branch. GitHub closes them otherwise,
and a closed pull request whose branch was rebased can't be reopened.

**Shared submodules** (the plug-ins' ``openfx`` and SupportExt, and
openfx-arena's OpenFX-IO): a change to
one is made in its own repository first, in its own pull request, and the
submodule is then bumped.

**Plug-in and Natron-Tests pull requests that go together:** a plug-in pull
request that changes rendered output merges together with its Natron-Tests
pull request (its new references and its known-failure, xfail or twin
changes).

- The maintainer's approval names both.
- The plug-in pull request merges first (through its queue where it has
  one). The person coordinating the reviews then merges the Natron-Tests one
  at once.
- If the plug-in pull request leaves its queue or goes back to draft, the
  Natron-Tests one waits for it.
- Neither merges while a weekly run of Natron-Tests on that plug-in is
  going, or in the hour before its scheduled start (see `CI and packages`_).

How the plug-in fix is tested with its Natron-Tests pull request:
`Natron-Tests: integration and parity`_. *Why: GitHub has no atomic merge
across repositories, and a weekly run that builds one of the two without the
other fails, as one did when such a pair merged out of step.*

**Fewer pull requests, more issues fixed in each.** Group related fixes (same
area, same files, or the same kind of change) into one pull request, one
commit per issue, each with its test. Open a separate pull request only for
unrelated areas, for a fix that must merge on its own, or for an Engine change.
*Why: each pull request costs a review and CI runs (its own and, on a branch
with a merge queue, its merge group's), and, where there is no queue, a
rebase.*

**Engine changes get their own issue and pull request.** A pull request for a
script or a tool contains only the tool, its installation, documentation and
tests; the Engine and Python API changes it needs go into a separate pull
request, and the tool's pull request is stacked on it. *Why: Engine changes
need a closer review, and must not wait for the tool.*

**Labels:** every pull request carries the labels of the issues it fixes or is
part of, ``prio:`` and ``difficulty:`` included (with several issues, the
highest priority and the hardest difficulty). A pull request without an issue
gets its own ``prio:``, ``difficulty:``, ``type:`` and ``func:`` labels (for
openfx-arena, see `Differences between the repositories`_). When the labels
of its issues change, relabel the pull request.

Merge queue
-----------

Natron's RB-2.6 and the ``master`` branches of openfx, openfx-misc,
openfx-io, openfx-arena and openfx-gmic merge only through a GitHub merge
queue; the other base branches (RB-2.7, openfx-supportext's and
osmesa-install's ``master``) merge as step 4 of `Pull requests`_ describes.
The queue takes the place of the last rebase and of the merge button: it
builds each queued pull request on top of the base branch and of the pull
requests ahead of it (a *merge group*, on a temporary
``gh-readonly-queue/<base>/...`` branch), runs CI on that, and merges it with a
merge commit once the required checks pass. *Why: a pull request is tested on
the code it merges into, without a rebase and a CI re-run by hand for every
change of the base.*

- **The required checks** are at least one Linux and one Windows check:

  - Natron: ``Test ubuntu (required)`` and ``Test windows (required)``, two
    jobs of the Tests workflow that report the result of the Linux and
    Windows build jobs (see :doc:`github-builds`);
  - openfx: ``Linux (required)``, ``Windows (required)`` and ``HostSupport
    virtual functions and the Python bindings`` (see `Differences between
    the repositories`_);
  - openfx-misc: the build jobs ``Build Ubuntu 24.04`` and ``Build Windows
    (MSYS2 UCRT64)``;
  - openfx-io: ``Linux (Ubuntu 26.04)`` and ``Windows (MSYS2 UCRT64)``;
  - openfx-arena: ``build / Linux (Ubuntu 26.04)`` and ``build / Windows
    (MSYS2 UCRT64)``;
  - openfx-gmic: ``Linux (Ubuntu 24.04)`` and ``Windows x64 (MSVC)``.
- **A merge group runs every Linux and Windows job** (two exceptions are
  below), whatever the ``ci:skip`` labels of its pull requests, unless only
  files that no job reads changed. macOS never runs there.

  - On Natron, the two required checks cover every job of a merge group.
  - openfx-misc's Rocky Linux 9 and MSVC jobs and openfx-io's sanitizer
    tests also run there, but don't hold the queue.
  - openfx-gmic's small build without OpenMP and openfx's wheels don't run
    there (see `Differences between the repositories`_).
  - The jobs that don't hold the queue (and macOS) run again on the base
    branch's push run after the merge (openfx's wheels don't), and a red one
    there is repaired at once.
- **A pull request is queued only when** all of these hold:

  - the maintainer's approval names it (step 4 of `Pull requests`_);
  - the reviewers say "merge" on its head;
  - a red macOS job on its head has been read and fixed or explained (one
    still queued or running doesn't hold it, see `CI and packages`_);
  - its required checks are green on that head, from a run whose job that
    selects the builds ran (``Changed files`` on Natron, openfx-misc,
    openfx-io and openfx-arena, ``CI tier (ci:skip label)`` on openfx,
    ``changes`` on openfx-gmic). *Why: a draft run's skipped jobs report
    success under the required names, so a pull request whose "ready" run
    was lost looks green.*

  A pull request whose files no job reads (documentation) is queued too. Its
  builds are skipped and its required checks pass within minutes, but it
  merges in queue order, after the pull requests ahead of it. An SDK pull
  request whose files a job reads runs the Linux and Windows jobs in its
  merge group, like any other.
- **How:** only the person coordinating the reviews queues, with GitHub's
  ``enqueuePullRequest`` GraphQL mutation, giving the reviewed head so that
  no other head is queued::

     gh api graphql -f id=<pull request node id> -f head=<reviewed sha> -f query='
       mutation($id: ID!, $head: GitObjectID!) {
         enqueuePullRequest(input: {pullRequestId: $id, expectedHeadOid: $head}) {
           mergeQueueEntry { position }
         }
       }'

  Never ``gh pr merge``: on such a branch it turns on auto-merge while a
  required check is pending, and with ``--admin`` it merges directly,
  bypassing the queue (with ``--squash`` or ``--rebase``, in another
  method). Never auto-merge.
- **The queue's settings** (repository rules):

  - at most 2 merge groups built at a time (each queued pull request gets its
    own, with the pull requests ahead of it);
  - up to 5 pull requests merged at once;
  - no wait for a group to fill (the rules' 5-minute wait applies only below
    the minimum group size, which is one pull request);
  - a check timeout of 240 minutes (120 on openfx and openfx-misc), after
    which the group is dropped.

  A pull request merges only when its own group passes. Force pushes to the
  branch and its deletion are blocked. The repository administrators can
  bypass the rules; only the maintainer decides to, in an emergency, and
  nobody else ever bypasses the queue.
- **A pull request that the queue removes** (a red required check, a timeout,
  a conflict with the pull requests ahead) goes back to draft. It is fixed
  like a red CI (step 5 of `Pull requests`_); a conflict is fixed by a
  rebase. It is queued again on a new approval, and only once its head has
  changed. When the queue removes a pull request, cancel the merge-group
  runs still going whose ``gh-readonly-queue/`` branch no longer exists.
- **Exception: a group dropped because a required Windows job got no
  runner.** Its pull requests are queued again once, with no change and no
  new approval. If that happens a second time, tell the maintainer.
- **Likewise, a pull request whose own required Windows check failed for
  lack of a runner** can't be queued. Re-run that run's failed jobs once
  (``gh run rerun <run> --failed``), with no change and no new approval,
  and queue it when its required checks are green. If the re-run gets
  no runner either, tell the maintainer.


Commits
-------

- **One logical change per commit,** with a subject "Component: summary" and a
  body that says why.
- **A short comment in the code** for anything non-obvious: why, not what.
- **Tool-assisted work is declared.** A commit or pull request written with the
  help of a code-generation tool carries an ``Assisted-by: TOOL/MODEL``
  trailer, in every repository; in a pull request, the same line ends the
  description, after the ``### CHANGELOG`` section. Apart from that line,
  commits, descriptions, comments and the documentation say nothing about
  the tools or the private exchanges behind them.
- **One identity:** commit, push and post under the same GitHub account, with
  its ``users.noreply.github.com`` address as the commit e-mail. Check
  ``git config user.email`` in the repository and in each submodule you
  commit in.
- **Stage files by name,** never with ``git add -A``, ``git commit -a`` or
  ``git add -f``. Personal files (local notes, editor settings) are listed in
  ``.git/info/exclude``, never in a committed ``.gitignore``, and never
  committed. Before a push, ``git diff --name-only <base>..HEAD`` lists only
  the files the change meant to touch.

Descriptions and the CHANGELOG
------------------------------

- **Write for one maintainer reading it cold.** A pull request description
  (and an issue body, and a review comment) is short and self-contained. It
  gives the problem in terms of what users see, what changes, what was
  tested, and what the maintainer must decide or check.

  - Link issues instead of restating them.
  - No outside context ("as discussed"), no review history and no finding
    ids.
  - Everything else (file:line details, alternatives, full test matrices,
    guideline citations) goes in a collapsed ``<details>`` block.
- **A pull request that fixes several issues** has one "Fixes #a, #b, #c" line
  and a short section per issue. A reference to another repository's issue,
  pull request or commit is a full URL.
- **Public text never names a reference host,** in every repository.

  - Pull requests, issues, issue and review comments, and commit messages
    say "the reference host" (or "the reference hosts") or describe its
    behaviour, never its name.
  - The documentation and code comments may name it where readers need it,
    such as the user guide's :doc:`transition page
    <../guide/getstarted-transition-nuke>` for users coming from it. They
    never name it in text about the parity checks, their results or the
    decisions based on them (see also the reference-host checks in `Shared
    build machine`_).
  - Paths and file names that contain a name (``parity/nuke/``,
    ``parity/resolve/``, ``tests/nuke/``), lists of products and OFX API
    strings (such as ``setPluginHostPath("Nuke")``) stay as they are.
- **The documentation never cites issues or pull requests** (decided
  2026-12-03, extended 2026-12-04).

  - **Where:** no ``#NNNN``, ``<repository>#N`` or issue or pull-request
    link, of any repository, in ``Documentation/``, or in the user-facing
    files at the root of each repository that this guide covers (README,
    ``INSTALL*``, CONTRIBUTING, BUGS, and Natron's
    ``OpenColorIO-Configs-README.md``).
  - **What stays:** links to the issue tracker itself, releases,
    documentation pages and external projects.
  - **Not covered:** the changelog, the code of conduct, the maintainer
    notes under ``tools/``, and openfx-misc's ``README-hosts.txt`` (a
    maintainer note whose entries cite their sources, issues and pull
    requests included).
  - **What is true now:** the documentation says what is true now,
    re-checked against the code, and what is known not to work. Never "not
    re-audited" or "to be re-checked": re-check instead.
  - Issue numbers go in commits, pull request descriptions and issues.

  *Why: the linked issues close and the text goes stale.*
- **Pull requests don't edit the changelog file** (``CHANGELOG.md``, or
  openfx-arena's ``ChangeLog.md``).

  - The description ends with a ``### CHANGELOG`` section: its lines, each
    under its target heading (``New features``, ``Changes``, …), or
    ``none``.
  - A script collects the lines of the pull requests merged since the last
    collection into ``CHANGELOG.md``, in one commit, weekly and always
    before a pre-release tag. Each collection regroups and rewrites the
    changelog for users.

  *Why: every pull request that edited CHANGELOG.md conflicted with all the
  others.* The format and the procedure are in :ref:`maint-changelog`.

.. _maint-writing-documents:

Writing documents
-----------------

An article is longer than a description, and it is read in a different way:
someone opens it weeks later to learn how a part of Natron works, or to decide
what to do next, without anyone at hand to explain it. This section is about
those texts, called *articles* here: a new page of the guides under
``Documentation/`` (the User Guide, the Developers Guide and this Maintainer
Guide), or a whole new section of a guide made of several pages, a design
document, or the long-form body of an issue, such as a survey or a design
proposal. The rule applies to new articles only: the existing pages of the
guides keep their shape, and are not converted, not even when they are
rewritten. Pull request descriptions, short issues and review comments keep
the rule of the previous section.

**An article is written for a human reader, and opens in three steps.** First
comes a TL;DR: one to three sentences that give the answer, the decision or
the state of things. A larger summary follows, a few paragraphs that give the
main points, the conclusions and what the reader may have to decide, so that a
reader who stops there knows enough. Then an introduction presents the
organization of the article: which sections come, in what order, and what
each one is for. Only then do the sections themselves begin. In a page of a
guide whose title already says everything, the TL;DR and the summary can be
a single short paragraph, but the introduction still says how the page is
organized.

**The text flows, and needs no outside context.** Each sentence follows from
the one before it, each paragraph from the previous paragraph, and each
section opens by saying how it follows from the last one, so that the
article reads as an argument rather than as a list of notes. Write full
sentences, and keep bullet lists for items that really are parallel (steps,
options, files). A reader who has only the article understands it: every
term is defined or linked where it first appears, every source is a link, and
nothing refers to a conversation, a meeting or a private note ("as
discussed", "the usual fix").

**Math is KaTeX, diagrams are Mermaid.** In the documentation, write math in
LaTeX with the ``:math:`` role inline and the ``.. math::`` directive for a
display, and draw diagrams and graphs with the ``mermaid`` directive, never
as image files; :ref:`maint-math` and :ref:`maint-diagrams` show how to
write them, and how they are rendered. In an issue body, GitHub renders
``$…$`` and fenced ``math`` blocks for math, and fenced ``mermaid`` blocks for
diagrams.

An article therefore has this shape (here in reStructuredText; an issue body
uses the same headings in Markdown)::

    Merging two images
    ==================

    **TL;DR:** the Merge node puts image A over image B; with
    premultiplied colors, the "over" operation is a single
    weighted sum.

    The summary, a few paragraphs: what "over" computes, why the
    inputs must be premultiplied, and what goes wrong when they
    are not.

    This page first shows how the inputs reach the node, then
    derives the formula, and last lists the common mistakes.

    The inputs
    ----------

    The first section, which the next one builds on: two inputs,
    and an output.

    .. mermaid::
       :alt: Images A and B go into the Merge node, which outputs A over B.

       flowchart LR
           A["image A"] --> Merge
           B["image B"] --> Merge
           Merge --> Out["A over B"]

    The formula
    -----------

    Each output pixel combines the two inputs above in one sum,
    where :math:`\alpha_A` is the opacity of A:

    .. math::

       c_{\mathrm{out}} = c_A + (1 - \alpha_A)\, c_B

    Common mistakes
    ---------------

    The last section, which follows from the formula: what happens
    when an input is not premultiplied.

*Why: these articles are read cold, long after they are written, by people
who were not there; a reader who gets the conclusion first, then the map of
the article, finds what they need and follows the rest.*

Reviews
-------

- **The review cycle runs locally.** Reviewers review the branch
  independently, read-only in a separate worktree, and write their findings
  (a verdict line "Reviewer A, round N, at <sha>: merge / merge after fixes /
  changes needed", then each finding with file:line and the guideline links)
  in local review files, one per reviewer and round, not on GitHub. The
  author fixes locally and answers each finding with the commit that fixes
  it, or the reason it stays as is.
  *Why: posting every round on GitHub hits GitHub's limits on new comments and
  buries the maintainer in notifications.*
- **Reconcile after each round.** Each reviewer then reads the other
  reviewers' findings and the author's answers, says briefly whether they
  agree, disagree (with a reason) or have something to add, and may change
  their verdict. The cycle ends when every reviewer, Reviewer C included, says
  "merge" on the same head.
- **Every fix is reviewed.** Every fix commit, including small follow-ups made
  after the reviewers' last verdict, is reviewed by Reviewers A and B, and a
  third reviewer, Reviewer C, then reconciles: reads the other reviewers'
  findings and the author's answers, checks each fix and gives the final
  verdict. A pull request is never marked ready on a head that its reviewers
  have not reviewed (a rebase without conflicts excepted). A re-review reads
  the new commits and the answers; the reviewers don't rebuild for it.
- **One push, one comment per cycle.** All the changes of a cycle go up in one
  push. The cycle ends with one pull-request comment titled **"Final
  reconciled review at <sha>"** (the pushed sha).

  - **Its content:** one line per reviewer with its final verdict and the sha
    it reviewed; the findings fixed (with their commits) and declined (with
    the reason); and the maintainer's open decisions (in a short
    ``<details>`` at most).
  - **Its form:** a plain comment, or a review with state *Comment* (never
    Approve or Request changes) when it needs line comments. Line comments
    go only where a reader of the code needs one (an open decision, a
    declined finding).
  - **Nothing else is posted,** apart from the answers in existing threads
    (see Threads below): no per-round reviews, no "agreed" replies.
  - **Who posts:** only the person coordinating the reviews, one post at a
    time and at least 10 seconds apart. When GitHub refuses a post (its rate
    limit), retry a few times, spaced out, then tell the maintainer.
  - **When:** every pull request gets this comment before it is marked
    ready. A later cycle (after CI or the maintainer's review) ends the same
    way.
- **Threads:** the author resolves a thread answered with its fixing commit; a
  **declined** finding stays open, for the reviewer or the maintainer to
  resolve. Before posting a line comment, read the existing ones and reply in
  the existing thread instead of duplicating it. Answer the maintainer's and
  external comments once, all together, with the cycle's push. When a
  reviewer finds a fix incomplete, its thread is reopened with the next
  cycle's post.
- **Found bugs are fixed, not filed.** A bug that a pull request or its
  review finds on the way (a pre-existing bug, a finding that is a bug) is
  fixed in the same pull request, in its own commit with its test, so that
  solving issues creates no new ones. Where `Pull requests`_ asks for a
  separate pull request (an Engine change, a shared submodule), the fix goes
  into a pull request that this one is stacked on or bumps. Only what the
  pull request can't resolve becomes an issue: an upstream bug, drafted as
  described under `Issues`_, or a choice that only the maintainer makes,
  labelled ``decision-needed``; the final reconciled review links it.
- **Weekly code review, after the weekly runs,** in every repository.

  - **When:** it starts on Sundays at 07:43 (Paris time) and waits until the
    repository's weekly runs have finished, polling at most every 15
    minutes, until 15:00 at the latest. Past that, it reviews without the
    late run and says so. It doesn't disturb the weekly runs.
  - **The range:** every commit on the default branch since the last weekly
    review, up to the commit that the weekly built. The last reviewed commit
    is in the latest comment of the repository's open ``week-review`` issue.
  - **The results as well as the code:** failures, skips and expected
    failures with their reasons, warnings, runtimes that look wrong, and
    golden and benchmark changes, each traced to its commit.
  - **What it looks for:** duplication, documentation, clarity,
    over-engineering and organization, and the bugs found on the way.
  - **The result:** week-review draft pull requests, reviewed by Reviewers
    A, B and C and a fourth independent reviewer, Reviewer D (see below); an
    issue for each weekly failure, in the repository where its cause is; and
    a comment on the ``week-review`` issue with the range, the weekly runs,
    the pull requests and the last reviewed commit.
- **Every week-review pull request gets a Reviewer D,** in every
  repository, besides Reviewers A, B and C. Reviewer D reviews independently
  first, then reads the other reviewers' files and adds its reconcile notes,
  like the others; the pull request is marked ready only after Reviewer D
  says "merge" on its head. *Why: a week-review pull request cleans up a
  whole week of code, so one more independent reading is worth its cost.*
- **On week-review pull requests, Reviewer C also reviews correctness.** A
  week-review pull request is a cleanup from reviewing a past period's code
  (duplication, over-engineering, clarity, readability), with the bugs found
  on the way. There, Reviewer C does a correctness review, commit by
  commit, after reading the other reviews:

  - every refactor keeps the behaviour exactly (arguments, defaults, edge
    cases, which copy won where copies had drifted, errors, side effects,
    threads and locks, call order) and the numbers within a few ulp (see
    `Code (plug-ins)`_), each bug fix is right and complete, no test is
    weakened, and API, ABI, serialization and build configuration stay
    compatible;
  - each finding gives file:line, the old and the new behaviour, a failing
    scenario and a severity (bug, risk or nit), under a summary "Reviewer C
    (correctness), round N, at <sha>: …";
  - on a pull request that is already merged: a comment, and the real bugs
    become a fix pull request.

  The maintainer may also ask for this correctness review on any other pull
  request.
- **External pull requests are reviewed the same way; an issue gets two
  independent reviewers.**

  - For an issue, they answer: is the bug real and reproduced, what is the
    root cause, what is its priority, and does it block a release.
  - For an external pull request or an issue, the combined findings go to
    the contributor as one concise comment (for a pull request, the final
    reconciled review), posted once the maintainer approves it.
  - A pull request that needs changes goes back to draft until it is
    updated.
- **A push to an external pull request thanks its contributor.**
  Every push to a pull request from an external contributor comes with a
  warm comment for them.

  - It thanks them for what they contributed.
  - It says what was removed or rewritten and why, grouped by reason (a
    project rule, a bug, the OpenFX specification, a reference-host defect
    that is not copied, restructured tests or documentation).
  - It says what stays as they wrote it, and what would be welcome from them
    next.
  - It opens the cycle's final reconciled review or goes just before it, and
    is posted once the maintainer approves its text.


Issues
------

- **Every open issue has one** ``prio:{high,normal,low}`` **and one**
  ``difficulty:{easy,medium,hard}`` **label**, each set balanced to about a third
  of the open issues. Priority follows the impact on users: crashes, data
  loss, wrong output and hangs first, then broken features, release needs,
  performance, documentation and cleanup. Release blockers (milestone 2.6) are
  always ``prio:high``; COMMERCIAL-build issues are ``prio:low``.
- **Difficulty is the work for a fix and its regression test:** ``easy``, a
  small, local, low-risk change; ``medium``, a few functions or a new test
  setup; ``hard``, a redesign, a change across several plug-ins or in
  openfx or SupportExt, a new major version of a plug-in, an unclear root
  cause, or a dependency on an upstream fix.
- **Priorities the maintainer set explicitly stay;** a triage lists the ones
  that look wrong instead of changing them. A new issue gets its two labels
  when it is filed.
- **Work by descending priority.** Triage all open issues again (both labels)
  whenever ``prio:high`` (the important ones) or ``difficulty:easy`` (the
  low-hanging fruit) becomes empty. Triage changes labels only.
- **Upstream bugs** are drafted first in an issue labelled ``upstream`` and
  ``prio:low``, with a minimal reproduction (openfx-gmic: a ``gmic`` command
  line), and filed upstream only with the maintainer's agreement. openfx-io
  files nothing upstream before the 2.6 release.
- **A question gets the** ``question`` **label, a choice the**
  ``decision-needed`` **label.** ``question`` is for an issue that needs
  something found out before any code change (why a behaviour happens, how
  to test it), which anyone can answer. ``decision-needed`` is for a choice
  that only the maintainer makes (whether a behaviour should change, which
  option to take). An issue carries one of the two at a time: once the
  facts are in and only the choice is left, ``question`` gives way to
  ``decision-needed``.
- **Deferred and queued work goes into an issue,** as a checklist, never only
  into a local file. *Why: others see it, and it outlives the machine.*
- **The labels are the triage:** Natron's open issues by priority are the
  `prio:high <https://github.com/NatronGitHub/Natron/issues?q=is%3Aissue+is%3Aopen+label%3Aprio%3Ahigh>`__,
  `prio:normal <https://github.com/NatronGitHub/Natron/issues?q=is%3Aissue+is%3Aopen+label%3Aprio%3Anormal>`__
  and `prio:low <https://github.com/NatronGitHub/Natron/issues?q=is%3Aissue+is%3Aopen+label%3Aprio%3Alow>`__
  queries.

Tests
-----

These rules apply to the unit and script tests of every repository (Natron's
``Tests/``, the plug-in test suites), not to Natron-Tests' render comparisons.

- **Two kinds of test.** A *functional* test checks a contract: the OFX
  specification, an API, a command line, a file format. A *regression* test
  reproduces one past bug and names its issue or pull request; it stays as long
  as the bug could come back. A regression test for an upstream bug worked
  around by a local patch names the upstream issue and the patch, and goes
  away with the patch once an upstream release has the fix.
- **Separate directories,** not labels or names: ``functional/`` and
  ``regression/`` under each test suite, both picked up by the build.

  - Shared harness code (helpers, harness programs, test plug-ins, sample
    generators) is not a test: it stays at the suite root or in ``common/``.
  - Script- and data-driven suites split their case files, not their driver.
  - Natron: ``Tests/functional/`` and ``Tests/regression/`` (each with
    ``gui/`` for the Python GUI drivers), ``Tests/common/`` and
    ``Tests/plugins/``. They don't exist yet: today all tests are in
    ``Tests/`` and ``Tests/gui/``. The ``TestsFunctional`` and
    ``TestsRegression`` programs are linked from one object library, and
    special programs (the cache tests, software OpenGL) keep their own
    binaries.
- **Every bug fix comes with a regression test** that fails without the fix
  and passes with it, in the same commit (fixes of the tests themselves and of
  build warnings excepted). When a bug can't be tested
  automatically (e.g. it needs hardware that CI lacks), the pull request says
  why and how it was checked.
- **Every test says what it checks and why,** in a docstring or comment with
  a link (issue, pull request or specification section).
- **One test per behaviour.** Tests of the same code path with the same kind
  of input are one parameterised or table-driven test, and each case id says
  what it covers.
- **Remove a test only** if the code or API it tests is gone, if the bug class
  can't happen any more (say what prevents it), or if another test covers the
  same behaviour (name it, by id or file:line, and its assertion). "It never
  failed" is not a reason; when unsure, keep the test.
- **Never weaken a test:** no looser assertions, new skips or expected
  failures, or longer timeouts. Tracked expected failures stay strict (a
  known reference-host difference also gets its passing twin:
  `Reference host: its features, not its bugs`_).
- **A pull request that removes, fuses or moves tests** lists each one with
  its reason and the test that covers it now, with the test counts and run
  time before and after. The line and branch coverage of ``Engine/`` and
  ``Gui/`` must not drop.
- **A test checks what it claims.** If its name or comment promises more than
  it checks (a "bold text renders bold" test that only checks that a frame was
  written), add the real check. A check that can't fail (an expected output
  that accepts anything) is tightened, or removed and listed like a removed
  test, with the check that replaces it.
- **No coverage-only tests.** A test checks behaviour that matters (a
  contract or a past bug); a test written only to raise the coverage figure,
  with no meaningful assertion, isn't added.
- **Third-party samples stay out of the repository** (openfx-arena's
  exception: `Differences between the repositories`_). A test that needs a
  file from another project downloads it, with a hash check, from the
  repository's "test assets" GitHub release. The release notes give its
  provenance: source repository URL, path, commit, SHA-256, licence and
  notice. A sample whose licence doesn't allow redistribution isn't used.
- **Tests are built and run through CMake and ctest,** never from hand-written
  Makefiles (openfx's exceptions: `Differences between the repositories`_).
- **Every CI configuration that runs tests runs the full set,** the weekly-only
  ones (Debug, Qt 6, other compilers) included. Only tests that need what the
  runner lacks are left out (the GUI tests where there is no display), and the
  configuration says which and why. The exception: an opt-in test that needs a
  download runs in the weekly and manual runs only (decided 2026-12-04).
- **Contracts are never "trivial":** every public call of Natron's Python API
  stays tested, old ``.ntp`` and ``.py`` projects keep loading (including each
  ``BOOST_CLASS_VERSION`` path), and NatronRenderer's options and exit statuses
  stay covered.
- **CI:** a failure shows whether it is functional or regression (two
  ``ctest`` steps in Natron, no extra job); both must pass to merge.

.. _maint-guidelines-natron-tests:

Natron-Tests: integration and parity
------------------------------------

- **Three suites:**

  - ``integration/`` has Natron's render tests (``runTests.sh``, run from
    that directory) and their known-failure lists
    (``integration/known_failures/``, see `Natron-Tests known failures`_).
    CI runs it on every package. The parity checks against stored
    reference-host renders (the Roto ones) stay there, where CI runs them.
  - ``parity/`` has the comparisons with reference hosts that run through
    Natron, which run locally: ``parity/nuke/`` and ``parity/resolve/``, and
    ``parity/natron/``, the tools that read Natron projects or run Natron.
    Every parity test that runs through Natron (one that renders with
    NatronRenderer or reads a ``.ntp`` project), a plug-in's included, goes
    here, under the directory of its reference host.
  - ``plugins/<repository>/`` has the other tests of an OpenFX plug-in
    repository's plug-ins that run through Natron, each directory with its
    own ``run_tests.sh``.
- **A plug-in repository's Natron tests live in Natron-Tests, and Natron's
  CI runs them.**

  - Every test of an openfx* repository that runs NatronRenderer or Natron,
    uses Natron's Python API or reads a ``.ntp`` project goes in
    Natron-Tests: ``plugins/<repository>/``, or ``parity/`` for a parity
    test.
  - The plug-in repositories' CI doesn't run them, and doesn't download
    Natron for them.
  - Natron's package workflows run every ``plugins/*/run_tests.sh`` after
    the integration suite, on each package's Natron and the plug-ins bundled
    with it, on every weekly run, release and manual dispatch. A skipped
    test or a plug-in missing from the package fails the package.
  - The weekly runs are the safety net: a failure there gets an issue where
    its cause is.

  *Why: the tests check the plug-ins that users get, in the Natron they get
  them with, and a plug-in's CI needs no Natron build.*
- **A plug-in fix that needs a Natron test is tested locally before the
  push.**

  - Run its Natron-Tests suite, ``plugins/<repository>/``, against the pull
    request's build of the plug-in, with and without the fix, and give both
    results in the final reconciled review (see `Reviews`_).
  - The Natron-Tests test lands in a Natron-Tests pull request of its own,
    linked from that review.
  - A plug-in change that changes what an existing Natron test checks
    updates that test in a Natron-Tests pull request.
  - When the plug-in change alters rendered output, either one merges
    together with the plug-in pull request, as `Pull requests`_ says under
    "Plug-in and Natron-Tests pull requests that go together".

  *Why: no CI runs the test before the next weekly run, so the local run is
  the only check that the test fails without the fix and passes with it.*
- **A plug-in repository keeps only the parity tests that run without
  Natron,** on the reference host itself or on the small OpenFX hosts
  (hostDemo, the Python host): openfx-misc and openfx-io in
  ``tests/nuke/``. *Why: a plug-in change and the update of its expected
  failures and twins land in one pull request, and plug-in code never
  depends on Natron or Natron-Tests.*
- **Only Natron-independent parity tools go in SupportExt.**

  - **What its** ``parity/`` **has:** ``nk.py`` (the writer of
    reference-host scripts, with its converters of the OFX plug-ins),
    ``refhost_diff.py`` (the reference-host side of a node-by-node
    comparison), the tiles for images too large for the reference host, its
    copy of an OCIO configuration, and SeNoise's histogram.
  - **What they don't use:** no Natron binary, no Natron Python API, no
    ``.ntp`` format, no Natron node names, paths or environment variables.
    Natron's built-in nodes register their converters through the context
    that ``nk.py`` is given.
  - **Who calls them:** the plug-in repositories, through their
    ``SupportExt`` submodule (``SupportExt/parity/``).
  - **The Natron layer** (reading Natron projects and their ``.ntp`` dumps,
    ``make_nk.py``, ``node_diff.py``, rendering with NatronRenderer) stays
    in Natron-Tests' ``parity/natron/``. It imports the SupportExt tools
    through Natron-Tests' own ``SupportExt`` submodule, pinned to the commit
    that its reference-host scripts were made with.
  - **The direction:** Natron-Tests depends on SupportExt, never the
    reverse.
  - **A tool change** that changes a generated script or a measured
    difference bumps the submodule together with the regenerated files.
- **Parity cases** use the node that the menu creates, and each documented
  difference has a self-contained note. Known differences follow
  :ref:`maint-reference-host-parity`. Details: Natron-Tests'
  ``parity/README.md``.

Natron-Tests known failures
---------------------------

- **Most known failures go in the common list**; a platform or architecture
  list only gets a test that a run shows passing elsewhere. *Why: known
  failures should hardly differ between platforms; when they do, that points
  at a real bug.*
- **Every entry cites an open Natron issue**, and a known failure that passes
  fails the run. How the lists work: :doc:`github-builds`, "Natron-Tests".

macOS: MacPorts and INSTALL_MACOS.md
------------------------------------

- **MacPorts, never Homebrew**, for every macOS build: a Homebrew tool on the
  ``PATH`` silently pulls in Homebrew headers and libraries.

  - On a Mac that also has Homebrew, run every build, configure or ``port``
    command in a shell set up for MacPorts: ``export
    PATH=/opt/local/bin:/opt/local/sbin:/usr/bin:/bin:/usr/sbin:/sbin; unset
    HOMEBREW_PREFIX HOMEBREW_CELLAR HOMEBREW_REPOSITORY``. After that,
    ``which pkg-config`` prints ``/opt/local/bin/pkg-config``.
  - Run ``gh`` and ``git push`` from another shell.
- **Keep the overlay's three files consistent on every Portfile change**
  (``tools/MacPorts``):

  - ``Portfile``: what MacPorts uses;
  - ``Portfile.orig``: the upstream Portfile it is based on;
  - ``Portfile.patch``: Natron's changes, ``diff -u Portfile.orig
    Portfile``.

  Overlay-only ports have only a ``Portfile``. Pinned ports (with a
  ``PINNED`` file) keep their own ``Portfile``, while ``Portfile.orig``
  follows upstream. Then run ``./sync.sh`` and check ``Ports failed: 0``.
  *Why:* so that ``check.sh`` prints upgrade commands that work. See
  :doc:`build-macos`.
- **INSTALL_MACOS.md is the single from-scratch macOS reference.** Update it in
  the same pull request whenever a change affects the install (ports or
  variants, pins, compiler, OSMesa/LLVM, Python/Qt, build commands), or when
  running the steps shows a missing, wrong or out-of-order step, and keep
  ``tools/tart/provision.sh`` consistent with it.

Shared build machine
--------------------

These rules hold on any machine that several people or jobs build on at the
same time, such as the maintainer's macOS build Mac and the two shared Linux
hosts on EC2.

- **Builds and tests that don't need macOS go to the EC2 Linux hosts** when
  one of them is free (no other job on it, see below): ``ec2-small`` (4
  cores) or ``ec2-med`` (8 cores). The Mac takes them only when both are
  busy; reference-host checks stay on the Mac.
- **The EC2 hosts are shared with other projects.** Check them first
  (``tmux ls``, ``uptime`` and ``nvidia-smi``), run each job with ``nice
  19`` in a tmux session named ``<session name>-<label>``, so that
  ``tmux ls`` shows whose it is, and build through ccache where it is
  installed (``ec2-med``): ``-DCMAKE_C_COMPILER_LAUNCHER=ccache
  -DCMAKE_CXX_COMPILER_LAUNCHER=ccache``.
- **Heavy jobs take a build slot** on the Mac.

  - Every configure, build, long test run or SDK build takes one of the two
    slots of the machine's build-slot script, and releases it when it ends.
    Each builds with ``-j4`` at most.
  - A job takes a slot only while the 1-minute load average is below 40, at
    least 20% of the memory is free, and the disk has at least 30 GB free
    (50 GB for the second slot). Otherwise it waits.
  - A job holds a slot for 60 minutes at most. Past that, the script frees
    its slot for the next job, so split a longer job into steps that each
    take the slot again (``build-slot.sh status`` flags the holders past 45
    minutes).
  - The container SDK image build may run beside the two slots.

  *Why: overload has crashed the machine, and every job on it, twice.*
- **Reuse a pull request's build tree.** Its later review rounds build
  incrementally in the same worktree and build directory, instead of a new
  one each time.
- **Every slot job shows its session.** ``build-slot.sh status`` shows each
  job that holds or waits for a slot with its label and the session it
  belongs to, recorded when the job asks for a slot. A detached job started
  with a cleared environment (``env -i``) sets
  ``BUILD_SLOT_SESSION=<session name>``; otherwise status shows ``?`` for it.
  *Why: when the slots are busy for hours, everyone must be able to see whose
  jobs hold them.*
- **One heavy job without a slot per session.** Besides the slots and the
  container SDK image build, each session may run one heavy job that takes no
  slot at a time: a reference-host render, a virtual machine, or a single test
  under the debugger. *Why: these jobs use several cores each, and several of
  them at once overloaded the machine while the build slots were idle.*
- **Installs are the owner's.** Only the machine's owner uses ``sudo`` and
  installs or upgrades the ports (see ``INSTALL_MACOS.md``); a job that needs
  a missing port stops and asks.
- **Build and run under** ``/tmp``: build trees and test binaries go into the
  shared scratch directory under ``/tmp``, one ``mktemp -d`` directory per
  job or pull request, never into ``~/Documents`` or a worktree there.
  *Why: macOS asks for the privacy (TCC) permission of every new binary that
  touches* ``~/Documents``.
- **Clean only your own scratch entries,** and only those untouched for 12
  hours, not open by any process, and holding no uncommitted or unpushed git
  work. Never delete the whole scratch directory, and never touch the
  uncommitted files of a main checkout. Scratch work is lost on reboot, and
  macOS deletes the ``/tmp`` files unused for about three days: push
  work-in-progress branches early.
- **Shared tools live outside** ``/tmp``: the shared scripts (the build slot,
  the GUI idle check, the reference-host wrapper) and the long-lived inputs
  that many builds use (GoogleTest, OCIO configs) are in one tools directory
  outside every repository, linked from the scratch directory, so that they
  survive reboots and the ``/tmp`` cleanup.
- **Run Natron binaries under the lldb wrapper** (``Tests/gui/natron-lldb.sh``,
  see :doc:`contributing`): Natron, ``NatronRenderer``, ``Tests``, the OpenFX
  hosts and test programs, each under ``timeout -s TERM`` (never ``SIGKILL``),
  and check their exit statuses. *Why: a crash then prints the backtraces of
  all threads, instead of opening the macOS crash dialog.*
- **GUI applications** (Natron, other hosts) are launched only with the
  agreement of the person at the machine, or after 5 minutes without
  keyboard or mouse input (the idle-check script). Headless runs
  (``NatronRenderer`` with its input from ``/dev/null``, ``Tests``,
  ``hostDemo``) are always fine. *Why: a GUI window takes the focus from
  whoever is typing.*
- **Reference-host checks:** when a decision depends on what the reference
  host does, run it through the fixed wrapper script.

  - The run is headless by default, in the host's safe mode (no third-party
    plug-ins), with an empty home directory and a timeout.
  - A GUI run (for screenshots) needs the maintainer's agreement, like any
    GUI launch above.
  - It takes no build slot, but waits while the 1-minute load average is
    above 30, a lower limit than the build slots' 40.
  - The non-commercial reference host refuses third-party OpenFX plug-ins,
    so only its built-in nodes can be compared.
  - Public text about these checks, their results or a decision based on
    them (issues, pull requests, comments, the documentation) never names
    the reference host (see `Descriptions and the CHANGELOG`_).


Differences between the repositories
------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 25 75

   * - Topic
     - Difference
   * - Base branch
     - Natron: RB-2.6 (RB-2.7 for Qt 6-only work). The openfx repositories:
       ``master``.
   * - Windows and weekly runs
     - See `CI and packages`_.
   * - Pull-request builds
     - Besides macOS 15 arm64, which waits only for the first Linux and
       Windows builds of each line, not for the jobs added to them:

       - openfx: Ubuntu 24.04 and MSYS2 UCRT64, plus the ``ofxhost`` wheels
         (Linux, Windows, then macOS) when a pull request changes the
         workflow that builds them or its scripts;
       - openfx-misc: Ubuntu 24.04 and MSYS2 UCRT64, plus two full builds:
         Rocky Linux 9 (the testing bundles that Natron's CI uses) and MSVC
         Arm64X (built, not loaded);
       - openfx-io: Ubuntu 26.04 and MSYS2 UCRT64, plus the sanitizer tests
         on Ubuntu 26.04;
       - openfx-arena: Ubuntu 26.04 and MSYS2 UCRT64;
       - openfx-gmic: Ubuntu 24.04 and MSVC x64, plus a small Ubuntu 24.04
         build of the G'MIC interpreter alone, without OpenMP;
       - openfx-supportext: Ubuntu 24.04 and MSVC x64, plus the functional
         tests on Linux arm64 and small checks (the MSVC setup on Windows
         arm64, the CUDA kernels, the Python tools, and the regeneration of
         the OpenGL loader when a pull request changes it).
   * - Merge method
     - Every merge queue (Natron's RB-2.6 and the ``master`` branches of
       openfx, openfx-misc, openfx-io, openfx-arena and openfx-gmic) merges
       with a merge commit, one commit per issue (see `Merge queue`_).
       openfx: upstream OpenFX is also merged in regularly, with a real merge
       commit.
   * - CHANGELOG
     - Every pull request has a ``### CHANGELOG`` section. Natron's collection
       also reads those of the plug-in repositories (see
       :ref:`maint-changelog`). openfx-gmic's ``CHANGELOG.md`` and
       openfx-arena's ``ChangeLog.md`` are updated when a pre-release is
       tagged, with the lines collected from their pull requests; pull
       requests don't edit them. openfx-io, openfx-misc and openfx-supportext
       have no changelog file.
   * - Draft CI
     - openfx runs its bindings-sync check on drafts: a change to a virtual
       function of ``HostSupport/include`` updates the Python adapters of
       ``HostSupport/python/src``, or says why not in a ``Bindings:`` line.
   * - Saved projects
     - The plug-ins: a plug-in gets a new **major** version only if its
       current major shipped in the previous release (Natron 2.5.0 today),
       and the change does one of these:

       - it is incompatible (a project saved with it could no longer be
         loaded: a parameter removed, renamed or retyped, choice options
         reordered) and the behaviour differs;
       - it changes the default of a parameter, or a legitimate behaviour
         that saved projects rely on. Natron saves only the values that
         differ from the defaults, so an old project that never touched that
         parameter would render differently.

       The old major then stays registered and unchanged (openfx-arena: each
       version is a distinct factory class).

       A compatible addition (a new parameter whose default keeps the old
       behaviour, new choice options at the end) gets a **minor** bump, and
       so does a plain bug fix, even when it changes renders. New choice
       options go at the end: the reference hosts restore a choice by its
       index, Natron by its option id.

       openfx-gmic is the exception: its plug-in version is G'MIC's
       major.minor (see `Releases`_).

       openfx-supportext: a fix that changes plausible output of projects
       saved by an official release keeps the old behaviour behind a flag
       that the plug-in enables for its old version (crash, NaN and garbage
       fixes excepted).

       Library upgrades in 2.6 (e.g. ImageMagick 7, a new G'MIC) may change
       the output; old results need Natron 2.5.

   * - C++ standard
     - openfx Support and HostSupport, and openfx-supportext: C++17 minimum;
       their users build them as C++17 to C++23. openfx's ``include/`` headers
       stay pure C, and the source compatibility of the code that uses openfx
       is kept.
   * - Descriptions
     - openfx: a ``### Spec conformance`` section (see `OpenFX specification
       and ABI`_).
   * - Labels
     - openfx-arena: ``type:`` and ``area:`` labels, no ``func:``.
   * - Tests
     - openfx: its tests run under ctest, with functional/regression and
       backend labels. Only what can't run under ctest stays outside: the
       pip-installed ofxh of ``extended.yml`` (no CMake test tree), the
       Makefile build's ``make-build-test.sh`` (no ctest) and Windows'
       ``openglRenderChecks`` on Mesa (run from the runner's Mesa folder).
       openfx-arena keeps its third-party test
       samples (the ReadCDR ``.cdr`` file) in git, with their licence and
       provenance.
   * - Style
     - Natron: astyle (see `Code (Natron)`_). openfx-io: its ``.clang-format``
       (WebKit-based).

History of the rule decisions
-----------------------------

The rules above are the current ones. The dates of the maintainer's decisions,
and the rule each one replaced, so that the rules themselves need no dates:

.. list-table::
   :header-rows: 1
   :widths: 15 85

   * - Date
     - Decision
   * - 2026-11-18
     - The Linux packages target Rocky Linux 9 (EL9, glibc 2.34, VFX Reference
       Platform CY2027).
   * - 2026-11-19
     - Two independent reviewers, then the maintainer, review every pull
       request (it replaced merging as soon as CI passed).
   * - 2026-11-20
     - COMMERCIAL-build issues are ``prio:low`` and never block a release.
   * - 2026-11-21
     - macOS 14 is the macOS baseline. Scheduled workflows run weekly, never
       nightly (they replaced the nightly runs).
   * - 2026-11-22
     - Never enable auto-merge: the maintainer approves every merge. Engine
       and Python API changes get their own issue and pull request.
       Deprecated things are removed unless they are upstream OpenFX API or
       the public API of an official release. No over-engineering.
       Natron-Tests' known failures: common and per-platform lists.
   * - 2026-11-23
     - External pull requests and issues get two reviewers. macOS CI builds
       target the runner's macOS; only release builds target 14.0. The system
       clang on macOS. Qt 6 builds locally only on RB-2.7. Descriptions for
       one maintainer reading them cold. Never re-run a macOS job that was
       cancelled or got no runner.
   * - 2026-11-24
     - Issue triage in thirds (``prio:`` and ``difficulty:``). A Windows job
       without a runner counts as green. Pull requests carry the labels of
       their issues.
   * - 2026-11-25
     - CHANGELOG lines in the pull request descriptions (it replaced editing
       ``CHANGELOG.md`` in each pull request). Fewer pull requests, more
       issues fixed in each. Drafts run no CI (it reversed the
       2026-11-24 decision that drafts run CI). Each review round is posted on
       the pull request. Rebase before marking ready. Never silence
       deprecation warnings. A plug-in's compatible addition (a new parameter
       keeping the old default, new choice options at the end) gets a minor
       version bump.
   * - 2026-11-26
     - Week-review pull requests get Reviewer C. The author resolves the
       threads it answered. No duplicate line comments. Once the maintainer
       has approved a pull request, the person coordinating the reviews
       merges it when the reviewers say "merge", CI passes and it is
       rebased.
   * - 2026-11-27
     - A reconcile pass ends each review round.
   * - 2026-11-28
     - Test rules: functional and regression tests in separate directories.
       A declined finding stays open (it replaced resolving every
       answered thread). Marking a pull request ready runs CI on the rebased
       head. The ``Assisted-by`` trailer. openfx moves its tests under ctest.
       A plug-in's new default needs a new major. openfx-arena keeps its
       ReadCDR test sample in git, an exception to the test-assets rule.
       The weekly code review of each repository's default branch.
   * - 2026-11-29
     - The review cycle runs locally, in review files, and ends with one push
       and one "Final reconciled review" comment (it replaced posting each
       review round on the pull request, 2026-11-25). Every fix is reviewed
       by Reviewers A and B, and Reviewer C reconciles. A pull request is
       marked ready only after its push's draft run has finished. Findings
       that a pull request doesn't resolve become issues (``type:bug``, or
       ``decision-needed`` for anything that needs the maintainer's input).
   * - 2026-11-30
     - Weekly build keys, in every repository: only fully pinned
       jobs skip an unchanged key, jobs with a rolling toolchain rebuild
       every week (it replaced "skip only if the head is the one last
       tested"). Weekly assets and SDKs are kept 30 days, the two latest per
       platform and architecture always (it replaced "kept at least 14
       days"). openfx-io and openfx-arena build against Natron's SDKs;
       openfx, openfx-misc and openfx-gmic need none. One shared script in
       Natron, called through a pinned reusable workflow. Two heavy jobs at
       a time on the shared build machine (it replaced one).
   * - 2026-12-01
     - The macOS DMGs are also tested on macOS 15, in every run that builds
       them: blocking when that test runs and fails, not when it gets no
       runner. Natron is built with CMake only, on RB-2.6 too (it replaced
       "on RB-2.6, qmake stays, and the source lists of the ``*.pro`` files
       and ``CMakeLists.txt`` are kept in sync").
   * - 2026-12-02
     - Package, weekly and release jobs that got no runner are re-run on a
       bounded schedule, the only exception to never re-running a macOS job.
   * - 2026-12-03
     - The documentation never cites issues or pull requests, and never
       says that a statement is waiting for a re-check.
   * - 2026-12-04
     - An opt-in test that needs a download runs only in the weekly and
       manual runs. Reference-host checks run headless through a wrapper, in
       the host's safe mode, and public text never names the host. Scratch
       entries are cleaned only when stale, by their owner. The shared tools
       live outside ``/tmp``. The weekly code review runs after the weekly
       runs, up to the commit they built, and reviews their results too.
       The rule that the documentation cites no issues also covers the
       user-facing files at each repository's root (README, ``INSTALL*``,
       CONTRIBUTING, BUGS); not the changelog, the code of conduct or the
       maintainer notes under ``tools/``.
   * - 2026-12-06
     - openfx-gmic's macOS packages build against Natron's macOS SDK and
       target macOS 14.0 (it replaced "openfx-gmic needs no SDK"). Every
       week-review pull request, in every repository, gets a fourth
       independent reviewer, Reviewer D, besides Reviewers A, B and C.
   * - 2026-12-07
     - Licence headers say ``(C) 2018-2027 The Natron developers``, and the
       INRIA line stays only in the files with content from 2013 to 2018. On
       the shared build machine, each session may run one heavy job without a
       build slot, besides the two slots and the container SDK image build.
   * - 2026-12-10
     - The plug-in major check: no plug-in's major more than 1 above the
       previous release, a plug-in that the previous release didn't ship at
       major 1, only the bundles that release shipped counted; the baseline
       of openfx-misc, openfx-io and openfx-arena is regenerated after each
       release. openfx-gmic's plug-in version is G'MIC's major.minor, with
       no baseline.
       The plug-ins reproduce the reference host's features, never its bugs:
       no bit-exact parity code, no ``-ffast-math``, parity tests with
       tolerances. Every CMake build uses Ninja (it replaced Unix
       Makefiles, and CMake builds no longer use MacPorts' ``gmake``).
   * - 2026-12-11
     - Two tiers of pull requests: the local tier (documentation, tests,
       scripts, small single-plug-in fixes) is tested locally and on the EC2
       Linux hosts and skips the pull-request CI (``ci:skip``), except for
       the Windows jobs of a C or C++ change; the CI tier keeps the full CI
       (it replaced the full CI on every pull request). The weekly runs are
       the local tier's safety net. A rebase that touches none of a pull
       request's files needs no new CI run, and approved, green pull
       requests that share no file merge one after another without a CI
       re-run (it replaced a CI run after every rebase). Builds and tests
       that don't need macOS go to the EC2 hosts first, and a pull request's
       later rounds reuse its build tree. On the shared Mac, a slot needs a
       1-minute load average below 40 (it replaced below 30), and a job
       holds it 60 minutes at most. Waits use ``gh event listen``, a process
       id or a file, never a short sleep loop. A pull request from an
       external contributor is in the CI tier unless the maintainer allows
       the local tier for that pull request. Rolling test jobs still run on
       a week whose pinned build skips, on the latest published build that
       matched the key, as the Linux packages' tests do (it replaced
       skipping them along with the package).
       Every known difference from the reference host, a defect of the
       reference host included, is a strict expected failure paired with a
       passing twin: a threshold, an allowed pixel count, or both, set just
       above the largest deviation measured on the CI platforms, or a case on
       a region that leaves out the deviation (it replaced the strict expected
       failure alone, kept until then for a defect of the reference host and
       for a difference by design over the whole image). Only a case whose
       compared pixels all fail is a strict expected failure alone. Parity
       tests cover only the latest major version of each plug-in.
       Natron-Tests has two suites, ``integration/`` and ``parity/`` (they
       replaced the tests at the repository root and its
       ``reference-host/`` tools).
   * - 2026-12-12
     - Articles (a new page or a new multi-page section of the guides under
       ``Documentation/``, a design document, a long-form issue body such as a
       survey or a design proposal) are written for a human reader: a TL;DR,
       then a larger summary, then an introduction that presents the
       organization of the article; the text flows and needs no outside
       context. The rule applies to new articles only: existing pages are not
       converted, not even when they are rewritten. Math is written for KaTeX,
       and diagrams and graphs in Mermaid. Every push to an external
       contributor's pull request comes with a warm comment that thanks them,
       explains what was removed or rewritten and why, says what stays as they
       wrote it, and what would be welcome next. CI runs only for pull
       requests that change code that CI compiles or runs: documentation, SDK
       and packaging-repository pull requests get no pull-request CI (it
       replaced documentation in the local tier and SDK files in the CI tier).
       Documentation and SDK pull requests merge without waiting for CI, once
       the reviewers say "merge" and the maintainer's approval names them; the
       run on the base branch after the merge catches a breakage (it replaced
       waiting for green CI). A twin that leaves out the pixels past the
       standard tolerance also bounds them (``outliers`` with
       ``outlier_tolerance``; a NaN always fails), and a difference whose
       compared pixels all fail still gets a twin with a value bound when that
       bound is tight (about 10 % of the signal range). A case that Natron
       can't set up, because it lacks the feature, has no twin.
   * - 2026-12-12
     - Natron-Tests keeps the parity tests that run through Natron
       (NatronRenderer, ``.ntp`` projects), a plug-in's included, in
       ``parity/nuke/`` and ``parity/resolve/``; each plug-in repository
       keeps the parity tests that run on the reference host or on the
       small OpenFX hosts (hostDemo, the Python host) in its own repository
       (it replaced one directory per repository under Natron-Tests'
       ``parity/nuke/`` and ``parity/resolve/``). The Natron-independent
       parity tools moved from Natron-Tests' ``parity/common/`` to
       SupportExt's ``parity/``, which the plug-in repositories and
       Natron-Tests use through their ``SupportExt`` submodule; the Natron
       layer stays in Natron-Tests' ``parity/natron/``. Natron-Tests depends
       on SupportExt, never the reverse.
   * - 2026-12-12
     - A pull request merges without a rebase when GitHub reports it
       mergeable and none of the base's commits since its merge base touches
       a file of the pull request: it merges as it is, without a new CI run,
       and the base branch's run after the merge catches a combined breakage,
       which is repaired at once (it replaced a rebase on the latest base
       before every merge). A rebase that touches none of its files without a
       new CI run is now the special case of that rule.
   * - 2026-12-12
     - The openfx* repositories' tests that run through Natron
       (NatronRenderer or Natron, Natron's Python API, ``.ntp`` projects) move
       to Natron-Tests' ``plugins/<repository>/`` (``parity/`` for the
       parity tests), and Natron's package and weekly workflows run them on
       each package's bundled plug-ins; the plug-in repositories' CI no longer
       runs them (it replaced the plug-in repositories' Natron jobs, which
       ran them on the plug-in they had just built, with a Natron built from
       RB-2.6 or downloaded from ``natron_testing``). A plug-in fix that
       needs such a test is tested locally, with and without the fix, and its
       Natron-Tests test lands in a pull request of its own.
   * - 2026-12-13
     - Natron's RB-2.6 (and openfx-misc's ``master``, since 2026-12-12) merge
       only through a GitHub merge queue, with merge commits, once the
       maintainer's approval names the pull request; the required checks are
       one Linux and one Windows check, and no approving review is required
       (it replaced merging by hand, after a rebase or as it is, the
       administrator override that gave the missing review, and Natron's
       squash and rebase merges). Workflows with required checks have no
       path filter on pull requests and merge groups (it replaced
       ``paths-ignore`` for documentation).
   * - 2026-12-13
     - The ``master`` branches of openfx, openfx-io, openfx-arena and
       openfx-gmic merge only through a merge queue too, each with at least
       one Linux and one Windows required check (it replaced merging by hand
       there; for their merge methods, see 2026-12-20).
   * - 2026-12-13
     - On a base branch with a merge queue, a pull request whose own required
       Windows check got no runner has that run's failed jobs re-run once
       before the maintainer is told (it replaced telling the maintainer at
       once), and a pull request put back to draft has its run cancelled if
       it is still going (going back to draft alone stops nothing).
   * - 2026-12-13
     - Frozen SDKs: Natron's package builds and CI build against the SDK
       that ``tools/sdk-pins.txt`` pins and never install or upgrade
       packages; only the SDK workflows do, and a monthly refresh job opens
       the draft that bumps the pin. Package jobs on hosted macOS and Windows
       runner images that build against a pinned SDK count as pinned, and may
       skip an unchanged weekly (it replaced "the macOS and Windows packages
       always rebuild"). After an update, the macOS SDK rebuilds a broken
       build tool once from source, and fails only if it is still broken.
   * - 2026-12-14
     - Compatibility only with official releases: in every repository,
       projects, presets, saved file formats, plug-in identifiers and
       versions, settings and APIs stay compatible with what a tagged release
       saved or exposed; what only development builds, weekly packages or
       unmerged branches produced gets no conversion code, aliases, fallbacks
       or version checks, and a pull request that breaks such files says so
       in its description; ``BOOST_CLASS_VERSION`` is bumped at most once per
       release cycle. It extends the 2026-11-22 rule on deprecated things.
   * - 2026-12-14
     - Release and weekly binaries, and the SDKs they are built with, use no
       version newer than the VFX Reference Platform of the branch's release
       year (CY2027 for 2.6). Components that the platform doesn't list,
       build-time tools that aren't linked or shipped, and CI (pull-request
       runs, test jobs, unpublished builds) are not covered; older versions
       are fine where a branch needs them; a compiler that the platform lists
       only for another OS (Linux's gcc) doesn't cover MinGW.
   * - 2026-12-14
     - On x86-64, Natron 2.6 and its plug-ins need an x86-64-v2 processor
       (SSE4.2) on Windows as on Linux, and Windows 10 stays supported (it
       replaced MSYS2's ``-march=nocona`` baseline on Windows).
   * - 2026-12-15
     - The VFX Reference Platform rule rolls: each release keeps to the
       platform of the year it is published (CY2028 for a release in 2028,
       on every branch), and weekly binaries and SDKs to the year that the
       branch's next release is planned for, or the current year when none
       is planned (it replaced "the branch's release year").
   * - 2026-12-15
     - Refactors and speed changes keep the rendered output within a few ulp
       of the old code's, checked numerically on more than one compiler where
       fused multiply-adds differ, not bit for bit; a few ulp between
       platforms is fine, and a plausible output change beyond rounding still
       needs the plug-in's version switch. Week reviews check that a refactor
       keeps the behaviour exactly and the numbers within a few ulp (it
       replaced "keeps the behaviour exactly").
   * - 2026-12-15
     - The rule that the documentation cites no issues doesn't cover
       openfx-misc's ``README-hosts.txt``, a maintainer note whose entries
       cite their sources, issues and pull requests included.
   * - 2026-12-15
     - An official release, for the compatibility rule, is a final
       ``vX.Y.Z`` tag; beta and rc tags don't count (it replaced "a
       tag").
   * - 2026-12-16
     - One exception to "no option that reproduces a reference-host defect":
       Downscale Filtering's "Rows (compat)" reproduces the reference host's
       Rows, its known defects included, within a few ulp, next to Rows,
       which keeps the fixed filter (it replaced "no exception").
   * - 2026-12-16
     - A second exception: a ScreenKeyer or MatchGrade build with its
       compatibility macro defined reproduces the reference host's
       behaviour, its defects included; the macro is off by default, and the
       default build keeps its strict xfails and twins for those differences
       (it replaced "one exception").
   * - 2026-12-17
     - "Rows (compat)" may compute in float where a reproduced defect comes
       from the reference's float arithmetic, an exception to "no bit-exact
       parity code" for that option only.
   * - 2026-12-17
     - RB-2.6 holds both SDK definitions (Qt 5 + Python 3.11 and Qt 6 +
       Python 3.13) and their pins, kept identical on RB-2.7; Natron's own
       Qt 6 builds and CI stay on RB-2.7 (it replaced "Don't add Qt 6 CI
       jobs to RB-2.6"). The forward merge keeps the SDK definitions as they
       are, the ``aqua/qt5`` ports included (it replaced reverting them on
       RB-2.7). Natron's Qt 6 SDKs use the latest Qt 6.x release (6.12
       today), and the PySide6 and PyQt6 of the same release, not the VFX
       Reference Platform's Qt 6.8, whose LTS patch releases reach open
       source only months after the commercial ones; Qt is used only inside
       Natron.
   * - 2026-12-18
     - Every Natron tutorial comes with a downloadable project in the Natron
       2.6.0 format (a start and an end state, or one) and its assets, with
       paths relative to the project only, generated where it can be by a
       headless ``make_*.py`` generator in git next to the tutorial, and
       published by a Natron workflow at each release and every week.
   * - 2026-12-19
     - Any plug-in may reproduce the reference host's behaviour, its defects
       included, inside the ``#ifdef`` blocks of its own compatibility
       macro, off by default, with no further approval (it replaced the
       macros of ScreenKeyer and MatchGrade alone).
   * - 2026-12-20
     - The code inside a compatibility macro's blocks may use float-only
       arithmetic or split statements to match the reference host, an
       exception to "no bit-exact parity code" inside the macro only (it
       replaced the exception for "Rows (compat)" alone). ``<XX>`` in
       ``<PLUGIN>_<XX>_COMPAT`` is a short code of the reference host's
       plug-in.
   * - 2026-12-20
     - macOS pull-request jobs stay informative, but a macOS job that ran and
       failed is read before the merge, and its failure fixed or explained in
       the final reconciled review of its cycle; a red macOS job alone doesn't
       send the pull request back to draft unless it needs a fix (it replaced
       "macOS is informative" alone).
   * - 2026-12-20
     - A macOS job still queued or running doesn't hold the merge or the
       queue; if it fails after the merge, it is read all the same, and its
       failure is fixed in a follow-up pull request or explained in a comment
       on the merged pull request.
   * - 2026-12-20
     - Every merge queue merges with a merge commit, so every repository keeps
       one commit per issue (it replaced openfx-io's one commit per pull
       request, openfx-arena's squash, and openfx-gmic's squash for one issue
       and rebase for several).
   * - 2026-12-22
     - Parity tests check the CPU render against the reference host and the
       GPU render against the CPU render, each with its own threshold. GPU
       against CPU defaults to a relative :math:`10^{-5}` with an absolute
       floor of :math:`10^{-6}`, looser only where the plug-in's precision
       analysis says why, with the same class of value (finite, NaN, +inf
       or -inf) in every channel of every pixel and deterministic kernels
       (no atomic sums); a GPU path within its threshold needs no version
       switch, and a refactor of a GPU kernel keeps the output within a few
       ulp on the same device. The compatibility options and the
       ``<PLUGIN>_<XX>_COMPAT`` blocks get no GPU path.
   * - 2026-12-23
     - A bug that a pull request or its review finds is fixed in the same
       pull request, in its own commit with its test; only an upstream bug or
       a question for the maintainer becomes an issue (it replaced
       "unresolved findings become issues", 2026-11-29).
   * - 2026-12-28
     - A plug-in pull request that changes rendered output merges together
       with its Natron-Tests pull request, and the maintainer's approval
       names both: the plug-in one first, the Natron-Tests one at once after
       it, never during a weekly run of Natron-Tests on that plug-in or in
       the hour before it.
   * - 2026-12-28
     - Pull requests, issues, issue and review comments, and commit
       messages, in every repository, never name a reference host: they say
       "the reference host" or describe its behaviour. The documentation and
       code comments may name it where readers need it, never in text about
       the parity checks; paths and file names that contain a name, lists of
       products and OFX API strings stay (it extended the 2026-12-04 rule,
       which covered public text about the reference-host checks).
   * - 2026-12-28
     - An issue that needs something found out before any code change gets
       the ``question`` label, one that waits for a choice that only the
       maintainer makes gets ``decision-needed``, never both at once (it
       replaced ``decision-needed`` for "a question or a decision for the
       maintainer"). The ``low-priority`` label is deleted: ``prio:low``
       replaces it.
   * - 2026-12-28
     - The release of tutorial projects that the tutorial pages link is
       replaced at every tag of its series until the series' first stable
       release, then at stable tags only. A tutorial's generator is any
       ``make_*.py`` in a folder whose path has ``tutorial`` in it (it
       refined the 2026-12-18 rule).
   * - 2026-12-31
     - A pull request gets three full builds, one per operating system, plus
       only the jobs that the guide lists for its repository, such as
       openfx-misc's two more builds (it replaced "exactly three" for every
       repository).
   * - 2027-01-02
     - GPU renders support animated parameters as much as possible:
       floating-point values are never compiled into a kernel, an animated parameter
       sends to the CPU only the frames that the GPU can't render, and each
       GPU port has render tests with keyed parameters.
