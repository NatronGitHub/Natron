.. _maint-github-builds:

How the GitHub Builds Work
==========================

Natron is built, tested and packaged on GitHub Actions. This chapter explains
what each workflow of ``.github/workflows`` on RB-2.6 does, when it runs, and
how to run it by hand. The rules behind it (few builds per pull request,
weekly runs, macOS informative, no COMMERCIAL builds) are summed up in
:doc:`guidelines`; the workflow files themselves have the details, in their
header comments.

The same rules hold for the plug-in repositories (openfx, openfx-supportext,
openfx-misc, openfx-io, openfx-arena, openfx-gmic): hosted runners are scarce,
macOS ones above all, so CI is kept small. What each of them builds for a pull
request is in "Differences between the repositories" in :doc:`guidelines`.

.. _maint-ci:

Overview
--------

.. list-table:: The workflows on RB-2.6
   :header-rows: 1
   :widths: 25 30 45

   * - Workflow (file)
     - When
     - What
   * - *Tests* (``ci.yml``)
     - pull requests that are ready for review, merge groups, pushes to ``master``,
       ``RB-*`` and ``v*`` tags; Sunday 03:17 UTC; by hand
     - builds Natron with CMake and runs ``ctest`` on Linux, Windows and
       macOS
   * - *Linux packages* (``linux_packages.yml``)
     - Sunday 04:47 UTC; by hand; pre-release tags
     - the Linux portable archives (x86_64 and aarch64) in the pinned SDK
       image, Natron-Tests on them, the ``natron_testing`` pre-release, the
       tutorial projects (`The tutorial projects`_)
   * - *Linux SDK* (``linux_sdk.yml``, ``linux_sdk_stage.yml``)
     - by hand; pushes to RB-2.6 that change ``tools/sdk-pins.txt``
     - the Rocky Linux 9 SDK image and its pin lines; on a pin change, the
       ``linux-sdk`` release (`The SDK image`_)
   * - *macOS x86_64 DMG* (``macos_x86_64.yml``, ``macos_dmg.yml``,
       ``macos_dmg_publish.yml``)
     - Sunday 05:17 UTC; by hand; pre-release tags
     - the x86_64 DMG with the pinned SDK, Natron-Tests on it, the
       ``natron_testing`` pre-release
   * - *macOS arm64 DMG* (``macos_arm64.yml``, ``macos_dmg.yml``,
       ``macos_dmg_publish.yml``)
     - Sunday 05:47 UTC; by hand; pre-release tags
     - the arm64 DMG with the pinned SDK, Natron-Tests on it, the
       ``natron_testing`` pre-release
   * - *macOS SDK* (``macos_sdk_build.yml``, ``macos_sdk_stages.yml``,
       ``macos_sdk.yml``, ``macos_dmg.yml``)
     - the first Wednesday of the month, 02:17 UTC (RB-2.6); by hand; pushes
       to RB-2.6 that change ``tools/sdk-pins.txt``
     - the macOS SDKs, a DMG and Natron-Tests with each, the pin lines and
       (monthly) the pin-bump pull request; on a pin change, the
       ``macos-sdk`` release (`The macOS SDK`_)
   * - *Build Installer* (``build_installer.yml``)
     - Sunday 06:17 UTC; by hand; ``v*`` tags
     - the Windows installer (``Setup.exe``) and portable zip, Natron-Tests
       on the unzipped Natron, the ``natron_testing`` pre-release
   * - *Project Python round trip* (``project_python_roundtrip.yml``)
     - Sunday 13:37 UTC; by hand
     - the Python project format against the ``.ntp``, on the packages
   * - *ThreadSanitizer* (``tsan.yml``)
     - Sunday 07:17 UTC; by hand
     - ``Tests`` built with ThreadSanitizer on Linux, for data races
       (`Other workflows`_)
   * - *Release version feed* (``release_feed.yml``)
     - a stable pre-release is turned into a release; by hand
     - ``LATEST_VERSION.txt``, an asset of that release (`The update feeds`_)
   * - *Build pacman repo* (``build_pacman_repo.yml``)
     - by hand; ``v*`` tags
     - the Windows package repository (``tools/MINGW-packages``)
   * - *Overlay check* (``overlay_check.yml``)
     - Saturday 05:23 UTC; by hand
     - the MacPorts and MSYS2 overlays against upstream, the *Overlay
       upgrades* issue (`Checking the overlays against upstream`_)
   * - *Render soak* (``render_soak.yml``)
     - by hand
     - hours of renders, to catch stalls
   * - *Windows ARM64* (``windows_arm64.yml``)
     - by hand
     - native Windows on ARM64 (MSYS2 CLANGARM64) and its unit tests
   * - *Forward-merge RB-2.6 into RB-2.7* (``forward_merge.yml``)
     - pushes to RB-2.6 and RB-2.7; by hand
     - keeps the forward-merge pull request open

No workflow builds Qt 6 on RB-2.6: Qt 6 is built by RB-2.7's CI (see
:doc:`qt6-migration`). No workflow builds a COMMERCIAL (non-GPL) Natron
(``NATRON_LICENSE=COMMERCIAL`` stays a manual option of the
``tools/jenkins`` scripts). Every release package, the two macOS DMGs
included, is built on GitHub (see `macOS`_).

Per pull request: ``ci.yml``
----------------------------

The *Tests* workflow has three jobs. Each one builds Natron with CMake and
runs ``ctest`` (the ``Tests`` google-test binary, the Python-driven
``NatronRenderer`` tests and the GUI tests, see :ref:`maint-tests`):

- **Linux** (``unix_test``): Ubuntu 24.04 with its Qt 5, PySide2 5.15.13 and
  Python 3.12 (pinned: Ubuntu 26.04 no longer ships PySide2), gcc and Ninja.
  Before building, it runs the unit tests of the Python tools (``python3 -m unittest discover -s
  tools/utils -p 'test_*.py'``, then those of ``tools/test_md2rst.py``,
  ``tools/test_check_overlays.py``, ``tools/tutorials`` and the documentation's
  plug-in tutorials). The tests use the ``natron_testing``
  builds of openfx-io (its Ubuntu 24.04 zip) and openfx-misc (its Rocky Linux 9 zip) and
  OpenColorIO-Configs 2.6. openfx-misc's Shadertoy is built with OSMesa, as in
  the packages, so the Linux and Windows jobs run the ``ShadertoyOSMesaTest.*``
  renders, and fail if they can't (``NATRON_TESTS_REQUIRE_OSMESA=1``).
- **Windows** (``win-test``): ``windows-latest`` with MSYS2 UCRT64 and the stock
  MSYS2 packages (Qt 5, PySide2, MSYS2's Python), gcc and Ninja. It doesn't
  need Natron's package repository, which only the plug-ins and the Windows
  package use. The tests use the ``natron_testing`` UCRT64 builds of openfx-io and
  openfx-misc.
- **macOS** (``macos-test``): macOS 15 arm64, the system (Xcode) clang,
  MacPorts' CMake and Ninja and MacPorts libraries (Qt, PySide and Python of the branch's SDK
  flavour: Qt 5, PySide2 and Python 3.11 up to RB-2.6, Qt 6, PySide6 and Python 3.13 after it),
  never Homebrew, which the job takes off the ``PATH``. ``/opt/local`` is the pinned arm64 macOS SDK of
  ``tools/sdk-pins.txt`` (the one the DMGs are built with, see `The macOS
  SDK`_), downloaded and restored by ``macos_sdk.sh``: the job never
  installs or upgrades a port, and saves no cache of it. The tests use the
  ``natron_testing`` macOS arm64 builds of openfx-io and openfx-misc.
  openfx-misc refreshes its macOS testing bundle in its weekly run only, so a
  test that needs a newer openfx-misc can fail on macOS until that run. The
  Shadertoy of that bundle is built for OpenGL only, without OSMesa, so the
  ``ShadertoyOSMesaTest.*`` renders skip there.

The jobs run on pull requests against ``master`` and ``RB-*``, on their merge groups, and on pushes
to ``master``, ``RB-*`` and ``v*`` tags only: a topic branch is built once,
through its pull request. In addition:

- **Draft pull requests run no CI.** A draft's head usually changes before
  it is marked ready (review fixes, a rebase when it conflicts), so its
  earlier runs would be redone anyway; marking it ready
  (``ready_for_review``) starts the run. A change
  that only a weekly or package workflow builds is tested by running that
  workflow by hand on its branch (see `How to`_).
- **The** ``ci:skip`` **label** (the local tier, and the pull requests that
  get no CI, such as documentation: see :doc:`guidelines`): the
  Linux and macOS jobs don't run, and the Windows job runs only if the pull
  request changes C or C++ code. That is a
  C, C++, Objective-C or Objective-C++ source or header (the included
  sources ``.inc``, ``.inl``, ``.ipp``, ``.tcc`` and ``.tpp`` too), a Windows
  resource (``.rc``, ``.manifest``), a ``CMakeLists.txt`` or ``.cmake``
  file, a submodule pointer, or a file under ``.github``. The jobs read the
  label from the event that started the run. A label change starts no run, and a re-run
  keeps the labels of its event: label the pull request before marking it
  ready, or the label takes effect at the next push or ready event
  (``gh pr ready --undo``, then ``gh pr ready``).
- **The** ``Changed files`` **job** runs first on every pull request that is
  not a draft and on every merge group. It diffs the merge commit against the
  base branch (a merge group: its head against its base), and skips every build
  job when only files that no job reads changed (see below), and the Windows
  job of a ``ci:skip`` pull request that changes no C or C++ code. When in
  doubt (no merge commit, a commit it can't fetch, a failed step), every job
  runs. Pushes, tags, the weekly and manual runs skip it and run their build
  jobs as before.
- **Merge groups** (RB-2.6's merge queue; how a pull request is queued is in
  :doc:`guidelines`) run every Linux and Windows job, unless only files that
  no job reads changed; the ``ci:skip`` label is not read there, and macOS
  never runs there.
- **Two jobs always report, for the branch's required checks:**
  ``Test ubuntu (required)`` and ``Test windows (required)``, on every pull
  request that is not a draft and on every merge group. Each passes when its
  OS's build job passed or was skipped on purpose (the cases above), and
  fails otherwise, a cancelled run included. The build jobs themselves can't
  be required checks: a skipped matrix job reports its check under its
  unexpanded name, which never matches.
- **macOS is informative.** Its job starts only after Linux and Windows have
  passed (``needs:``), because macOS runners are scarce, and it is never a
  required check (see :doc:`guidelines` for what counts as green CI).
- Changes that no job builds or runs start no run on a push (the ``paths``
  filter of ``push``), and skip the build jobs of a pull request or merge
  group (the ``Changed files`` job, whose list ``changed_files_test.sh``
  checks against that filter): ``Documentation/``, which Read the Docs
  builds (``.readthedocs.yaml``, see :ref:`maint-building-manual`), the
  Markdown files at the root except ``CHANGELOG.md`` (the About window shows
  it), ``skills/``, the issue and pull-request templates, and ``tools/tart/``
  except ``provision.sh`` (the licence test reads its Mesa version). A path
  that a job reads, such as ``tools/MacPorts/`` (the macOS job) or
  ``tools/docker/`` (the licence and package script tests), stays in. Tags
  always run.
- A new push to a pull request cancels its previous run (``concurrency``);
  runs for pushes to a branch or a tag, and merge groups, are never
  cancelled once they run. A draft's runs have their own group, so a push
  to a draft can't cancel the run that marking it ready starts; after
  ``gh pr ready --undo``, cancel that run by hand (``gh run cancel``) if it
  is still running.
  The group also holds the event type: a group keeps only its newest
  waiting run, so a push to a branch would otherwise replace the weekly or
  a manual run that waits for the previous push run to finish.
- The workflow runs with read-only ``permissions`` (``contents: read``).

Build configurations
~~~~~~~~~~~~~~~~~~~~

``matrix.config`` (``CI_CONFIG`` in the steps) is one of:

- **Fast**, for pull requests, merge groups and branch pushes: CMake Debug (assertions,
  ``Q_ASSERT`` and ``DEBUG`` on) compiled with ``-O1`` and without ``-g``, which
  compiles and links much faster than ``-O0 -g`` or ``-O2 -g``. Linux and
  Windows use ccache: every run restores the cache, and only pushes to
  ``master`` and ``RB-*`` save it. A pull request or a merge group restores its
  base branch's cache, and a manual run its own branch's, else the default
  branch's; none of them saves one, so none evicts the caches of the branches.
- **Debug** (``-O0 -g``) and **Release** (``-O3 -DNDEBUG``), both, for the
  weekly run, tags and manual runs (unless ``build=fast`` is chosen), without
  a compiler cache.

The weekly and manual runs also run the gtest ``ProjectFileFormat.LargeProject``
on Linux, Windows and macOS: they download the Spaceship project from Natron-Tests
(pinned commit, SHA-256 checked) and set ``NATRON_TEST_LARGE_PROJECT`` to it.
It takes a few seconds. Pull requests, pushes to ``master`` and ``RB-*``, and
tags don't run it (an opt-in test that needs a download runs in the weekly and
manual runs only).

GUI tests
~~~~~~~~~

The Linux job runs under ``xvfb-run`` with Mesa's llvmpipe, runs the tests under
the openbox window manager (``.github/workflows/with-window-manager.sh``: windows
are reparented, decorated and placed as on users' desktops), and sets
``NATRON_GUI_TESTS=1`` and ``NATRON_TEST_INTERACTIVE=1``: the GUI tests
(``Tests/gui``, ctest label ``gui``, see :ref:`maint-gui-tests`) run there, the
interactive ones included, as they can't take a user's keyboard and mouse.
A step prints the GLX context first; without one, the GUI tests are skipped
(exit status 77), not failed. They run in every Linux build, Fast, Debug and
Release: the Debug build checks the assertions that Release leaves out. The tests
run in parallel on Linux, Windows and macOS (``ctest -j`` with the core count;
each test has its own cache directories), the GUI tests one at a time
(``RESOURCE_LOCK NatronGui``), and the timed ones (label ``perf``) alone
(``RUN_SERIAL``).

The macOS job sets ``NATRON_GUI_TESTS=1`` and ``NATRON_TEST_INTERACTIVE=1``
too: the hosted runners run the job in a login session with a window server, as
the DMG's GUI test jobs also use (see `The DMGs on GitHub`_). Their GPU is a
paravirtual device without OpenGL acceleration: the viewer gets Apple's software
OpenGL renderer, and Natron's OpenGL rendering is off. A step prints the GPU
and the displays first (``system_profiler SPDisplaysDataType``). The Windows job
doesn't set ``NATRON_GUI_TESTS``, so its GUI tests are skipped: the runners give
the viewer no OpenGL context. ``NATRON_BUILD_GUI_TESTS`` (on by default) is the
CMake option that registers them.

Each job uploads ``LastTest.log`` as an artifact (``<os> <config> Test
Logs``), also when a test fails.

Weekly runs
-----------

Every Sunday, GitHub runs the scheduled workflows on the default branch,
RB-2.6, one after the other (after the plug-in repositories' Saturday runs):

.. list-table::
   :header-rows: 1
   :widths: 15 35 50

   * - UTC
     - Workflow
     - Notes
   * - 03:17
     - ``ci.yml``
     - Debug and Release on all three OSes; macOS runs whatever the
       Linux and Windows results
   * - 04:47
     - ``linux_packages.yml``
     - if the build key is unchanged, only Natron-Tests, on the matching
       ``natron-weekly`` build; else archives (in the pinned SDK image,
       ``tools/sdk-pins.txt``), Natron-Tests, ``natron_testing``,
       ``natron-weekly``
   * - 05:17
     - ``macos_x86_64.yml``
     - if the build key is unchanged, only Natron-Tests, on the matching
       ``natron-weekly`` DMG; else DMG with the pinned SDK
       (``tools/sdk-pins.txt``), Natron-Tests, ``natron_testing``,
       ``natron-weekly``
   * - 05:47
     - ``macos_arm64.yml``
     - same, for arm64 (other runners than x86_64)
   * - 06:17
     - ``build_installer.yml``
     - x86_64 (UCRT64) and ARM64 (CLANGARM64), GPL only, ``natron_testing``,
       ``natron-weekly``
   * - 07:17
     - ``tsan.yml``
     - ``Tests`` built with ThreadSanitizer on Linux (see
       `Other workflows`_)
   * - 13:37
     - ``project_python_roundtrip.yml``
     - uses the packages of the runs above

There are no nightly runs. The rules for weekly runs (build keys, which jobs
may skip, publishing, retention, SDKs) are in :ref:`maint-weekly-runs`. This
is how Natron's workflows apply them:

- **linux_packages.yml** may skip its ``package`` job (it builds in the SDK
  image that ``tools/sdk-pins.txt`` pins, by digest). Its
  first job, ``build_key``, writes the key's inputs
  (``.github/workflows/natron_key_inputs.sh``: ``self``, the Natron commit,
  which also fixes its submodules and every script of the checkout;
  ``workflow``; ``plugin.openfx-io`` and the other plug-in branches' commits,
  or on a release tag those of their ``Natron-<version>`` tags;
  ``natron_tests``; ``ocio_configs``, the OpenColorIO-Configs tag of the tag
  or release branch, or, for any other branch, of the version in its
  ``Global/Macros.h`` (that of the branch it was made from); plus
  ``sdk.linux-x86_64`` and ``sdk.linux-aarch64``, the ids of the pinned SDKs,
  and ``osmesa``) and the key (``sdk_release.sh key``). The package and the
  tests build and test exactly those commits (``IO_COMMIT``, ``MISC_COMMIT``,
  ``ARENA_COMMIT`` and ``GMIC_COMMIT`` of ``launchBuildMain.sh``). A scheduled
  run whose key is the one recorded with the newest ``natron-weekly`` build of
  both archs (``-build-key.txt``; ``sdk_release.sh unchanged``) skips the
  ``sdk``, package and publishing jobs, and its summary says "unchanged since
  <date> (<key>)". Its ``test`` and ``test_latest`` jobs (rolling: dnf in
  ``rockylinux/rockylinux:9``, apt on the Ubuntu runner) still run, on the
  ``natron-weekly`` build of that key for each arch (``weekly_x86_64`` and
  ``weekly_aarch64`` of ``build_key``, downloaded with ``sdk_release.sh
  download``); a failure fails the run, and nothing is published. A new pin (a
  new SDK id) changes the key.
- **macos_x86_64.yml and macos_arm64.yml** may skip their build too (the
  SDK that ``tools/sdk-pins.txt`` pins, Xcode (``XCODE_APP``) and the sources
  at their commits; the runner image is not an input). Their first job
  (``natron_key.yml``) resolves the same common inputs, and with
  ``macos_arch`` adds ``sdk.macos-<arch>``, the id of the pinned SDK, and
  ``osmesa``, which make the key that the publishing job records. A scheduled
  run whose key is the one recorded with the newest ``natron-weekly`` DMG of
  its arch skips the build and the publishing, and its summary says
  "unchanged since <date> (<key>)". Its tests (rolling: the runner images)
  still run, on that ``natron-weekly`` DMG: on the latest runner
  (``test-weekly``, and ``test-gui-weekly`` for x86_64) and on macOS 15; a
  failure fails the run, and nothing is published.
- **build_installer.yml** never skips (it installs MSYS2 at run time). Its
  first job (``natron_key.yml``) resolves the same common inputs, the build
  and the tests use those commits, and the publishing job records the key,
  adding ``windows_repo`` (the package repository version) and ``osmesa``.
- The package workflows' artifacts are kept 14 days, whatever the run; the
  published packages are on ``natron-weekly`` (`The natron-weekly
  pre-release`_), ``natron_testing`` and the tags' pre-releases (a stable
  tag's are attached by hand, from the artifacts). An artifact that is not
  also a release asset is a test build, not distributed: the ``SOURCES.txt``
  of every package and SDK archive says first that such a copy has its
  source at its commit (:doc:`sdk-source-mirror`).

The SDK releases
----------------

The build SDKs of the three platforms are stored the same way, as release
archives with a ``.sha256``, under the retention rule of
:ref:`maint-weekly-runs`. An archive counts as complete (to be found, and among the two newest) only when
each of its files has its ``.sha256``, which is uploaded last and deleted
first. Only names that match the dated id (``-u``) are ever deleted, so a
release can hold stable names too (``natron_testing``).
``.github/workflows/sdk_release.sh`` does it for every release below
(``upload``, which splits an archive above GitHub's 2 GiB asset limit into
``.partaa``, ``.partab``, …; ``prune``; ``find``; ``download``, which joins
the parts and checks the ``.sha256``); ``sdk_release_test.sh`` (run by
``ci.yml``) tests the retention rule and the build keys without GitHub. A
full SDK is two
downloads: the osmesa-install OSMesa/LLVM archive of the platform and
architecture (release ``osmesa-mesa-<Mesa>-llvm-<LLVM>`` of
`osmesa-install <https://github.com/devernay/osmesa-install/releases>`__,
with ``SHA256SUMS``), then the Natron SDK archive (on macOS and Linux, the
one that ``tools/sdk-pins.txt`` pins; on Windows, the version that
``tools/MINGW-packages/windows_pacman_repo_version.txt`` names):

.. list-table::
   :header-rows: 1
   :widths: 20 40 40

   * - Platform
     - Natron SDK archive (release)
     - Published by
   * - macOS
     - ``<id>.tar.zst`` (``macos-sdk``), ``<id>`` being
       ``natron-sdk-macos-<arch>-<key>-<YYYYMMDD>-<run>``: ``/opt/local`` with the MacPorts
       registry (``port installed`` and ``port select`` work on it), the
       overlay, OSMesa and LLVM, for the builds; without MacPorts' port
       archives, build directories, distfiles and logs. Next to it,
       ``<id>-full.tar.zst`` also has the port archives, which ``port``
       needs to update it (on macOS 15, where it is built: on another macOS,
       ``port upgrade outdated`` rebuilds every port)
     - ``macos_sdk_build.yml`` (``publish`` job), on a push to RB-2.6 or
       RB-2.7 that changes ``tools/sdk-pins.txt``: it copies the pinned SDKs from the
       artifacts of the run that built them (`The macOS SDK`_)
   * - Linux
     - ``natron-sdk-linux-<arch>-<key>-<YYYYMMDD>-<run>.tar.zst``
       (``linux-sdk``; ``natron-sdk-linux-<arch>-<key>.tar.zst`` for those
       made before the pins): ``SDK_HOME`` (``/opt/Natron-sdk``) of the pinned
       SDK image of that id, OSMesa and LLVM included; the licence files of
       each package's sources are in ``share/licenses/<package>``, for the
       plug-ins that bundle its libraries
     - ``linux_sdk.yml`` (``publish`` job), on a push to RB-2.6 that
       changes ``tools/sdk-pins.txt``: it archives the pinned images
       (`The SDK image`_)
   * - Windows
     - ``natron_package_repo-[<msystem>-]<version>.zip``
       (``windows-mingw-package-repo``): the pacman repository
     - a maintainer, by hand (`The package repository`_);
       ``build_pacman_repo.yml`` prunes it on RB-2.6 (``-u '[0-9]+-[0-9]+'``),
       keeping the versions that RB-2.6 and RB-2.7 pin; the zips published
       without a ``.sha256`` need theirs uploaded once by hand
       (``tools/MINGW-packages/README.md``)

Next to each SDK archive and zip that these workflows publish,
``<archive>.SOURCES.txt`` and ``<archive>.sources.tar.xz`` say where its
source is and list it: they are uploaded with the archive, and ``prune``
deletes them with it. The Linux SDK image has the same files
(`The SDK image`_). The archives and images made before them have none (see
:doc:`sdk-source-mirror` for what to do with them).

The Natron commit that these directions name is the commit that built the
SDK, often on a pull request's branch, which is later rebased or deleted.
So that the commit stays reachable, ``sdk_release.sh keep`` makes a
lightweight tag, ``sdk/<id>`` (``<id>``: the archive's name without its
extension, e.g. ``sdk/natron-sdk-linux-x86_64-<key>-<YYYYMMDD>-<run>`` or
``sdk/natron_package_repo-<version>``), at that commit, before the archive is
published; it fails if the tag can't be made or is at another commit. The
``publish`` jobs of ``linux_sdk.yml`` (the commit in the image's label, for
every pinned SDK, published or not) and ``macos_sdk_build.yml`` (the commit in
the artifact's ``SOURCES.txt``, for the SDKs that it uploads) run it; for the
package repository, the maintainer runs it by hand, before the upload (`The
package repository`_). The archives published before these tags existed get
theirs from ``sdk_release.sh keep-all linux-sdk macos-sdk
windows-mingw-package-repo``, which runs ``keep`` on the commit of every
``<archive>.SOURCES.txt`` of those releases; the maintainer runs it (with an
account that may push workflow files), and again whenever a tag is missing.
The tags are never deleted: ``prune`` deletes an archive's assets, not its
tag, because the Linux images (never deleted) and the packages built with the
SDK still name the commit. They start no workflow: a tag that
``GITHUB_TOKEN`` makes starts none, and the workflows that tags start only
take ``v*`` ones. ``GITHUB_TOKEN`` can't make a tag at a commit whose
``.github/workflows`` differ from the default branch's (HTTP 403, as for a
release made at such a commit), which is the usual case for a pull request's
commit: the jobs then use the repository secret ``SDK_TAG_TOKEN`` if it is
set, a fine-grained personal access token of NatronGitHub/Natron only with
the Contents and Workflows write permissions. Such a token expires on the
date chosen when it is made (at most a year later); from then on, as without
the secret, the jobs fail with the commands that make the tag by hand (from a
clone, with an account that may push workflow files): renew the token, or
make the tag, then run the job again. ``source-archive.sh`` also fetches by
its sha a commit that no branch or tag has any more, which GitHub serves
until it garbage-collects it.

The Linux SDK installs osmesa-install's archive of its architecture
(``tools/jenkins/include/scripts/pkg/osmesa.sh`` pins its release and its
SHA-256s), as Windows' ``mingw-w64-osmesa`` package does.
``OSMESA_FROM_SOURCE=1`` in the environment of a local SDK build builds
OSMesa and LLVM from source instead; ``linux_sdk.yml`` doesn't pass it, so CI
falls back to the source build only when the default of
``OSMESA_FROM_SOURCE`` in ``osmesa.sh`` is set to 1, which changes the SDK
key and so rebuilds the SDK; the macOS SDKs still
build their own OSMesa and LLVM, from the same osmesa-install commit (Mesa
25.0.7 and LLVM 19.1.7). Each SDK archive carries them, so the osmesa-install
archive is only needed for builds outside these SDKs. CI reads the SDKs this
way:

- macOS: the DMG workflows and ``ci.yml``'s macOS job use the SDK that
  ``tools/sdk-pins.txt`` pins (``macos_sdk.sh pin``), from ``macos-sdk``, or
  else from the artifact of the run that built it (``macos_sdk.sh where``),
  and check it against the pin's SHA-256 (`The macOS SDK`_).
- Linux: the packages build in the GHCR image that ``tools/sdk-pins.txt``
  pins, by its digest (``linux_sdk.sh pin``; `The SDK image`_), which also has
  the Rocky Linux 9 toolchain (``gcc-toolset-14`` and the ``-devel``
  packages). The archive is for the plug-in repositories and builds outside
  docker: unpacked at ``/opt/Natron-sdk`` (its prefix is built in) in a
  ``rockylinux/rockylinux:9`` container, its ``natron-sdk-setup.sh`` installs
  the system packages of the image (``natron-sdk-rpms.txt``, with their
  versions: those versions if dnf still has them, else the current ones),
  ``. /opt/Natron-sdk/natron-sdk-env.sh`` sets the environment of the image,
  and the build runs under ``scl enable gcc-toolset-14``, as in CI.
  ``natron-sdk.txt`` has the SDK id, the image's tag and digest, the commit
  and the run, and the image's label, which names the commit that built the
  image. **This route is rolling** (the container and its packages move): a
  job that wants the build-key skip builds in the pinned image
  (``ghcr.io/natrongithub/natron-sdk-rockylinux9@sha256:<digest>``) instead.

**From another repository** (the plug-ins' CI): the plug-in repositories
pin one Natron (RB-2.6) commit for all of Natron's scripts and pins, and
take the SDKs that the RB-2.6 lines of that commit's ``tools/sdk-pins.txt``
name (``SDK_BRANCH=RB-2.6 linux_sdk.sh pin <arch> any`` and ``macos_sdk.sh
pin <arch> any``), never the newest archive of the release: two runs at one
Natron commit build against the same SDKs. A job that checks out these
scripts alone lists ``.github/workflows/sdk_pins.sh`` next to them: the code
of the pin lines, which both share. The SDK id is an input of their
build key (``sdk.linux=natron-sdk-linux-x86_64-<id>``). Once RB-2.6 pins
another SDK, the retention rule keeps the archive that a plug-in repository
still pins only while it is less than 30 days old or one of the two newest
of its architecture and flavour, that is until RB-2.6 changes that pin once
more: bump the plug-in repositories' Natron commit whenever RB-2.6 changes
its SDK pins, otherwise their runs fail to download the SDK.
The script is only in Natron: the other repositories call it through the
reusable workflows ``.github/workflows/weekly_key.yml`` (the build key,
whether it is unchanged, and the published builds that have it, which a
rolling test job tests on a week whose build skips; the key is recorded as
the ``weekly-key`` artifact on every run; read-only) and
``.github/workflows/weekly_release.yml`` (the publication of the ``pkg-*``
artifacts with the retention rule, and with ``sources: true`` their
corresponding source first, see :doc:`sdk-source-mirror`; the caller grants
it ``contents: write``), both pinned to the same Natron commit, or run it
from a checkout of that commit (``gh`` needs a token: ``GH_TOKEN``, or
``gh auth login``):

.. code-block:: sh

   tool=natron-ci/.github/workflows/sdk_release.sh   # a checkout of NatronGitHub/Natron
   id=$(SDK_BRANCH=RB-2.6 natron-ci/.github/workflows/linux_sdk.sh pin x86_64 any | cut -d' ' -f1)
   "$tool" -R NatronGitHub/Natron download linux-sdk "$id.tar.zst" sdk
   mkdir sdk/root && zstd -dc "sdk/$id.tar.zst" | tar -xf - -C sdk/root
   docker run --rm -v "$PWD/sdk/root/opt/Natron-sdk:/opt/Natron-sdk" -v "$PWD:/src" -w /src \
       rockylinux/rockylinux:9 bash -c '/opt/Natron-sdk/natron-sdk-setup.sh &&
           . /opt/Natron-sdk/natron-sdk-env.sh && scl enable gcc-toolset-14 ./build.sh'   # the plug-in's build

The SDK flavours
~~~~~~~~~~~~~~~~

RB-2.6 defines the SDKs of both maintained branches, which the forward
merge keeps identical on RB-2.7. Each SDK comes in two flavours, chosen by
``SDK_FLAVOUR`` (the ``flavour`` input of ``macos_sdk_build.yml`` and
``linux_sdk.yml``). Without it, ``macos_sdk.sh`` and ``linux_sdk.sh`` take
the flavour of the branch (``natron_sdk_flavour`` of
``tools/jenkins/release-ref.sh``): ``qt5`` on RB-2.6, ``qt6`` on the newer
branches.

- ``qt5``: Qt 5.15, PySide2 and Python 3.11, the SDKs of RB-2.6's packages
  and CI. Their ids, pin lines, image tags and assets keep the names of the
  sections above.
- ``qt6``: the latest Qt 6.x (6.12 today) and its PySide6, and Python
  3.13, for RB-2.7's Qt 6 builds. The Python is the VFX Reference Platform CY2027's; the Qt is
  newer than its Qt 6.8 (the Qt 6 exception of "CI and packages" in
  :doc:`guidelines`). ``-qt6`` follows the
  platform in every name: the ids ``natron-sdk-macos-qt6-<arch>-...`` and
  ``natron-sdk-linux-qt6-<arch>-...``, the pin lines ``<branch>
  macos-qt6-<arch>`` and ``<branch> linux-qt6-<arch>``, the image tags
  ``qt6-<key>-...``, and the tart image ``natron-sdk-sonoma-qt6``. A
  consumer that takes the newest ``natron-sdk-macos-<arch>-`` or
  ``natron-sdk-linux-<arch>-`` asset never gets a Qt 6 SDK, and the plug-in
  repositories, which take what RB-2.6's lines pin (`The SDK releases`_),
  get the ``qt5`` one.

Each flavour's key hashes only the files of its own SDK: the files that
only the other flavour builds (macOS: the overlay's ``qt5`` and
``py-pyside2`` ports, or ``py-pyside6``; Linux: ``pkg/qt5.sh``,
``pkg/pyside2.sh`` and their patches, or ``pkg/qt6.sh`` and
``pkg/pyside6.sh``) are left out, so that a Qt 5 change leaves the Qt 6
pins fresh, and the reverse. A file that both use (``provision.sh``,
``build-Linux-sdk.sh``) changes both keys.

The Qt 6 SDKs have only the Qt modules that the packages ship
(``tools/jenkins/qt-modules.sh``), as the Qt 5 SDKs do. PySide6 needs no
other module: it builds without its QML library when Qt has no Qml. On
Linux, ``pkg/qt6.sh`` builds the ``qtbase`` and ``qttools`` repositories
(``qttools`` for UiTools) and ``pkg/pyside6.sh`` the PySide6 modules of the
list. On macOS, MacPorts' ``qt6`` ports and the overlay's ``py-pyside6``,
MacPorts' port built with only those PySide6 modules and without its addon
modules; the ``qttools`` dependency brings ``qtdeclarative``, ``qtsvg`` and
``qtimageformats`` into the SDK, which the packages leave out. Windows has no
Qt 6 SDK of its own: the package repository serves both flavours
(``natron-build-deps-qt5`` and ``natron-build-deps-qt6``), with MSYS2's
Qt 6 and PySide6 (the same 6.12 release) and MSYS2's Python (3.14).

Natron's own Qt 6 builds and CI are on RB-2.7: RB-2.6 builds its qt6 SDKs
(and no DMG or package with them), and pins them with RB-2.7's lines
(``RB-2.7 macos-qt6-arm64 ...``), added by a pull request on RB-2.6 like
every newer branch's lines. The pins of a flavour that is not the branch's
are those of the flavour's branch (``macos_sdk.sh branch``: a qt6 SDK built
on RB-2.6 prints, and updates from, RB-2.7's lines), unless ``pins_branch``
names another. The workflows that build Natron against a pinned SDK
(``ci.yml``, ``linux_packages.yml``, ``macos_dmg.yml``,
``build_installer.yml``) take the flavour of their branch, so they are the
same files on RB-2.6 and RB-2.7; RB-2.6's ``ci.yml`` also checks the pins
of the other flavour, and only warns when they are stale or missing. The
monthly refresh of the macOS SDKs updates RB-2.6's qt5 SDKs; the qt6 SDKs
are updated by hand (``macos_sdk_build.yml``, flavour ``qt6``). A push to
RB-2.6 that changes ``tools/sdk-pins.txt`` publishes the qt5 SDKs of
RB-2.6 and the qt6 SDKs of every branch, on macOS and on Linux. The Linux
``:latest`` tag moves once every archive of that publish is up, of both
flavours: when one of them fails, it moves when that job is re-run.

Linux packages
--------------

``linux_packages.yml`` builds the Linux portable archives, x86_64 and
aarch64, natively on GitHub's ``ubuntu-24.04`` and ``ubuntu-24.04-arm``
runners. The Linux distribution baseline is Rocky Linux 9 (EL9, glibc 2.34,
VFX Reference Platform CY2027).

The SDK image
~~~~~~~~~~~~~

All of Natron's dependencies are built in the Rocky Linux 9 SDK Docker image
(``tools/docker/natron-sdk-rockylinux``, with ``ROCKY=9``; GCC 14 from
``gcc-toolset-14``, Python 3.11, Qt 5.15.19, PySide2 5.15.19; the qt6
flavour: Python 3.13, Qt 6.12.1, PySide6 6.12.1, `The SDK flavours`_; see
``INSTALL_LINUX.md``), published as
``ghcr.io/natrongithub/natron-sdk-rockylinux9``.

- **The SDK hash.** ``.github/workflows/linux_sdk_hash.sh`` hashes the git
  tree entries of everything the SDK build uses:
  ``tools/jenkins/include/scripts/build-Linux-sdk.sh``,
  ``tools/jenkins/include/scripts/pkg``, ``tools/jenkins/include/patches``,
  ``tools/jenkins/sdk-common.sh`` (the settings that the SDK build shares
  with the Natron build scripts, which source it through ``common.sh``) and
  ``tools/docker/natron-sdk-rockylinux`` (first 16 hex digits of the
  sha256). ``common.sh``, ``compiler-common.sh`` and the other Natron build
  scripts are not part of it: the package job runs them from its own
  checkout, not from their copies in the image. It is the SDK's definition
  key (``linux_sdk.sh key``).
- **The pin.** ``linux_packages.yml`` builds in the image that
  ``tools/sdk-pins.txt`` pins for its branch and each arch, a line
  ``<branch> linux-<arch> natron-sdk-linux-<arch>-<key>-<YYYYMMDD>-<run>
  <digest>`` (``<branch>``: ``linux_sdk.sh branch``, the base branch of a
  pull request, the branch of a push, the branch that a release tag was
  made from, else the ``RB-X.Y`` of the commit's ``Global/Macros.h``;
  ``<arch>``: ``x86_64`` or ``aarch64``; ``<digest>``: the 64 hex digits of
  the image's sha256 digest). The lines of the other branches are ignored.
  The run fails, with the way out, when the line is missing or when the key
  in the id is not the commit's (``linux_sdk.sh pin``, in its first job,
  ``build_key``; ``ci.yml`` checks it on every pull request too), or when the
  registry has no image of that digest (its ``sdk`` job). The package job
  pulls ``<image>@sha256:<digest>``, which checks the image's content, and
  never builds or updates it. As for macOS (`The macOS SDK`_), a change of
  the definition and the pin of the SDK built from it go in the same pull
  request. The file is forward-merged as it is: RB-2.7's lines are added by
  a pull request on RB-2.6. Its qt6 lines are printed by ``linux_sdk.yml``
  run on RB-2.6 with flavour ``qt6`` (`The SDK flavours`_); a run on a
  branch made from the forward merge into RB-2.7 also works, with
  ``pins_branch`` ``RB-2.7``, whose flavour the default flavour then takes
  (that branch's ``Global/Macros.h`` may still have RB-2.6's version). A
  later change of the definition on RB-2.6 makes them stale: RB-2.6's
  ``ci.yml`` warns at once, and RB-2.7 fails from the next forward merge.
- **Only linux_sdk.yml builds the image**, by hand on the branch that changes
  its definition (or on any branch, with ``rebuild``), once the maintainer
  has staged and uploaded the source of that commit to SourceForge: the image
  is public as soon as it is pushed, so its source comes first, and the
  ``plan`` job fails, before anything is built, unless the mirror has it
  (``source-archive.sh staged``, :doc:`sdk-source-mirror`). It builds the image of
  the key when the registry has none (``:<key>-amd64`` and ``:<key>-arm64``,
  and ``:<key>``, multi-arch), or always with ``rebuild``: from scratch, with
  the newest Rocky Linux 9 base image and packages, without the layer cache.
  Otherwise it reuses the image of the key. Then it gives each arch's image a
  tag that is never moved, ``:<key>-<YYYYMMDD>-<run>-<arch>``, and prints the
  two pin lines in its summary; the branch commits them (a re-run of that run
  keeps the tag, and fails if the image of the key has changed since). A later
  ``rebuild`` moves ``:<key>-<arch>``, never a pinned image. The image is
  public: anyone can ``docker pull`` it without logging in; only pushing needs
  a token. The registry's SDK images are never deleted (only the stages are,
  below, and, by hand, the images built before they had the directions to
  their source, ``linux_sdk.sh delete-unsourced``, :doc:`sdk-source-mirror`):
  they are the exception to the 30-day retention of the SDKs (`The
  SDK releases`_), and so are the older versions that a moved tag
  (``:<key>-<arch>``, ``:<key>``, ``:latest``, ``:buildcache-<arch>-<stage>``)
  leaves untagged.
- **Stages.** The whole SDK takes longer than the 6 hours a GitHub-hosted job
  may run, so ``tools/docker/natron-sdk-rockylinux/split-stages.sh`` splits
  its Dockerfile into stages (``STAGE_ENDS="git libheif ffmpeg"``), each built
  by one job (``sdk_stage1`` to ``sdk_stage4``, then ``sdk_final``) of
  ``linux_sdk_stage.yml`` (called by ``linux_sdk.yml``) and pushed as
  ``:<hash>-<arch>-stage<N>``. A stage that already exists (a re-run) isn't
  rebuilt. The stages reuse the layers of earlier builds through a registry
  cache (``:buildcache-<arch>-<stage>``), which every build updates (the SDK
  is only built by hand, on the branch that changes it). Changing
  ``STAGE_ENDS`` changes the hash, and the number of ``sdk_stage<N>`` jobs in
  ``linux_sdk.yml`` must match it. Only the next stage of the same build
  reads a stage, and the stages carry no directions to their source, so they
  are pruned automatically: once ``sdk_final`` has pushed the final images,
  the ``delete_stages`` job (``linux_sdk_prune.yml``, ``linux_sdk.sh
  delete-stages -x -d 2 -n 200 <image key>``, ``qt6-<key>`` for a qt6
  image) deletes the stages of the run's image key,
  and those of every other key last pushed 2 days ago or more, which a build
  that failed or was cancelled left. A stage's age counts from its last
  push, not from the end of its run: the stages of a run that failed an hour
  ago are deleted if they were pushed 2 days earlier. A newer stage of
  another key stays, since a stage job that is re-run reads the stage before
  it; once the stage before it is deleted, a re-run of that job fails, and a
  new dispatch rebuilds the missing stages from the layer cache.

  The prune deletes a package version only if all its tags are stage tags,
  with the untagged platform and attestation manifests of its index, those
  first and the index last (a run stopped halfway leaves the index, which
  the next prune finds). It keeps every other version: the final and dated
  SDK images, ``:latest`` and the layer cache. The registry's SDK images are
  never pruned (the 30-day retention applies only to the archives on the
  ``linux-sdk`` release, see above). It also keeps every manifest that a kept
  version lists: another key's stage (two keys whose first stages are the
  same share them), a final or dated image, ``:latest``, or the older
  version of a moved tag; a stage that a kept version lists is kept with its
  own manifests. It deletes nothing while another ``linux_sdk.yml`` run is
  queued or in progress (that run may read the stages; the next prune
  deletes them), checked before and again just before the first deletion,
  or if it can't read a manifest or the runs. A build dispatched while a
  prune is deleting can still find a stage of its key that the prune then
  deletes, and fail at the next stage: dispatch it again. A version already
  deleted counts as deleted, and the job's log lists every version it
  deletes, and every stage it keeps for its age.

  Each deletion is one request of the 1,000 an hour that ``GITHUB_TOKEN``
  may make, which every workflow of the repository shares, so a prune
  deletes at most 200 package versions (whole stages: an index with its
  manifests) and says how many stages it left; the next prune deletes them.
  ``linux_sdk_prune.yml`` also runs weekly, on Wednesdays, for what a prune
  left (the stages 2 days old or more). ``GITHUB_TOKEN`` deletes them with
  the Admin role of NatronGitHub/Natron in the package's *Manage Actions
  access*; without it, the job fails, and so does the ``linux_sdk.yml`` run
  that called it, but its SDK images and pin lines are unaffected. To see
  what is left, dispatch ``Linux SDK stage prune`` (``linux_sdk_prune.yml``)
  by hand: it is a dry run by default, which lists what it would delete;
  unchecking ``dry_run`` deletes it, with the same checks (``min_age_days``
  0: every stage, whatever its age; ``max_deletions``: the limit).
- **The directions to its source.** ``build.sh`` runs
  ``tools/license/source-archive.sh collect -S`` and puts its
  ``SOURCES.txt`` into the image as ``/opt/Natron-sdk/SOURCES.txt``, with
  the manifest as ``/opt/Natron-sdk.sources.tar.xz`` and the label
  ``org.natrongithub.sdk.sources``, which names the file and the
  ``Natron-<commit>/`` folder on SourceForge (:doc:`sdk-source-mirror`).
- **The archive.** On a push to RB-2.6 that changes the pins,
  ``linux_sdk.yml``'s ``publish`` job archives the ``SDK_HOME`` of each
  pinned image on the ``linux-sdk`` release as ``<id>.tar.zst`` (`The SDK
  releases`_), with the image's two files next to it, unless it is there
  already; then its ``latest`` job moves ``:latest`` to the two pinned
  images. Only RB-2.6 publishes, the SDKs of its lines: the plug-in
  repositories build against the archive that RB-2.6 pins at the Natron
  commit they pin (`The SDK releases`_). Its retention keeps the archives of
  the SDKs that a line of ``tools/sdk-pins.txt`` (of any branch) or a
  release tag pins.

The archives and their tests
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

- **package**: ``tools/jenkins/launchBuildMain.sh`` runs in the SDK image,
  with the ``tools/jenkins`` scripts of the commit being built (not the
  copies in the image). It builds Natron and the plug-ins with CMake (the
  plug-ins from their branches, ``Global/plugin-branches.sh``, or from their
  ``Natron-<version>`` tags for a release tag), runs the bundled unit tests,
  and makes the portable archive, ``*-no-installer.tar.xz``.
  ``build-Linux-installer.sh`` checks the bundle (``checkBundle``): system
  libraries and symbol versions no newer than Rocky Linux 9.0. The job also
  fails if the archive has Python caches under ``Plugins/``, and
  writes ``Natron-Linux-<arch>-commits.txt``, the commits of Natron and of
  each bundled plug-in. ``tools/utils/sdk_usage_linux.py`` then reports,
  in the SDK image, which packages of the SDK the archive uses. The packages
  are the steps of ``build-Linux-sdk.sh``, and each step's install manifest,
  ``SDK_HOME/var/log/Natron-Linux-<arch>-SDK/<step>-files.txt.xz``, lists the
  files that it installed (a file listed twice belongs to the step that
  wrote it last). A package is used when the archive bundles or links one
  of its ELF files (``readelf -d``), when the build uses its data or static
  libraries, when the build scripts run its tools, with the packages that
  these tools link, or when it only builds the SDK itself (perl, autoconf,
  the NVENC headers..., a table of the script); every other package is
  listed with the chain of dependencies that pulls it in from a used one
  (the libraries that its files link, and its pkg-config ``Requires``). The
  report also counts the SDK's files that no manifest lists (installed with
  their old modification times). It goes into the job summary and the
  artifact ``sdk-usage-Natron-Linux-<arch>``; it never fails the job. It
  runs anywhere on an extracted SDK archive and a portable archive:
  ``sdk_usage_linux.py --root <dir> [--readelf llvm-readelf] <archive>``,
  ``<dir>`` being where the SDK archive was extracted (it holds
  ``opt/Natron-sdk``).
- **test**: Natron-Tests (``master``) on the archive, in a clean
  ``rockylinux/rockylinux:9`` container with only the system libraries that
  the archive never bundles (``tools/docker/natron-test.sh``): this checks
  that the archive is self-contained and runs on the oldest supported
  distribution.
- **test_latest**: the same suite directly on the latest Ubuntu runners
  (``ubuntu-26.04`` and ``ubuntu-26.04-arm``; ``natron-test.sh -H``), the
  archive extracted into a new directory and run with an empty ``HOME``, with
  the runtime libraries a desktop has (newer glibc, libstdc++, X11 and GL
  libraries than Rocky Linux 9's). The runner image has much
  more than a desktop, so only the Rocky Linux 9 job (and ``checkBundle``)
  catches a library missing from the archive.

**Hung tests.** The package tests of every OS (the bundled unit tests, the
Natron-Tests suite and the plug-in suites) run under
``tools/jenkins/run-with-backtrace.sh LIMIT COMMAND``, which ``common.sh``
also provides as the ``run_with_backtrace`` function. When the command still
runs at its limit, the script prints, on stderr, the backtraces of all the
threads of the programs under it (gdb on Linux and Windows x86-64, lldb on
macOS and Windows Arm64; the package jobs install them, except the Windows
zip test, whose renders get no backtraces), then stops the
whole command; it needs GNU's or uutils' ``timeout`` (uutils' is the default
``timeout`` of Ubuntu 25.10 and later; on macOS, ``gtimeout`` from MacPorts'
coreutils, since macOS's own ``timeout`` stops waiting when its child is
stopped). Natron-Tests' ``runTests.sh`` limits each render and
each custom test the same way when ``RUN_WITH_BACKTRACE`` names the script,
with ``TEST_TIME_LIMIT`` seconds (default 3600). On macOS with SIP enabled
(the tart VM, users' Macs), lldb can't attach to a program signed with the
hardened runtime without the ``get-task-allow`` entitlement:
``build-OSX-installer.sh`` re-signs ``Tests`` with it for its run (``Tests``
is removed before the package is sealed and notarized), while the DMG's
``NatronRenderer`` keeps its signature, so a hung render of the DMG is
stopped without backtraces there. GitHub's macOS runners have SIP disabled:
lldb attaches to any program, and the DMG's renders get their backtraces.
``run-with-backtrace_test.sh`` tests the script on Linux, macOS and Windows.

**Bundled libraries.** The archives bundle the SDK's libraries, but never the
system libraries that must match the user's system: glibc and the compiler
runtime, GLVND/Mesa and the GPU drivers, the core X11 and xcb client
libraries (libX11, libX11-xcb, libxcb, as in the `AppImage excludelist
<https://github.com/AppImageCommunity/pkg2appimage/blob/master/excludelist>`_),
ALSA. The xcb extension and xcb-util libraries and libxkbcommon,
which a desktop doesn't always have, are bundled. The full list, and
what ``checkBundle`` checks, is in ``INSTALL_LINUX.md`` ("Runtime requirements
of the Linux binaries"); keep both in sync with ``build-Linux-installer.sh``.

The natron_testing pre-release
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

`natron_testing <https://github.com/NatronGitHub/Natron/releases/tag/natron_testing>`_
is a rolling public pre-release with the latest weekly packages of RB-2.6
and their Natron-Tests results, under stable names (the branch name, no
date or commit), for testers and for local runs of the plug-in tests. Every week, and on
each manual run, each package workflow replaces its own assets
(``.github/workflows/attach_to_prerelease.sh -r``):

- ``linux_packages.yml``: ``Natron-RB-2.6-Linux-<arch>.tar.xz`` (x86_64
  and aarch64), ``Natron-RB-2.6-Linux-<arch>-commits.txt`` (the commits of
  Natron and of the bundled plug-ins) and, last, ``natron_testing-commit.txt``
  (the Natron commit; the tag itself doesn't move);
- ``macos_arm64.yml`` and ``macos_x86_64.yml`` (through ``macos_dmg_publish.yml``):
  ``Natron-RB-2.6-macOS-arm64.dmg`` and ``Natron-RB-2.6-macOS-x86_64.dmg``;
- ``build_installer.yml``: ``Natron-RB-2.6-Windows-<arch>-Setup.exe`` and
  ``Natron-RB-2.6-Windows-<arch>.zip`` (x86_64 and arm64);
- for each package ``<name>``, its Natron-Tests results:
  ``<name>-tests-summary.txt`` (the counts), ``<name>-tests.txt`` (every
  test) and ``<name>-tests-failures.zip`` (the images of the failed and known
  failing tests; deleted when a run has none). Linux publishes the results of
  the Rocky Linux 9 container.

Each package and zip has a ``.sha256`` next to it, and each package
``<name>`` a ``<name>-commit.txt``: the Natron commit, the build name (with
its date) and the URL of the run that built it, one per line. The conditions
are the same in every workflow:

- only runs on RB-2.6, weekly (``schedule``) or by hand
  (``workflow_dispatch``), never pull requests, tags or other branches;
- only with Natron-Tests ``master`` (not a ``natron_tests_ref`` under test);
- a package is published only if it was built and its Natron-Tests job
  passed (Linux: on Rocky Linux 9 and on the latest Ubuntu; Windows: x86_64
  and arm64): every test passed or is a known failure. A package is always
  published with its test results, so the results on the release are always
  those of the package there. A run that fails leaves the previous assets;
- all or nothing per workflow: a matrix job passes only if every
  architecture passed, so both Linux archives always match
  ``natron_testing-commit.txt``. Only the architectures that the run built
  are replaced: a manual ``build_installer.yml`` run with the default
  ``msystem`` (UCRT64) publishes only x86_64, and arm64 keeps its older
  assets, whose ``-commit.txt`` gives their run.

Each workflow publishes one run at a time (the publish job's ``concurrency``
group, one per workflow). The runs themselves are grouped per workflow, event
and ref, so a weekly run and a manual run can build at the same time; the
second to finish waits for the first to publish. Each new file is uploaded
under a temporary name, ``uploading-<run>-<name>``, and replaces the asset of
its name only once every file of the publish is up (``sdk_release.sh
replace``): the old assets are renamed ``replaced-<run>-<name>``, the new ones
get their names, then the old ones are deleted, and a failed rename puts the
old ones back. A publish that fails leaves the previous assets in place, with
the new files as ``uploading-<run>-<name>`` next to them; a run cancelled
during the few seconds of the swap, or a publish whose deletions GitHub
refuses three times (a warning, the new files being in place), may leave some
names as ``replaced-<run>-<name>``. The next publish of those names deletes
these leftovers; delete by hand those of a dated name, which is not published
again. Only a download during the swap may fail.

A ``macos_arm64.yml`` run with the ``dmg`` input (a DMG built elsewhere,
e.g. in a ``tools/tart`` VM) builds nothing and never publishes to
natron_testing.

The workflows create the release (and its tag) only if it is missing, and
never change its title or description, which are maintained by hand. The
Linux archives download without a token: ``render_soak.yml`` and
``project_python_roundtrip.yml`` use them, and so can a local run of a
plug-in's tests (see :doc:`../devel/guitesting`).

The natron-weekly pre-release
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

`natron-weekly <https://github.com/NatronGitHub/Natron/releases/tag/natron-weekly>`_
keeps the same packages and test results, dated: the jobs above
also upload them as ``Natron-RB-2.6-<OS>-<arch>-<YYYYMMDD>-<commit><suffix>``
(the UTC date of the build, at its start: the ``key`` or ``build_key``
job), each with its ``.sha256``, with
``-tests-failures.zip`` for the unit-test failures (as on natron_testing),
and ``-build-key.txt`` and ``-build-inputs.txt`` last. ``sdk_release.sh prune``
then deletes the builds of that platform and architecture uploaded more than
30 days ago, but always keeps the two newest (a build is all the assets of
one ``<date>-<commit>``). natron_testing keeps only the latest, under its
stable names. Each package job publishes to both releases through
``.github/workflows/publish_weekly.sh``, which uploads the build key last on
natron-weekly, where it marks the build as complete (on natron_testing it goes
up with the package). With ``-S``, it first sends the package's
corresponding source to the ``natron-sources`` and
``natron-sources-upstream-<N>`` releases (a failure stops the job before the
package is uploaded) and, last, deletes the ``natron-sources`` folders of the
commits that have nothing published any more; when it can't list the published
commits, or the list is empty, the job fails and nothing is deleted, and a
failed prune fails it too (:doc:`sdk-source-mirror`).
``publish_weekly_test.sh`` tests it with a fake ``gh``, in ``ci.yml``.

The page of natron-weekly starts with a table of links to the latest build of
each platform (the stable names of natron_testing). The text is maintained by
hand, with ``gh release edit natron-weekly --notes-file <file>``, and
``publish_weekly.sh`` has a copy, for the page that it makes if the release
doesn't exist: change both.

.. _maint-tutorial-projects:

The tutorial projects
~~~~~~~~~~~~~~~~~~~~~

Each tutorial comes with a project that the reader downloads: a zip file with
the ``.ntp`` files (a start and an end state, or one), the assets that its
generator makes and empty folders for the footage that the page says where to
download. A generator is a Python script, ``make_*.py``, kept in git next to
its tutorial in a folder whose path has "tutorial" in it, that builds the
project under NatronRenderer, headless; no ``.ntp`` is kept in git. The
tutorial's download is the zip file that the generator writes, or
``<name>.zip`` for ``make_<name>.py``. Every file path in a tutorial project
is relative to it (``[Project]/...``).

The ``tutorials`` job of ``linux_packages.yml`` makes them with the x86_64
archive's NatronRenderer, so that they are saved in the format of that build.
``tools/tutorials/make_tutorial_projects.py`` finds the generators of
Natron's ``Documentation/`` and of the four bundled plug-in repositories (at
the commits of the build key, or their ``Natron-<version>`` tags on a release
tag): every ``make_*.py`` whose path has "tutorial" in it, outside hidden
folders and submodules. It runs each one in a new empty folder (NatronRenderer
``-t`` passes no argument to the script, so a generator saves its files in the
current folder). The zip files that the generator writes are its tutorials'
downloads; a generator that writes none has its whole folder zipped as
``<name>.zip``. ``tools/tutorials/check_tutorial_project.py`` then checks
every ``.ntp`` of every zip file: it fails on an absolute path in the file's
bytes (the folders of the run, the home folder, NatronRenderer's folder, or a
path under a usual root such as ``/home/`` or ``C:\Users\``), and it loads
the project with NatronRenderer, from the folder where the zip file is
extracted, failing if the load fails or reports errors, or if a file
parameter that is not at its default value holds a path that doesn't start
with a ``[Variable]``. It loads the project with a new home folder, so that
the user's settings, ``init.py`` and plug-in paths play no part. The names of
the zip files may use only letters, digits, ``.``, ``_`` and ``-``, because
they become release asset names; a run that finds no generator at all fails.
Each generator runs with ``SOURCE_DATE_EPOCH`` set to the time of the last
commit that changed it, which dates the project, the images that it renders
with WriteOIIO and the entries of the zip files that the runner makes
(openfx-misc's generators write theirs, with a fixed date). The same
generator, with the same helper and input files, and the same NatronRenderer
build give byte-identical zip files: an unchanged week and a re-run publish
the same files, and so, as a rule, does a week where only other files of the
plug-ins' repositories changed. A new commit of Natron changes every zip
file, because a project saves the commit of the Natron that made it. The job
checks out the history of the repositories, without which git can't tell when
a generator last changed.

Natron 2.5 saves the absolute folders of the ``[Project]`` and ``[OCIO]``
variables in a project (and the install paths of the PyPlugs it uses), so a
project saved there fails the byte check; Natron 2.6 saves none of them. The
generators therefore need the NatronRenderer of Natron 2.6 or later. They
load the saved project again to check it, ``[Project]`` included.
openfx-misc's tutorial generators share these steps in
``doc/tutorial_project.py``. The User Guide's own tutorials have theirs next
to their pages, ``Documentation/source/guide/make_<page>-tutorial.py`` for
``tutorials-<page>.rst``, and share
``Documentation/source/guide/tutorial_project.py``, which is kept in step
with openfx-misc's. These generators write no zip file, so the runner zips
their folder as ``<page>-tutorial.zip``, the same names as openfx-misc's
``<plug-in>-tutorial.zip``; each folder holds a ``README.txt`` that says
which files stand in for the reader's own and where those go. Both helpers
work the same way: ``start_project`` saves the empty project before the
nodes are created, so that ``[Project]`` is the project's folder while the
Read nodes are made; ``finish_project`` saves it once they are; and
``load_project`` loads it again and checks it. The tutorials job uses the
NatronRenderer built from the same commit (on an unchanged week, the
natron-weekly archive of that commit).

Both scripts are tested by ``test_tutorial_projects.py``
(with a fake NatronRenderer), in ``ci.yml``. Run them locally with a built
NatronRenderer::

    python3 tools/tutorials/make_tutorial_projects.py run \
        --renderer /path/to/NatronRenderer --out /tmp/tutorials \
        Documentation /path/to/openfx-misc
    python3 tools/tutorials/check_tutorial_project.py \
        --renderer /path/to/NatronRenderer /tmp/tutorials/<tutorial>.zip

The ``tutorials_publish`` job publishes them when every generator passed,
and only the zip files that ``tutorials.txt`` lists:

- On RB-2.6's weekly and manual runs, once the natron_testing job has
  published the packages: each ``<tutorial>.zip`` replaces
  ``Natron-RB-2.6-tutorials-<tutorial>.zip`` on natron_testing, and goes to
  natron-weekly as ``Natron-RB-2.6-tutorials-<YYYYMMDD>-<commit>-<tutorial>.zip``,
  pruned as the packages (30 days, the two newest kept). Each has its
  ``.sha256``. A tutorial that is no longer made is deleted from
  natron_testing; its dated copies on natron-weekly age out with the prune.
- On a ``v<X.Y>.*`` tag (the pre-release tags, and the run by hand on a
  stable tag): the zip files are attached to the release of the tag, and
  replace those of the rolling ``tutorials-<X.Y>`` pre-release, under their
  stable names ``<tutorial>.zip``, which the tutorial pages link
  (``https://github.com/NatronGitHub/Natron/releases/download/tutorials-2.6/<tutorial>.zip``).
  A tutorial that is no longer made is deleted from ``tutorials-<X.Y>``. The
  zip files of ``tutorials-<X.Y>`` are replaced at every ``v<X.Y>.*`` tag
  until a stable ``v<X.Y>.<Z>`` tag exists (``v2.6.0``), then at stable tags
  only: the projects are saved by the Natron of the tag, and a later
  pre-release that saves projects in a newer format must not replace the
  files that the users of the stable release download (a pre-release tag
  still gets them on its own release). A stable tag doesn't run
  ``linux_packages.yml`` by itself: its run by hand on the tag (see
  `Releases`_) is the one that replaces the ``tutorials-<X.Y>`` zip files.

The update feeds
~~~~~~~~~~~~~~~~

Natron's update check at launch reads two files, written by
``.github/workflows/version_feed.sh`` (the version of ``Global/Macros.h``,
the development status, the build number, the date and the commit). When a
file is missing (a 404), the check offers nothing.

- ``LATEST_VERSION.txt``, the latest stable release. ``release_feed.yml``
  uploads it to a stable release when its pre-release is turned into a
  release (see `Releases`_), with the build number 0 of the release builds.
  GitHub runs that workflow from the tag, so only the releases tagged after
  it was added get the file. Natron reads
  ``releases/latest/download/LATEST_VERSION.txt``, which redirects to the
  asset of the release that GitHub marks as the latest, so the pre-releases
  never change it. Natron 2.5 and older read
  ``https://natrongithub.github.io/LATEST_VERSION.txt``: the deployment
  workflow of the site,
  `jekyll.yml <https://github.com/NatronGitHub/natrongithub.github.io/blob/main/.github/workflows/jekyll.yml>`_,
  downloads the file from that URL before it builds the site, and deploys
  the site without it while the URL is a 404.
- ``LATEST_WEEKLY-<os>-<arch>.txt``, the latest weekly build of one
  platform, with the platform names of the dated packages
  (``Linux-x86_64``, ``Linux-aarch64``, ``macOS-arm64``, ``macOS-x86_64``,
  ``Windows-x86_64``, ``Windows-arm64``). Only snapshot builds read it, the
  file of their own platform. Each package job's ``publish_weekly.sh``
  replaces the file of its platform on natron-weekly after the package,
  under that stable name, which the 30-day pruning never deletes (it only
  deletes the dated names). A platform whose package failed keeps the feed
  of its last published package. natron-weekly must stay a pre-release
  (``publish_weekly.sh`` marks it as one again otherwise), so that
  ``releases/latest`` is the latest stable release.

A snapshot build compares its build date (``NATRON_BUILD_DATE``, which
``build-natron.sh`` sets from the date of the build) and its commit with
those of the weekly build, and is offered the newer of the two files. The
dialog links to the page of natron-weekly for a weekly build (`The natron-weekly
pre-release`_), and to the website for a stable release.

Windows
-------

Natron is never built with MSVC: CI and the packages use MSYS2 **UCRT64**
(gcc, x86-64). Native Windows on ARM64 uses MSYS2 **CLANGARM64**
(clang, libc++, LLVM's libomp) on GitHub's ``windows-11-arm`` runner:
``build_installer.yml`` builds its packages in the weekly and tag runs, next
to the x86_64 ones (and by hand with its ``msystem`` input); its package
repository is built by hand (the ``msystem`` input of
``build_pacman_repo.yml``), and ``windows_arm64.yml`` runs its unit tests by
hand. ARM64 isn't released yet: its weekly packages are published on
``natron_testing`` and ``natron-weekly`` only.

On x86-64, Natron, the plug-ins and Natron's own MSYS2 packages are built for
x86-64-v2 (``-march=x86-64-v2 -mtune=generic``: SSE4.2, POPCNT), Natron 2.6's
minimum processor, as on Linux, where the Rocky Linux 9 compilers default to
it; MSYS2's own default is ``-march=nocona -msahf``. ``CMakeLists.txt`` adds
the flags to Natron's build, ``tools/jenkins/build-plugins.sh`` to the
plug-ins', and ``tools/MINGW-packages/makepkg_natron.conf`` (which
``makepkg.sh`` and ``build_natron_package_repo.sh`` pass to
``makepkg-mingw``) to the package repository's. CLANGARM64 keeps the
compiler's defaults.

The package repository
~~~~~~~~~~~~~~~~~~~~~~

The plug-ins and the Windows package need packages that MSYS2 doesn't have, or
that Natron patches (``tools/MINGW-packages``: ``mingw-w64-natron_*``,
``osmesa``, ``freetype`` and ``qt5-base`` with Natron's fixes, …).
``build_pacman_repo.yml`` builds them into a pacman repository, by hand or on
``v*`` tags, and uploads it as an artifact (kept 14 days). It isn't published automatically:

1. Change ``tools/MINGW-packages`` and bump
   ``tools/MINGW-packages/windows_pacman_repo_version.txt`` (``YYYYMMDD-N``).
2. Run *Build pacman repo* on the branch, download its
   ``natron_package_repo-<version>`` artifact, and upload it as
   ``natron_package_repo-<version>.zip`` to the
   ``windows-mingw-package-repo`` release (``gh release upload
   windows-mingw-package-repo natron_package_repo-<version>.zip -R
   NatronGitHub/Natron``; CLANGARM64:
   ``natron_package_repo-clangarm64-<version>.zip``), with
   ``sdk_release.sh upload`` (it adds the ``.sha256``), after ``sdk_release.sh
   keep``, which tags the commit of its ``SOURCES.txt`` (`The SDK releases`_),
   then ``sdk_release.sh prune``, keeping the versions that RB-2.6 and RB-2.7 pin
   (``tools/MINGW-packages/README.md``): the retention rule of `The SDK
   releases`_. A branch or tag that pins an older version loses its zip after
   30 days, unless it is one of the two newest.
3. Run *Build Installer* on the branch, then merge it. Until the zip is
   published, every *Build Installer* run on that branch fails (a manual run can use
   the artifact instead, with ``pacman_repo_run_id``; the weekly run can't).

The packages are built against the MSYS2 of the day, so the repository must
also be rebuilt when MSYS2 moves under it, even if no PKGBUILD changed. On
both environments, OSMesa is osmesa-install's prebuilt archive with its own
LLVM, so MSYS2 LLVM updates don't affect it.
``tools/MINGW-packages/README.md`` has the full procedure, the list of
packages and when to rebuild.

.. _maint-overlay-check:

Checking the overlays against upstream
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Natron overrides some upstream packages: MacPorts ports in
``tools/MacPorts`` (see :ref:`maint-macos-overlay-reintegrate`) and MSYS2
packages in ``tools/MINGW-packages``. An override that upstream has moved
past goes unnoticed by the builds. On macOS, the overlay always wins, so a
stale port hides upstream's version updates and revision bumps. On Windows,
Natron's package is installed only while it is newer than MSYS2's (``vercmp``),
so an MSYS2 update replaces it and Natron's fix is lost (or, for the required
overrides, the repository installation fails).

``tools/check_overlays.py`` compares them with upstream. It needs only
Python 3.9 or later and git, neither ``port selfupdate`` nor an MSYS2
checkout: it makes shallow, sparse clones of `macports-ports
<https://github.com/macports/macports-ports>`_ and `MINGW-packages
<https://github.com/msys2/MINGW-packages>`_ with only the directories of the
overridden packages (a few seconds), and prints a Markdown report:

- a MacPorts port with ``Portfile.orig`` is stale when upstream's
  ``Portfile`` or ``files/`` changed: reintegrate it;
- a pinned port (``PINNED``) keeps its ``Portfile``, but needs action when
  upstream's ``Portfile`` or ``files/`` changed (refresh ``Portfile.orig`` and
  ``Portfile.patch``; a revision bump of upstream's, after a dependency's ABI
  changed, must reach ours too), and when upstream caught up with a port
  pinned ``ahead``: unpin it;
- a port without ``Portfile.orig`` needs action when upstream gets a port of
  the same name, in any category;
- on Windows, what CI installs is the published package repository: the
  script reads its ``natron.db`` from the zips that
  ``windows_pacman_repo_version.txt`` names (a few HTTP range requests, not
  the whole zips). When that fails, it uses the tree only, and that needs
  action too (one checklist line and a warning in the run), so that this
  check doesn't stop working unnoticed. A
  package whose published version differs from the tree's needs action
  (rebuild and publish the repository);
- an MSYS2 package with ``PKGBUILD.orig`` needs action when MSYS2's version
  is newer than or equal to the tree's or the published one (ours is then no
  longer installed), when MSYS2's ``PKGBUILD`` or files changed since
  ``PKGBUILD.orig``, or when it is missing from ``NATRON_REPO_OVERRIDES``.
  MSYS2's version is that of its ``PKGBUILD`` on the master branch, which
  its binary packages can lag behind. The ``mingw-w64-natron_*`` packages are
  compared, for information, with the MSYS2 package they are built from,
  except that a ``PKGBUILD`` that says "Keep pkgver equal to MSYS2's" (the
  LGPL builds of libheif and libtiff, whose DLLs replace MSYS2's in
  COMMERCIAL installers) needs action when MSYS2's is newer;
- for a component that the `VFX Reference Platform
  <https://vfxplatform.com/#reference-platform>`_ lists (the table at the top
  of the script), our version past the platform's
  needs action. Upstream's past it is a note on macOS (keep or pin ours, and
  backport upstream's fixes instead of reintegrating), but needs action on
  Windows, where MSYS2's newer package would replace ours. The caps follow the
  platform year of the branch's next release, which rolls with the calendar
  (``VFX_PLATFORM_YEAR``, CY2027 for 2.6): update it and the caps when that
  year changes, each January or when the release is planned for another
  year.

It exits with 1 when something needs action. Run it before a reintegration,
then ``sudo port selfupdate`` and ``check.sh`` only for what it reports::

    tools/check_overlays.py                      # temporary clones
    tools/check_overlays.py --upstream /tmp/up   # keeps the clones; delete them to refresh

The *Overlay check* workflow (``overlay_check.yml``) runs it every Saturday
on RB-2.6, writes the report to the job summary, and replaces the checklist
of the pinned *Overlay upgrades* issue with the items that need action (it
edits the issue body, it posts no comments). It only uses the issue that it
opened itself, and reopens it when it was closed and something needs action
again. The run is red while something needs action. Only RB-2.6 is checked:
the schedule runs on the default branch, and the issue is only updated from
RB-2.6, so RB-2.7's overlays are checked by hand (a manual run on RB-2.7
writes its report to the job summary). It reads upstream as it is on the
day, so it records no build key and is never skipped.

The Windows installer and portable zip
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``build_installer.yml`` (*Build Installer*) builds the Windows package with
``tools/jenkins/launchBuildMain.sh`` (CMake, GPL only), in UCRT64 on
``windows-2022`` and, in the weekly and tag runs (or with ``msystem``), in
CLANGARM64 on ``windows-11-arm``, with the package repository pinned by
``windows_pacman_repo_version.txt``. Windows has two separate downloads,
made from the same portable tree: the installer, ``<name>-Setup.exe`` (Inno
Setup: ``Natron.iss``, compiled with ``/DNatronSource=<tree>``, so the files
are compressed in it, ``/DNatronLicense=<file>``, the licence page written by
``build-Windows-installer.sh``, and ``/DGmicBundle=<name>``, the G'MIC bundle,
whose name has G'MIC's major version: ``GMIC4.ofx.bundle``), and the portable
zip, which users unzip and run in place (its files at its root, so that
*Extract All* makes one folder named after the zip; no Setup.exe in it). The
``win-installer`` job makes both, checks that the zip holds only the portable
tree and that its paths stay under ``MAX_PATH`` when extracted into a Downloads
folder, checks that every plug-in loads (``verify_plugin_loads.cpp``), runs the
bundle without MSYS2, installs, upgrades, runs and uninstalls Natron with the
Setup.exe, and compares the tree's file list and DLLs with the 2.6.0-alpha1
package (the ``compare-<installer>`` artifact). Before the build's packages
are uninstalled, ``tools/utils/sdk_usage_windows.py`` reports which packages
of the MSYS2 environment (``$MINGW_PACKAGE_PREFIX-*``: MSYS2's and the
package repository's) the extracted zip uses: those of the DLLs and programs that it
bundles or imports (``ntldd``, matched with the files of ``pacman -Ql``),
those whose data or static libraries the build uses, and those of the tools
that the build scripts run, with their dependencies; every other package is
listed with the chain of dependencies (``pacman -Qi``) that pulls it in from
an explicitly installed one; the meta-packages, which have no files
(``natron-build-deps-*``), are listed apart. The report goes into the job
summary and the artifact ``sdk-usage-<name>``; it never fails the job. The
job's other artifacts are the zip itself (so downloading it gives a zip that
holds the portable zip) and the Setup.exe (``<name>-Setup``). The build runs
in a short workspace path
(``D:/nbw``; ``C:/nbw`` on ``windows-11-arm``, which has no ``D:`` drive),
because of Windows' 260-character ``MAX_PATH``.

Both packages have a software OpenGL renderer in ``bin/mesa/``, for users
whose graphics driver is not good enough: the installer's *OpenGL Software
Renderer* component (``sgl``) copies its DLLs to ``bin/``, and users of the
portable zip may copy them by hand. The renderer is osmesa-install's
unmangled Mesa WGL build
(`osmesa-install <https://github.com/devernay/osmesa-install>`_), the Mesa
that Shadertoy's OSMesa is built from: ``opengl32.dll`` and the
``libgallium_wgl.dll`` that it loads, with the llvmpipe driver, LLVM (and on
x86-64 winpthreads) linked statically, so that they need only Windows system
DLLs. ``build-Windows-installer.sh`` downloads the release zip of the
architecture (UCRT64 for x86-64, CLANGARM64 for ARM64), checks it against
the sha256 that it pins with the release tag (``MESA_WGL_TAG``,
``MESA_WGL_SHA256``), puts the two DLLs in ``bin/mesa/`` and the zip's
``README.txt`` and licence files in ``docs/licenses/mesa-wgl/``.
``check-licenses.sh`` checks the licence entries of ``bin/mesa/`` as those
of ``bin/``. Mesa, LLVM and winpthreads are under permissive licences
(MIT, BSD, BSL 1.0, Apache 2.0 with LLVM Exceptions), so the DLLs are
left out of the source manifest. The ``natron-tests`` job prints the OpenGL
renderer that each plug-in GUI test got, from Qt's log, and fails unless
they are all llvmpipe.

Natron.exe doesn't import ``opengl32.dll``: ``Global/OpenGL32Imports.cpp``
defines the import pointers of the WGL functions that it calls. As it starts,
it loads ``bin/opengl32.dll`` if there is one, else the one that
``NATRON_OPENGL`` names, else the system's, unless a probe in a child process
(``Natron.exe --probe-opengl``) finds that the system's can't run the viewer,
and then the one of ``bin/mesa/`` (``Engine/OpenGLStartup.h``). ``Natron.exe
-b`` makes the same choice without the probe. Every later user of
``opengl32.dll``, Qt and the plug-ins included, gets that module.
NatronRenderer.exe still imports it.

The ``natron-tests`` job then runs Natron-Tests on Natron as users get it:
on a fresh runner that never had MSYS2 (``windows-latest``, or
``windows-11-arm`` for ARM64), it unzips
the portable zip with Windows' own ``tar`` into a new folder
(``C:\nt\<name>``) and
runs ``runTests.sh`` with the runner's Git Bash against the unzipped
``NatronRenderer.exe``. As on Linux, the job fails, and nothing is published,
if a test fails that isn't a known failure, or if a known failure passes
(``UNEXPECTED PASS``): ``.github/workflows/check_natron_tests.sh`` judges
the results.

macOS
-----

All macOS builds use MacPorts and the system (Xcode or Command Line Tools)
clang, never Homebrew (see :doc:`build-macos`). Natron 2.6 supports
macOS 14 Sonoma and later, on arm64 and x86_64: the release builds have a
deployment target of 14.0, and ``tools/tart/check-minos.sh`` checks that no
Mach-O file in the DMG (``minos``) needs a newer macOS. The CI job of
``ci.yml`` isn't shipped, so it targets the runner's macOS.

The DMGs on GitHub
~~~~~~~~~~~~~~~~~~

Every macOS release DMG is built on GitHub: ``macos_arm64.yml`` builds the
arm64 DMG on ``macos-15`` runners and ``macos_x86_64.yml`` the x86_64 DMG on
``macos-15-intel`` runners, both for macOS 14.0, with a MacPorts and OSMesa
SDK built for macOS 14.0. Both call ``macos_dmg.yml`` with their architecture
and runners (steps 1 to 3 below), then ``macos_dmg_publish.yml`` with their
architecture (the macOS 15 tests of step 3, and steps 4 and 5), apart from
``macos_dmg.yml`` because ``macos_sdk_build.yml`` also calls that one, and its
DMGs are never published:

- *Runners.* The build runner is pinned (``macos-15``, never ``macos-latest``)
  and is at most one macOS release above the deployment target, with Xcode
  16.4 and its macOS 15.5 SDK (``XCODE_APP`` in ``macos_sdk_definition.sh``): building
  for the previous macOS release is the well-supported case. The SDK and DMG
  jobs check it (``macos_sdk.sh check-runner``): they fail when the runner's
  macOS or the Xcode's macOS SDK is more than one release above the
  deployment target (after macOS 15 comes macOS 26), when that SDK is older
  than the target or no longer accepts it (its ``MinimumDeploymentTarget``),
  or when they can't read one of these versions; they check it before
  downloading the SDK. When the
  deployment target moves, move the build runners and ``XCODE_APP`` with it,
  then rebuild the SDKs (``macos_sdk_build.yml``, mode ``scratch``) and pin
  them. The tests run on the latest
  runners (``macos-26``, ``macos-26-intel``) and on macOS 15 (``macos-15``,
  ``macos-15-intel``); the x86_64 DMG's GUI tests run on ``macos-26``, under
  Rosetta (see **test** below).

1. **resolve**: the SDK that ``tools/sdk-pins.txt`` pins for the
   architecture (``macos_sdk.sh pin``), or, when ``macos_sdk_build.yml``
   calls it, the SDK that this run has just built. It fails, with the way
   out, when there is none or when it is stale: when its definition key (in
   its id) is not the one of this commit (`The macOS SDK`_). It finds the SDK
   on the ``macos-sdk`` release, or else as the artifact of the run that
   built it (``macos_sdk.sh where``).

2. **dmg**: on a fresh runner, the SDK is downloaded, checked against the
   pin's SHA-256 (one pass), with its sources (its ``<id>.sources.tar.xz``,
   or the ``sdk-sources`` of its artifact; the job fails without them),
   restored, Xcode 16.4 selected, and
   Homebrew moved out of ``/usr/local`` and ``/opt/homebrew``; OSMesa and LLVM
   (static libraries) are checked for minos 14.0 (``sdk-osmesa-llvm-minos.txt``),
   then ``provision.sh fixups build`` (``fixups`` installs nothing: it sets
   the port selections and a few symbolic links; the SDK's overlay is this
   commit's, its definition key being the same) runs ``launchBuildMain.sh`` (CMake,
   ``NATRON_MACOS_MIN``), makes the DMG with ``build-OSX-installer.sh``
   (whose licence step, ``collect -P``, lists a bundled port, or a port with
   a file of the same name, that the SDK keeps at a version that the build's
   ports tree no longer has, from the SDK's sources) and runs
   ``check-minos.sh``; the job also checks the architecture of
   ``Natron``. The ``-minos.txt`` list is uploaded even when the check fails:
   it names the files, and so the ports, built for a newer macOS.
   ``check-minos.sh`` can't see a link to a system library that macOS 14
   doesn't have (e.g. ``/usr/lib/libhvf.dylib``, which FreeType enables with
   a macOS 15.4+ SDK; the overlay's ``freetype`` disables it for a 14.0
   target): ``tools/tart/check-system-libs.sh`` does, and fails the job on a
   non-weak ``/usr/lib`` or ``/System`` library that isn't in
   ``tools/tart/macos14-system-libs.txt`` (the libraries of the DMG that passed
   Natron-Tests on a clean macOS 14; add one only after checking that macOS 14
   has it), and on a relative rpath or library load, which dyld would resolve
   against the current directory. ``tools/utils/sdk_usage_macos.py`` then
   reports which ports of the SDK the DMG uses: the ports of the files that
   it bundles or links, those whose data or static libraries the build uses,
   and those of the tools that the build scripts run, with what these tools
   need; every other port is listed with the chain of dependencies that pulls
   it in. The report goes into the job summary and the artifact
   ``Natron-macOS-<arch>-sdk-usage``; it never fails the job. It runs on a
   DMG and an SDK on any Mac: ``sdk_usage_macos.py --prefix <SDK>/opt/local
   [--port /opt/local/bin/port] Natron.dmg``, ``--prefix`` being where the
   archive of an SDK was extracted (its registry records ``/opt/local``).
   ``--port`` is optional: with it, the chains also follow the build
   dependencies, read from the ports tree of that MacPorts, which must have
   every port of the SDK, the overlay ports of ``tools/MacPorts`` included
   (the report lists the ports that it lacks); a local MacPorts tree can
   also differ from the SDK's, which changes the chains. On a COMMERCIAL
   DMG, the report counts the GPL ports as used and their ``-lgpl`` copies
   as unused.
   Except on tags, whose release builds start from their sources alone,
   Natron and the plug-ins compile through ccache (its pinned release binary,
   outside the SDK, through ``CMAKE_<LANG>_COMPILER_LAUNCHER`` in the
   environment). The cache is the artifact ``ccache-macos-<arch>`` (at most
   1500 MB, kept 15 days), not an Actions cache, which ``ci.yml``'s caches
   would evict within a day: every run starts from the newest one of its
   branch, else of the default branch, and the weekly and manual runs upload
   theirs. Deleting these artifacts forces a cold build.
3. **test**: Natron-Tests on another fresh runner of the latest macOS, against
   the DMG's ``Natron.app``, with Homebrew moved away and no SDK
   (``macos_dmg_tests.yml``, ``tools/tart/run-natron-tests.sh``).
   The x86_64 DMG's tests are split between two runners (``macos_dmg.yml``'s
   ``gui_test_runner``, ``run-natron-tests.sh``'s ``TESTS_PART``): ``test``
   runs the headless tests on ``macos-26-intel`` (the integration suite, and
   the plug-in suites without their GUI tests, which skip there), and
   ``test-gui`` runs the plug-in suites in full, GUI tests included, on
   ``macos-26``, where the x86_64 ``Natron.app`` runs under Rosetta (the job
   installs Rosetta if needed, and checks that ``Natron`` and
   ``NatronRenderer`` are built for the same architecture and that the app's
   ``natron-python`` runs as it; it downloads no example projects, which only
   the integration suite uses). On GitHub's ``macos-26-intel`` image, a GUI
   application that asks for a system icon hangs: the user's IconServices
   agent can't reach the window server, and restarting it doesn't help. The
   GUI job's results are the artifact ``Natron-macOS-x86_64-gui-tests``
   (``<dmg>-gui-plugins-<repository>.*``); both jobs must pass.
   ``test-macos15`` (in ``macos_dmg_publish.yml``, which ``macos_arm64.yml``
   and ``macos_x86_64.yml`` call with their architecture after
   ``macos_dmg.yml``) then runs the same tests on macOS 15, with results
   named ``<dmg>-macos15-tests.txt`` etc., once the DMG is built, even when
   the tests on the latest macOS failed. The ``macos15`` job
   (``wait_for_job.sh``, on a Linux runner) is its verdict: it fails if the
   tests ran on a runner and failed, and passes if they passed or if the job
   got no runner (none assigned after 3 hours on arm64, 2.5 hours on x86_64,
   which leaves the tests time to run within the gate's 350 minutes, under
   GitHub's 6-hour job limit; or the job ended without one). It polls the job
   instead of needing it, so publishing doesn't wait for a job queued for
   want of a runner; its late result, if any, is ignored. The run itself
   stays open until that job runs or GitHub drops it (up to 24 hours), which
   only delays the next run of the same event on the same ref
   (``concurrency``).
4. **release**: on pre-release tags only, if ``macos15`` passed, the DMG and
   the test results are attached to the GitHub pre-release.
5. **natron_testing**: on RB-2.6, weekly and by hand, if ``macos15`` passed,
   the DMG and its test results replace those of natron_testing (`The
   natron_testing pre-release`_), and are added, dated, to natron-weekly (`The
   natron-weekly pre-release`_). The macOS 15 results are published as
   ``<name>-macos15-tests-summary.txt``, ``-tests.txt`` and
   ``-tests-failures.zip``; a run without them deletes the earlier ones from
   natron_testing.

The macOS SDK
~~~~~~~~~~~~~

``macos_sdk_build.yml`` is the only workflow that builds or updates the
macOS SDKs; Natron's macOS builds (the DMGs, ``ci.yml``) use the SDK that
``tools/sdk-pins.txt`` pins, and never install or upgrade a port. The
plug-in repositories (openfx-io, openfx-arena, openfx-gmic) download the
SDK of the ``macos-sdk`` release that Natron's RB-2.6 line pins at the
Natron commit that their workflows pin (``SDK_BRANCH=RB-2.6 macos_sdk.sh
pin <arch> any``; openfx-gmic, from a full checkout, without ``any``), and
check the download against the pin's SHA-256; they are bumped as the Linux
SDK's users are (`The SDK releases`_).
For each architecture, ``macos_sdk_build.yml`` builds the SDK
(``macos_sdk_stages.yml``, which chains up to four stages of
``macos_sdk.yml``), then, for the branch's flavour, a DMG with it and
Natron-Tests on that DMG (``macos_dmg.yml``; `The SDK flavours`_), and
prints the lines of ``tools/sdk-pins.txt`` that pin the new SDKs in its job
summary.

- *What it is.* The MacPorts SDK of ``tools/tart/provision.sh``
  (``/opt/local``, ``/opt/osmesa``, ``/opt/llvm``, the overlay), for macOS
  14.0, with the Qt, PySide and Python of its flavour. The MacPorts binary
  archives of macOS 15 are built for macOS 15, so ``provision.sh`` runs with
  ``BUNDLE_ONLY_REBUILD=1``: it gives ``port`` the options ``os.major=23
  os.version=23.6.0``, after every port name, and installs MacPorts'
  archives of macOS 14 (``darwin_23``, built for 14.0), which are registered
  as such (``provision.sh``'s ``fixups`` step fails on a port registered for
  another platform). A ``port install`` or ``port upgrade`` run by hand in
  such an SDK needs the same options. The ports without such an archive are
  built from source: the overlay ports and the ports with other variants
  than the default ones, 36 ports on both architectures. Some ports get
  their own options (``MP_PORT_OPTIONS``): poppler is built without
  MacPorts' legacy support, which its Portfile turns on for macOS 14 and
  whose Apple files, under the APSL 2.0, can't go into the GPL DMG, and
  ImageMagick 7 with the SDK's MacPorts clang, rather than the older one
  that MacPorts would add for it. ``rebuild_target`` then rebuilds the ports whose files
  go into the DMG and that are still built for a newer macOS (none, with
  these archives). From scratch, the qt5 SDK takes about 4.2 hours of runner
  time on Intel and 2.3 hours on arm64, in one stage each, and the qt6 SDK
  about 8.5 hours in two stages on Intel and 2.5 hours in one stage on
  arm64. OSMesa and LLVM come
  from osmesa-install's archives for macOS 14.0, of the commit that
  ``tools/jenkins/macos-release.sh`` pins (else they are built with
  ``MACOSX_DEPLOYMENT_TARGET=14.0``).
  The stage that finishes warns (in the run summary) about the ports still
  built for a newer macOS after a rebuild (``rebuild_target.skip``, e.g.
  librsvg's Rust std objects).
- *Its id, its pin and when it is stale.* An SDK's id is
  ``natron-sdk-macos-<arch>-<key>-<YYYYMMDD>-<run>``: its definition key, the
  UTC date and the run that built it, so that an id is never built twice.
  The key (``macos_sdk.sh key``) hashes the git tree entries of what defines
  the SDK, and only that: the ports of ``tools/MacPorts`` (not its
  ``skills``, its other top-level files except ``sync.sh`` and
  ``macports-env.sh``, nor the ``Portfile.orig`` and ``Portfile.patch`` that
  only track upstream), ``provision.sh``, ``check-minos.sh``,
  ``tools/jenkins/macos-release.sh``, ``tools/jenkins/omp-probe.cpp`` and
  ``.github/workflows/macos_sdk_definition.sh`` (the Xcode and the
  ``provision.sh`` steps); not ``tools/sdk-pins.txt``, ``macos_sdk.sh``, nor
  the Natron build (``build-dmg.sh``, the rest of ``tools/jenkins``). A pin
  line is ``<branch> macos-<arch> <id> <sha256>``, the SHA-256 of
  ``<id>.tar.zst``; a build uses the lines of its branch (``macos_sdk.sh
  branch``, as for Linux, `The SDK image`_). A build whose commit's key is
  not the one in the pinned id fails, and so does the Linux job of
  ``ci.yml``, which checks both pins: run ``macos_sdk_build.yml`` on that
  branch and commit the lines it prints, in the same pull request as the
  change of the definition. The file is forward-merged as it is: RB-2.7's
  lines are added by a pull request on RB-2.6, printed by
  ``macos_sdk_build.yml`` run on RB-2.6 with flavour ``qt6``, or on a branch
  made from the forward merge into RB-2.7 with ``pins_branch`` ``RB-2.7``,
  as for Linux. An ``update`` starts from the SDK that the lines of
  ``pins_branch`` pin, or, without it, those of the flavour's branch
  (RB-2.7's for qt6 on RB-2.6); the first SDK of a flavour, which no line
  pins yet, is built with mode ``scratch`` or from ``from_<arch>``.
- *Update or scratch.* Mode ``update`` (the default) starts from the pinned
  SDK's full archive (``<id>-full``, with MacPorts' port archives), or from
  ``from_<arch>``, an asset of the ``macos-sdk`` release (for example an SDK
  made before the pins): ``port sync``, the pinned ports, ``upgrade`` of the
  outdated ports whose files go into the DMG, with the dependencies that
  ``port upgrade`` upgrades with them. The other build tools keep their
  installed version: the sources of the SDK, ``collect -S -P``, take the
  Portfile, patches and distfiles of such a port from the sources of the SDK
  that the update started from, when the ports tree has another version, and
  so does the licence step of the DMG (``collect -P``, with the SDK's
  sources) for the ports that own a file of the same name as a bundled one,
  for example xz-bootstrap's ``liblzma.5.dylib``. Then ``rebuild_target``
  runs; with a few upgrades, an update takes about an hour on arm64 and up to
  3 hours on Intel. Mode ``scratch`` rebuilds it. An
  update keeps the OSMesa it restores, and the ports built with the old
  Xcode: after changing the OSMesa pin or ``XCODE_APP``, use ``scratch``.
- *The monthly refresh.* On the first Wednesday of the month,
  ``macos_sdk_build.yml`` updates both pinned SDKs against the current ports
  tree on RB-2.6; when both DMGs and their Natron-Tests pass, it opens a
  draft pull request that bumps the pins. That run is its evidence: a pull
  request that a workflow opens starts no workflow run; marking it ready
  runs the pull-request CI with the new pins.
- *Publishing and retention.* An SDK is the artifacts ``<id>`` (the archive
  of the builds, its SHA-256 and the directions to its source) and
  ``<id>-full`` (with its own SHA-256) of the run that built it, kept 30
  days. On a push to RB-2.6 or RB-2.7 that changes ``tools/sdk-pins.txt``,
  the ``publish`` job copies the SDKs that the branch's lines pin and that
  are still artifacts to the
  ``macos-sdk`` release, the full archive first (`The SDK
  releases`_), with ``<id>.SOURCES.txt`` and ``<id>.sources.tar.xz``, then
  prunes it: the SDKs older than 30 days go, except the two newest of each
  architecture (so the newest SDK of each architecture stays, whatever its
  age, after its artifact has expired) and every SDK that a line of
  ``tools/sdk-pins.txt`` (of any branch) pins. The SDK of a
  release is never deleted: a ``v*`` tag's ``tools/sdk-pins.txt`` records
  the SDK that the release was built with, and the retention keeps the SDKs
  that the tags pin, for the release's bug-fix builds.
- *Deadlines, save and resume.* A GitHub job may run 360 minutes. Each
  stage runs ``provision.sh`` until it is done or until its budget
  (``BUDGET_MINUTES``, 325 minutes after the job started), then stops it
  (``macos_sdk.sh run``, exit status 3), saves the whole state
  (``macos_sdk.sh save``: ``/opt/local`` with MacPorts' build
  directories, OSMesa and LLVM, the done markers of ``provision.sh``) as an
  ``sdk-state-<arch>-<N>`` artifact (3 days), and the next stage restores
  it and resumes: the step that was interrupted is run again, and MacPorts
  resumes its build. The last stage fails if the SDK still isn't finished:
  add stages to ``macos_sdk_stages.yml``.
- *Bounds.* An update that isn't finished after ``UPDATE_MAX_STAGES``
  stages (3, in ``macos_sdk.yml``) fails: it has then taken longer than a
  rebuild from scratch on Intel (one stage for qt5, two for qt6). Keep it more than the stages
  of a rebuild from scratch. MacPorts' ``rev-upgrade``, which finds the ports whose
  files link a missing library, never runs by itself and only reports
  (``revupgrade_autorun no`` and ``revupgrade_mode report``, set by
  ``provision.sh``'s ``macports_conf`` step): left to itself, it runs after
  every install and upgrade and rebuilds such ports from source, after each
  port that the ``rebuild_target`` step rebuilds, so that a stage can get
  through only one port. ``rebuild_target`` runs it before its rebuilds:
  every broken port is rebuilt from source, once, with the others: those
  whose files go into the DMG, and the build tools (for example one that
  the update left at its installed version, and whose dependency changed).
  It runs it again after its rebuilds, where any broken port fails the
  step. The failure names the ports in the run's error, and the step's log
  (``rebuild_target.log`` in the ``sdk-logs-<arch>-stage-<N>`` artifact)
  lists their broken files and the libraries they miss. `Recovering the
  macOS SDK`_ gives the way out.

Recovering the macOS SDK
~~~~~~~~~~~~~~~~~~~~~~~~

When the SDK stages of ``macos_sdk_build.yml`` fail, the error of the failed
stage says which case it is (the DMG workflows only use the pinned SDK, and
fail before building when it is missing or stale, with the way out in their
error):

- *The update is not finished after three stages* (``UPDATE_MAX_STAGES``),
  or *ports with broken links* after an update, even after their rebuild
  from source: rebuild the SDK
  from scratch. Run ``macos_sdk_build.yml`` by hand on the same branch with
  mode ``scratch`` (*Actions*, the workflow, *Run workflow*; or
  ``gh workflow run macos_sdk_build.yml --ref <branch> -f mode=scratch``).
  For qt5, that takes about 4.2 hours on Intel and 2.3 hours on arm64, in
  one stage each (qt6: about 8.5 hours in two stages on Intel, 2.5 hours in
  one on arm64), then builds the DMGs and runs their tests. Commit the pin
  lines it prints. The update that failed left nothing behind: a stage that
  fails saves no SDK, and the builds keep the SDK they pin.
- *Ports with broken links* after a rebuild from scratch: the broken links
  come from the MacPorts ports tree or from the overlay, and another rebuild
  won't help. The error names the ports, and the stage's
  ``rebuild_target.log`` lists their broken files and the libraries they
  miss. Fix the cause: the overlay port that changed a library's install
  name, a port of the tree whose binary archive is out of date with its
  dependencies (rebuild it from source in ``provision.sh``, or wait for
  MacPorts to bump it), or a port that the SDK no longer needs (uninstall it
  in ``provision.sh``'s ``update`` step), then run with mode ``scratch``
  once more.
- *The SDK is not finished after the last stage* of a rebuild from scratch:
  the SDK grew (more ports, or ports built from source), and
  ``macos_sdk_stages.yml`` needs another ``sdk-N`` stage.

Re-running the failed stage resumes the same state: it helps only when the
stage failed for another reason (a network error, a runner lost).

Rebuild only what failed:

- A failed DMG build or DMG test doesn't call for a new SDK: the SDK stages
  succeeded and saved it, and the run still prints its pin line, with the
  DMG result. When the cause is in Natron or Natron-Tests, commit that pin
  line with the fix: the pull request's CI builds and tests the DMG with
  it. Re-run the failed DMG jobs alone (``gh run rerun <run> --failed``)
  when they failed for another reason (a network error, a runner lost).
  Only a fix that changes what defines the SDK makes it stale and calls for
  a new one.
- When one architecture's SDK failed, run ``macos_sdk_build.yml`` again for
  that architecture only (``-f arch=x86_64`` or ``-f arch=arm64``), and
  keep the other's pin line from the run where it succeeded.

tart: one-time validation
~~~~~~~~~~~~~~~~~~~~~~~~~

``tools/tart`` (on a maintainer's Apple Silicon Mac, `tart
<https://tart.run>`_ VMs of macOS 14) is not part of the release path. It was
used once, to validate the GitHub-built arm64 DMG on a clean macOS 14 before
switching to it: Natron-Tests in a clean macOS 14 VM
(``natron-test.sh``), and the GUI and NatronRenderer on that DMG. It stays a
maintainer tool, to check a DMG on the oldest supported macOS or to build an
arm64 DMG locally; see ``tools/tart/README.md`` and :doc:`build-macos`.

OSMesa
------

Natron's software OpenGL renderer (for Shadertoy and the other OpenGL
plug-ins on machines without a GPU) is OSMesa, built by `osmesa-install
<https://github.com/devernay/osmesa-install>`_ as static, mangled libraries
(``libMangledOSMesa32``) with LLVM's llvmpipe driver. Each platform gets it
differently:

- **Linux**: the SDK step ``tools/jenkins/include/scripts/pkg/osmesa.sh``
  installs osmesa-install's prebuilt archive of its architecture
  (``linux-x86_64`` or ``linux-aarch64``, release
  ``osmesa-mesa-25.0.7-llvm-19.1.7-r3``; ``OSMESA_ARCHIVE_TAG`` and the
  sha256 of each archive are pinned) into ``/opt/Natron-sdk/osmesa`` and
  ``/opt/Natron-sdk/llvm``. It also pins the osmesa-install commit
  (``OSMESA_INSTALL_COMMIT``), the Mesa, GLU and LLVM tarballs and the Python
  wheels of Mesa's meson build (with their sha256): the corresponding source
  of the archive, and what ``OSMESA_FROM_SOURCE=1`` builds (Mesa 25.0.7 with
  LLVM 19.1.7). Changing it changes the SDK hash: its pull request runs
  ``linux_sdk.yml``, which rebuilds the SDK, and pins the new images.
- **macOS**: the ``osmesa`` step of ``tools/tart/provision.sh``, with the
  osmesa-install checkout of the tart host, or on GitHub the commit pinned
  by ``NATRON_OSMESA_INSTALL_COMMIT`` in ``tools/jenkins/macos-release.sh``,
  built for ``MACOSX_DEPLOYMENT_TARGET=14.0`` (rebuilt if it was built for a
  newer macOS, or for other versions) with the Mesa and LLVM versions of
  ``provision.sh`` (``osmesa_version``, ``osmesa_llvm_version``): Mesa 25.0.7
  and LLVM 19.1.7.
- **Windows**: the ``mingw-w64-osmesa`` package of the package repository
  (Mesa 25.0.7, the last Mesa with OSMesa). It packages osmesa-install's
  prebuilt archive (Mesa 25.0.7, LLVM 19.1.7; the release tag and the
  sha256 of each environment are pinned in the PKGBUILD):
  ``windows-ucrt64-x86_64`` on UCRT64 and ``windows-clangarm64-aarch64`` on
  CLANGARM64, both of release ``osmesa-mesa-25.0.7-llvm-19.1.7-r3``, into
  ``${MINGW_PREFIX}/osmesa`` and ``${MINGW_PREFIX}/llvm``.
  ``build-plugins.sh`` links Shadertoy with the archive's
  ``link-flags.txt``.

The three pins are the same osmesa-install version: commit ``0d71274``,
which made release ``osmesa-mesa-25.0.7-llvm-19.1.7-r3``. Compared with the
earlier pins, it changes:

- **llvmpipe rounding.** Three llvmpipe fixes (viewport clipping, rounded
  linear filtering and rounded blending) make ARM (Apple Silicon, Linux
  aarch64, Windows ARM64) match x86_64. 16-bit unorm blending now rounds on
  every CPU, and so does x86 without AVX2. The fixes only concern 8-bit and
  16-bit unorm colour buffers and textures. Shadertoy in Natron renders
  float images, so its renders, and the render tests that use it, don't
  change.
- **Shader cache, macOS and Linux.** Mesa's on-disk shader cache is compiled
  in but off: nothing is written to disk unless the program using OSMesa
  turns it on (``MESA_SHADER_CACHE_DISABLE=false`` and its own
  ``MESA_SHADER_CACHE_DIR``, osmesa-install's ``README.md``). Natron and
  Shadertoy don't turn it on. Mesa now reports one program binary format
  (``GL_NUM_PROGRAM_BINARY_FORMATS`` is 1 instead of 0). Mesa 25.0.7 has no
  shader cache on Windows, where nothing changes.
- **zlib, macOS and Linux.** The cache needs zlib, so whatever links OSMesa
  also links ``-lz``: the archives' ``link-flags.txt`` and ``osmesa.pc``
  list it, and ``build-plugins.sh`` already passes it to Shadertoy with
  the SDK builds. Shadertoy uses the zlib of the SDK, which the Linux
  package bundles (``libz.so.1``) and the DMG bundles (``libz.1.dylib``).
  The Linux archives use the system's ``libz.so.1``. The Windows
  ``link-flags.txt`` is unchanged.

osmesa-install also publishes prebuilt archives of Mesa 25.0.7 with LLVM
19.1.7 (releases ``osmesa-mesa-<Mesa>-llvm-<LLVM>``), whose Linux archives
pass a `piglit <https://gitlab.freedesktop.org/mesa/piglit>`_ release gate
before they are published (osmesa-install's ``README.md``, "Testing with
piglit"). The Windows package uses its Windows archives,
which piglit doesn't test, and the Linux SDKs its Linux archives. The macOS
SDKs build these versions themselves.

**Bumping a pin**: update the osmesa-install commit and the version
variables in every place above (``pkg/osmesa.sh``: also its release tag
``OSMESA_ARCHIVE_TAG`` and the archive sha256 of each architecture;
``provision.sh`` and ``macos-release.sh``; the ``mingw-w64-osmesa``
PKGBUILD: its release tag and the archive sha256 of each environment; the
sha256s come from the release's ``SHA256SUMS``), then rebuild
what uses them: the Linux SDK (automatic, through its hash), the macOS SDK
(``macos_sdk_build.yml``, mode ``scratch``, and its pins), the Windows package repository (bump
``windows_pacman_repo_version.txt`` and republish), and the tart SDK image.

Natron-Tests
------------

`Natron-Tests <https://github.com/NatronGitHub/Natron-Tests>`_ has three
suites. ``integration/`` is the render regression suite: ``runTests.sh``,
run from that directory, renders each test project with ``NatronRenderer``
and compares the result with its reference images. ``parity/`` has the
comparisons with reference hosts that run through Natron (``parity/nuke/``
and ``parity/resolve/``),
which need a reference host and run locally, not in CI (the checks against
stored reference-host renders stay in ``integration/``); its ``README.md``
gives their rules. The plug-in repositories keep the parity tests that run
without Natron (on the reference host, hostDemo or the Python host) in their
own repositories. Natron's parity tools are in ``parity/natron/``; the
Natron-independent ones are in SupportExt's ``parity/``, which Natron-Tests
has as its ``SupportExt`` submodule. ``plugins/<repository>/`` has the
tests of an OpenFX plug-in repository's plug-ins in Natron (viewer interacts,
undo, dynamic choices: what a minimal OpenFX host can't test), each with its
own ``run_tests.sh`` (see :ref:`maint-guidelines-natron-tests`). The package workflows run the
integration suite, which doesn't use the submodule, so they check Natron-Tests
out without it. They run it on the packaged Natron, with its bundled
plug-ins, from Natron-Tests' ``master`` (``natron_tests_ref`` selects another
branch, tag or commit; a branch whose workflows still run the suite from the
repository root uses the ``pre-reorg`` tag, the last commit with the old
layout):
``linux_packages.yml`` (``test`` and ``test_latest``), ``macos_dmg_tests.yml``
(called by ``macos_dmg.yml`` for the DMG it builds, on the latest runner;
by ``macos_dmg_publish.yml`` for that DMG on macOS 15; and by
``macos_arm64.yml``'s ``test-dmg`` job for a DMG given as input), and
``build_installer.yml``
(``natron-tests``). ``tools/tart/natron-test.sh`` runs it by hand on a DMG in
a clean macOS 14 tart VM, an optional check on the oldest supported macOS. Each
uploads ``<package>-tests.txt``, ``-tests-summary.txt`` and
``-unit_tests_failures.zip`` (the outputs and references of the failed
tests), which is published as the ``-tests-failures.zip`` release asset
(renamed by ``attach_to_prerelease.sh``, for the tag pre-releases and,
through ``publish_weekly.sh``, for natron_testing; and by the ``-s``
mappings of ``sdk_release.sh upload`` for natron-weekly; the macOS 15 job's
``-macos15-unit_tests_failures.zip`` likewise becomes
``-macos15-tests-failures.zip``). After the integration suite, the same jobs
run every plug-in suite, ``plugins/*/run_tests.sh``, on the package's Natron
and its bundled plug-ins (``Plugins/OFX/Natron``), through
``tools/utils/run_plugin_suites.sh`` (``natron-test.sh -p`` on Linux, under
``xvfb-run``;
``run-natron-tests.sh`` with ``PLUGIN_SUITES=1`` on macOS; a step of
``natron-tests`` on Windows), with ``NATRON_TESTS_NO_SKIP=1``: a skipped test
or a plug-in missing from the package fails the job, and nothing is
published. The Windows runners have no OpenGL driver, so Natron.exe chooses
the zip's software OpenGL, the DLLs of ``bin/mesa/``, by itself, as it does
for users (nothing is copied to ``bin/``). Natron.exe then makes Qt use that
``opengl32.dll`` (``QT_OPENGL=desktop`` and ``QT_OPENGL_DLL=opengl32``, each
unless the user set it, in ``App/NatronApp_main.cpp`` when the
``opengl32.dll`` it loaded is not the system's): Qt's dynamic OpenGL would
otherwise test the system's ``opengl32.dll`` only, and the process would mix
the two. The x86_64 DMG's plug-in suites run on two
macOS runners (see `The DMGs on GitHub`_): its headless job on
``macos-26-intel`` skips their GUI tests and allows skips, and its GUI job on
``macos-26`` (under Rosetta) runs them in full and fails on any skip; the GUI
job's results are the artifact ``Natron-macOS-x86_64-gui-tests``. A suite may have its own
``known_failures/`` lists, read as the integration suite's (below): a listed
test that fails is a ``KNOWN FAIL``, one that passes fails the job. A suite
that pytest drives (openfx-misc's) runs it with the system Python: in the
Linux container, a pytest that pip installs; on the Ubuntu runner, Ubuntu's
``python3-pytest``; on macOS and Windows, a virtual environment of the
runner's Python (on Windows, set up by ``actions/setup-python``), named by
``PYTEST``. The plug-in repositories' CI doesn't run these suites: Natron's
package workflows do, on every weekly run, release and manual dispatch.
Their results, ``<package>-plugins-<repository>.log``, ``.txt`` (the
summary) and a directory with each test's log and screenshots, are in the
same artifact as the integration results (the x86_64 DMG's GUI job: in its
own); they are not attached to the releases. The example projects that some tests render (BayMax, Spaceship) come
from SourceForge: in the Linux and macOS jobs (and the round-trip and soak
workflows), ``tools/utils/fetch_natron_examples.sh`` downloads them first,
trying several mirrors and giving up on a slow one, and the Natron-Tests job
fails at once if it can't. The Windows ``natron-tests`` job leaves the
download to ``runTests.sh``.

**Known failures.** Natron-Tests lists the tests that are expected to fail in
``integration/known_failures/``: ``common.txt`` (every platform, where most of
them should be), ``linux.txt``, ``macos.txt``, ``windows.txt``, and
``arm64.txt``, ``x86_64.txt``, and optionally ``macos-<major>.txt`` (for
example ``macos-15.txt``) for a test that fails on one of the two macOS
versions that the DMGs are tested on. ``runTests.sh`` reports them as
``KNOWN FAIL``; a listed test that passes is an ``UNEXPECTED PASS`` and fails
the run, like a failure that isn't listed, because the lists no longer describe
the build. **Every entry cites an open Natron issue**: never add a test to a
list without one, and when the issue is closed, remove the entry or give it
another open issue. A test goes into a platform, architecture or macOS version
list only when a run shows that it passes elsewhere.

**References.** To add a test or regenerate references, follow Natron-Tests'
``integration/README.md`` (e.g. its "FFmpeg reader tests" section: the
``TestRead*`` references are the Linux x86_64 outputs of a
``linux_packages.yml`` run, checked against the aarch64 outputs). Run the
workflows on a branch to check a change of Natron-Tests before merging it.

**Reference-host conformance.** ``integration/TestRotoParity`` and
``integration/TestRotoPaintParity`` check that the built-in Roto and
RotoPaint nodes behave as in the reference host: each case of their
``cases.json`` is a small scene of our own (shapes, feathers and fall-off
curves, blending modes, lifetimes, output channels, a Merge of the node over
a plate; paint strokes, their brush, spacing, pressure and tools), which
``NatronRenderer`` builds, renders and compares with the reference host's
render of the same scene, within a tolerance for rounding. The references are
stored as 16-bit PNGs, so CI needs no reference host; the scripts that make
them again (one reference-host process per case) are in Natron-Tests'
``parity/nuke/roto/`` and run locally. When Natron is wrong, the pull
request that adds the case fixes it. A difference that needs more work is a
known failure, paired with a passing twin named ``<case>_bound``, as
:ref:`maint-reference-host-parity` describes.

Other workflows
---------------

- **Render soak** (``render_soak.yml``, by hand only; it takes hours): on Linux
  and Windows, ``Tests/gui/run_render_soak_test.py`` renders synthetic graphs
  and Natron-Tests' BayMax project, thousands of frames per run, with several
  threading and RAM settings; a render that stops making progress saves the
  backtraces of all its threads in the artifacts and fails the job. By
  default it soaks the packages (the ``natron_testing`` Linux archive, the
  Windows portable zip of the last successful ``build_installer.yml`` run on
  RB-2.6), or the ``linux_packages.yml`` or ``build_installer.yml`` run given
  by ``package_run_id``; ``natron_build=source`` builds ``natron_ref``
  instead (RelWithDebInfo, for backtraces with symbols), e.g. a commit before
  a fix. When every run of the first cycle of graphs, drivers and
  configurations fails without a stall, the soak stops there; the job summary
  gives the result, and which commit the soaked Natron is of, and of when.
  ctest runs a short version without BayMax
  (``RenderSoakTest``, and ``RenderSoakNoThreadsTest`` with multithreading
  off) in every CI build.
- **Project Python round trip** (``project_python_roundtrip.yml``, weekly
  and by hand): ``Tests/gui/run_ntp_python_roundtrip_test.py`` saves each
  Natron-Tests project (BayMax and Spaceship included) and each project of
  ``Tests/data`` as a text ``.ntp``, and as Python, which it loads and saves
  as a text ``.ntp`` again, and compares the two ``.ntp`` files. It
  builds nothing: it uses the Linux x86_64 archive of ``natron_testing`` and
  the Windows portable zip of the last successful ``build_installer.yml``
  run on RB-2.6 (a manual run can name other runs); the job summary says
  which commit each package is of, and of when. A difference fails the job
  unless ``Tests/gui/ntp_python_roundtrip_allowlist.txt`` lists it, with the
  issue that tracks it; remove the entry when the issue is fixed. The
  ``NtpPythonRoundTripTest`` ctest runs the same check on the built-in
  projects only.
- **ThreadSanitizer** (``tsan.yml``, weekly and by hand): on Ubuntu 24.04,
  Natron's ``Tests`` built with gcc, ``RelWithDebInfo`` and
  ``NATRON_SANITIZE=thread``, and run whole under Xvfb, except for the tests
  listed in ``TSAN_EXCLUDED``, each with its reason (those too slow under
  ThreadSanitizer, the very deep graphs, and a test that compares render
  times), and with the large project of the weekly ``Tests`` run; the GPU
  suites, the overlay drawing suite among them, run on their own without a
  display, on Mesa's software OpenGL, PoCL's CPU OpenCL and the tests' fake
  CUDA driver, as in the ``Tests`` workflow, and so do the search path suite
  and the deep graph suite (for the runner's memory). The job fails if an excluded pattern no longer
  matches a test, if fewer tests ran than ``Tests`` lists (without its
  disabled tests), or if a test (or a part of one) of a run of its own
  skipped. When ``xvfb-run`` fails after ``Tests`` passed, the error says
  so and gives the X server's messages.
  The summary, also printed at the end of the log, gives the status of each
  run and that of ``Tests`` in it, the number of tests run and the peak
  memory. Qt 5 is not built
  with ThreadSanitizer, so ThreadSanitizer can't see Qt's mutexes, wait
  conditions, read-write locks, semaphores, thread ends, thread pool, futures,
  queued signals and invoked functions: ``Global/QtThreadSanitizer.cpp``,
  compiled into each executable of such a build, tells it about them, as the
  ordering of a lock and an unlock only: the job finds data races, not
  lock-order inversions of Qt's mutexes. The tests run with
  ``ignore_noninstrumented_modules=1`` (the reports inside Qt, glibc and the
  other libraries that aren't instrumented are ignored),
  ``allocator_may_return_null=1`` (tests of failed allocations) and under
  ``setarch -R`` (ThreadSanitizer refuses the randomized memory layout of the
  runner's kernel). Any ThreadSanitizer report that ``Tests/tsan.supp``
  doesn't suppress fails the job, as does a test failure. That file has only
  exact suppressions of false positives, each with its reason; a real race is
  never suppressed: the weekly run that finds it gets an issue where its cause
  lives, then a fix. Each process writes its reports to a file of the ``tsan
  reports`` artifact, and the job summary counts them. It never skips (apt
  packages and the ``natron_testing`` plug-ins, none pinned) and publishes
  nothing.
- **Forward merge** (``forward_merge.yml``): on every push to RB-2.6, keeps
  one "Merge RB-2.6 into RB-2.7" pull request open (its head branch is RB-2.6
  itself), and opens an issue if the branches conflict; a push to RB-2.7
  closes that issue once a hand-made merge lands. It pushes nothing. The
  first run of a new forward-merge pull request starts no *Tests* run (events
  caused by ``GITHUB_TOKEN`` trigger no workflow): close and reopen it. See
  :ref:`maint-forward-merge` for how to merge it.
- **Windows ARM64** (``windows_arm64.yml``, by hand): Natron built with CMake
  in MSYS2 CLANGARM64 on ``windows-11-arm``, and its unit tests (headless:
  the runner has no GPU), with openfx-io built in the same environment
  (``openfx_io_ref``; its plug-ins go in ``Contents/Win-arm64``). Unless
  ``patched_qt`` is off, it builds Natron's ``qt5-base``, at the commit of
  KDE's `Qt5 Patch Collection <https://community.kde.org/Qt5PatchCollection>`_
  that the macOS and Linux builds use, with the fix of a lost wake-up in
  ``QMutex`` on arm64, without which a test can hang (cached; the first run
  after a change takes 1-2 hours). The ``qt`` input selects
  Qt 6 only on RB-2.7.

.. _maint-github-releases:

Releases
--------

Natron's GitHub releases are made from tags:

- **Pre-release tags** (``v2.6.0-alpha1``, ``-beta1``, ``-rc1``, ``-RC1``,
  ``-alpha.1``, …): ``linux_packages.yml``, ``macos_arm64.yml``,
  ``macos_x86_64.yml`` and ``build_installer.yml`` build the packages from
  the tag and attach them, with their Natron-Tests results, to the GitHub
  pre-release (``.github/workflows/attach_to_prerelease.sh``, which creates
  the pre-release if it doesn't exist yet): the Linux archives, the arm64 and
  x86_64 DMGs, the Windows installer and portable zip.

  **The rule:** each Natron pre-release tag is also created on the plug-in
  repositories (``Natron-<version>``), and every package workflow builds the
  plug-ins at that tag: ``launchBuildMain.sh`` makes a release build
  of a release tag (``v2.6.0-rc1``: ``RELEASE_TAG=2.6.0-rc1``,
  ``NATRON_DEV_STATUS=RC``; ``tools/jenkins/release-ref.sh``), with the
  plug-ins at their ``Natron-2.6.0-rc1`` tags, and the OpenColorIO-Configs of
  the tag's version. The build key fails at once if a plug-in tag is
  missing. So tag the plug-in repositories first, each at the commit to
  release, once its CHANGELOG is up to date (openfx-gmic's ``CHANGELOG.md``,
  openfx-arena's ``ChangeLog.md``, and the collected ``### CHANGELOG`` lines
  of each repository); then tag Natron::

      for r in openfx-io openfx-misc openfx-arena openfx-gmic; do
          git -C $r tag -a Natron-2.6.0-rc1 -m "Natron 2.6.0-rc1" <commit>
          git -C $r push origin Natron-2.6.0-rc1
      done
      git tag -a v2.6.0-rc1 -m "Natron 2.6.0-rc1" && git push origin v2.6.0-rc1
      GH_REPO=NatronGitHub/Natron tools/license/source-archive.sh create-sources-release v2.6.0-rc1

  The last command, run at once with ``gh`` logged in as a maintainer, makes
  the release ``sources-v2.6.0-rc1`` that the tag's packages need: their
  jobs publish their source there before them, and fail before attaching
  anything when it is missing (re-run them once it exists). It is a
  pre-release, so it is never the latest release, with its tag at the
  commit of ``v2.6.0-rc1``; CI can't make it, as GitHub refuses CI's
  ``GITHUB_TOKEN`` a tag at an older commit once a workflow file has changed
  since. Its tag starts no workflow. Do the same for a stable tag
  (``create-sources-release v2.6.0``).

  For a stable release (``v2.6.0``), regenerate and commit Natron's plug-in
  pages before tagging Natron, and commit the plug-in repositories' new
  baselines after it (see :ref:`maint-guidelines-releases`).

  ``tools/tart/natron-build.sh -b v2.6.0-rc1`` makes the same release build
  locally. A stable tag (``v2.6.0``) only triggers ``build_installer.yml``:
  run ``linux_packages.yml`` and the macOS workflows by hand on the tag (the
  ``linux_packages.yml`` run also replaces the tutorial projects of
  ``tutorials-<X.Y>``, see `The tutorial projects`_).
  ``linux_packages.yml`` attaches every archive it built, with the test
  results, whatever they are, after their source (``attach_to_prerelease.sh
  -S``). On a pre-release tag, the macOS workflows and
  ``build_installer.yml`` attach their packages, after their source, only
  if their Natron-Tests job passed. On a stable tag they attach nothing
  (their ``release`` jobs run only on a pre-release tag's push): take the
  DMGs, the Windows zips and ``Setup.exe`` files from the artifacts of the
  tag's runs, publish their source, then attach them by hand, as below.
- **Every** ``v*`` **tag** also runs ``ci.yml`` (Debug and Release),
  ``build_pacman_repo.yml`` and ``build_installer.yml`` (whose artifacts
  are kept 14 days: attach a stable tag's packages within that time).
- **Before a pre-release tag**, collect the CHANGELOG lines of the merged pull
  requests (see :ref:`maint-changelog`). The source tarballs of the Linux SDK
  are mirrored on SourceForge, so that a release can be rebuilt when a
  project's site goes away; the mirror is updated with every SDK version bump
  (see :doc:`sdk-source-mirror`).
- **For each beta, rc and final release**, once the DMGs are attached to
  the GitHub release of the tag and before it is announced, download them
  (``gh release download <tag> -p '*macOS*.dmg'``) and run
  ``tools/tart/natron-test.sh`` on the arm64 DMG, in a clean macOS 14 VM on
  an Apple Silicon Mac; the x86_64 DMG is tested too, under Rosetta. Test the
  attached DMGs, not ones built before the tag (the tag run rebuilds them,
  with the plug-in branch heads of that moment). If a test fails, withdraw
  the DMGs from the release until it is fixed (see "Test a DMG on a bare
  macOS 14" in ``tools/tart/README.md``).
- **For each release, before it is announced**, check that the release
  ``sources-<tag>`` (``sources-v2.6.0``) has the ``Natron-<commit>-*``
  assets of its packages, which the jobs that attach the packages upload
  before them (``attach_to_prerelease.sh -S``; the release of the tag itself
  has no source archive),
  stage and upload the source code of its packages to SourceForge, and keep
  the "Source code:" line in the release notes (see "The corresponding
  source of the packages" in :doc:`sdk-source-mirror`); the sources of the
  packages of the weekly and on-demand runs go to GitHub with them, and to
  SourceForge on the day of each run. A package attached by hand (on a
  stable tag: the Windows packages and the DMGs) has its source published
  first, on a Mac, with ``gh`` logged in as a maintainer, from a checkout
  of the tag (``publish -t`` sends it to ``sources-<tag>``, made when tagging)::

      export GH_REPO=NatronGitHub/Natron
      tag=v2.6.0 n=https://github.com/NatronGitHub/Natron
      sa=tools/license/source-archive.sh
      # a Windows zip: its docs/sources (the Setup.exe of the same build has the same)
      unzip -q Natron-<version>-Windows-<arch>.zip 'docs/sources/*' -d win-<arch>
      "$sa" publish -t "$tag" -n "$n" win-<arch>/docs/sources
      # a DMG: its Contents/Resources/sources (or the artifact
      # Natron-macOS-<arch>-sources of the run that built it)
      m=$(mktemp -d)
      hdiutil attach -quiet -readonly -nobrowse -mountpoint "$m" Natron-<version>-macOS-<arch>.dmg
      cp -R "$m"/*.app/Contents/Resources/sources mac-<arch>
      hdiutil detach -quiet "$m"
      "$sa" publish -t "$tag" -n "$n" mac-<arch>
      # then the packages
      gh release upload "$tag" <the packages and their test results>

  Each ``publish`` ends with ``every source of the manifests is on
  GitHub``; attach a package only after its own. ``sources-v2.6.0`` stays a
  pre-release: the next command makes ``v2.6.0`` the latest release.
- **To publish a stable release**, once its packages are attached and
  tested, turn its pre-release into the latest release::

      gh release edit v2.6.0 -R NatronGitHub/Natron --prerelease=false --latest

  That runs ``release_feed.yml``, which uploads ``LATEST_VERSION.txt`` to
  it (`The update feeds`_); check that the asset is there. Then deploy the
  site once by hand, so that it serves the new file to Natron 2.5 and
  older::

      gh workflow run jekyll.yml -R NatronGitHub/natrongithub.github.io

How to
------

**Run a workflow by hand.** Every workflow above can be run on any branch
(``workflow_dispatch``; ``linux_sdk_stage.yml``, ``macos_dmg.yml``, ``macos_sdk_stages.yml`` and ``macos_sdk.yml``
are only called by other workflows): in the
*Actions* tab, choose the workflow and *Run workflow*, or with ``gh``::

    gh workflow run ci.yml -R NatronGitHub/Natron --ref <branch> -f build=fast
    gh workflow run linux_packages.yml -R NatronGitHub/Natron --ref <branch>
    gh workflow run macos_x86_64.yml -R NatronGitHub/Natron --ref <branch>
    gh workflow run macos_sdk_build.yml -R NatronGitHub/Natron --ref <branch> -f mode=update
    gh workflow run build_installer.yml -R NatronGitHub/Natron --ref <branch>
    gh run list -R NatronGitHub/Natron --branch <branch>

``build=fast`` is the pull-request build (Linux, Windows, then macOS); without
it, ``ci.yml`` builds Debug and Release, as the weekly run. Use this only to
run the package or weekly-only workflows on a change that they alone build
(``tools/jenkins``, ``tools/docker``, ``tools/tart``, ``tools/MacPorts``,
``tools/MINGW-packages``); marking a pull request ready runs the
pull-request CI (see :doc:`guidelines`). Don't dispatch a run on a commit
that already has one, and poll runs sparingly: all of them share the
repository's API and runner quotas.

**New workflows.** GitHub offers *Run workflow*, and runs the ``schedule:``
triggers, only for workflow files that are on the default branch, RB-2.6. A
new workflow can therefore be dispatched, on any branch, only once its file
has been merged into RB-2.6; until then, test it through a trigger that runs
on the branch (e.g. a temporary ``pull_request`` trigger), or add it to RB-2.6
first. Changes to an existing workflow can be dispatched on the branch that
has them.
