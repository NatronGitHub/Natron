.. _maint-building:

Building Natron from Source
===========================

Natron is built with **CMake**. The entry point is ``CMakeLists.txt`` at the
repository root, with one ``CMakeLists.txt`` per module. It requires CMake ≥
3.21, which libs/OpenFX requires too (its policies are those of CMake 3.31).
The CI builds and tests Natron with CMake on Linux, macOS and Windows.

Natron and its plug-ins are always built with the **Ninja** generator: in the
CI jobs, in the weekly and release builds (``tools/jenkins/build-natron.sh``
and ``build-plugins.sh`` stop if ``ninja`` is missing), and in the local builds
that the ``INSTALL_*.md`` files describe. Configure with
``-G Ninja``, then build with ``cmake --build <dir> -j<N>`` and test with
``ctest``, which don't depend on the generator. The IDE generators (Xcode,
Visual Studio) are alternatives for working in an IDE only. Ninja comes from
the distribution (``ninja-build`` on Debian, Ubuntu, Fedora and RHEL), MacPorts
(``ninja``), MSYS2 (``mingw-w64-ucrt-x86_64-ninja``,
``mingw-w64-clang-aarch64-ninja``) or the Linux SDK, which builds its own.

CMake picks up every ``.cpp`` and ``.h`` in ``Engine/`` and ``Gui/``: re-run
CMake after adding or removing a source file.

.. note::

   **C++ standard:** RB-2.6 builds with **C++17 for Qt5 and C++20 for Qt6**,
   and so do the plug-ins built with it, so the code must compile with both.
   CMake (``NATRON_QT6``) and the packaging scripts in ``tools/jenkins`` (``QT_VERSION_MAJOR``) pick the
   standard from the Qt version. ``Global/Macros.h`` fails compilation with
   ``#error "Natron 2.6+ requires C++17"`` if the standard is older.
   RB-2.7 (the Qt6 branch, which keeps as much Qt5 support as possible while
   RB-2.6 is maintained) uses C++20 everywhere.

.. note::

   If you touch the source layout — add a file, add a module, rename something —
   update the relevant ``CMakeLists.txt``.

Platform-specific, step-by-step instructions (including how to obtain the
third-party dependencies) live at the repository root in ``INSTALL_LINUX.md``,
``INSTALL_MACOS.md``, ``INSTALL_WINDOWS.md`` and ``INSTALL_FREEBSD.md``. This
chapter explains the *structure* of the build so those instructions make sense.

Modules and their build order
-----------------------------

The module dependency graph comes from the targets' link dependencies (each
``CMakeLists.txt`` links the targets it uses; the directory is in
parentheses). In short::

    mv (libs/libmv)             → ceres
    NatronEngine (Engine)       → ceres mv tess md4c
                                  HostSupport HostSupportOpenGL
    NatronRenderer (Renderer)   → NatronEngine
    NatronGui (Gui)             → NatronEngine qhttpserver
    Natron (App)                → NatronGui
    Tests                       → NatronEngine mv qhttpserver
    NatronTestPlugin (Tests)    → openfx::Api (the OFX headers) and OpenGL
    NatronPython (PythonBin)    → Python only

``HostSupport`` and ``HostSupportOpenGL`` are aliases of openfx's ``OfxHost``
and ``OfxHostOpenGL`` targets, built from ``libs/OpenFX/HostSupport``.

So the build order is: the bundled libraries first (``ceres``, ``mv``,
``qhttpserver``, ``md4c``, ``tess``) and ``HostSupport``, then
``NatronEngine``, then ``NatronRenderer``, ``NatronGui`` and ``Tests``, then
``Natron``. ``NatronPython`` (the ``natron-python`` executable) and the OpenFX
test plug-in ``NatronTestPlugin`` (built from ``Tests/OfxTestPlugin``, which
the tests load at run time) depend on none of them.

Third-party dependencies
------------------------

Some dependencies are **bundled** in ``libs/`` and built from source as part of
the project: ``ceres`` and ``libmv`` (the tracker), ``Eigen``
(headers), ``md4c`` (CommonMark Markdown → HTML for node docs and tooltips),
``libtess`` (polygon tessellation for roto), ``qhttpserver`` (the internal
documentation web server) and ``SequenceParsing`` (image sequence detection). ``-DNATRON_SYSTEM_LIBS=ON``
uses system copies of some of these instead.

Other dependencies must be present on the system: **Qt** (5 or 6), **Boost**
(notably ``boost::serialization``), **Python 3** plus **Shiboken/PySide**,
**cairo** (roto/paint rasterization), **OpenColorIO**, and OpenGL. The reader
and writer plug-ins pull in **OpenImageIO** and **FFmpeg**, but those live in
the separate ``openfx-io`` repository, not here.

Qt 5 and Qt 6
-------------

The CMake build already exposes a Qt version switch::

    option(NATRON_QT6 "use Qt6" OFF)

- With ``-DNATRON_QT6=OFF`` (default) it builds against **Qt 5.15**,
  **Shiboken2** and **PySide2**.
- With ``-DNATRON_QT6=ON`` it builds against **Qt 6.3+**, **Shiboken6** and
  **PySide6**, and additionally requires the ``OpenGLWidgets`` component
  (``QOpenGLWidget`` moved into its own module in Qt 6).

Completing and stabilizing Qt 6 support is an active work item; see
:ref:`maint-qt6`.

Shiboken2 and PySide2 without CMake config files
------------------------------------------------

With Qt 5, CMake first looks for the Shiboken2 and PySide2 CMake config files
(``Shiboken2Config.cmake``, ``PySide2Config.cmake``; point CMake at them with
``Shiboken2_DIR``/``PySide2_DIR`` or ``CMAKE_PREFIX_PATH``). Some installs have
none: PySide2 built with ``setup.py``, such as MacPorts' ``py311-pyside2``, and
the PySide2 wheels used with a ``shiboken2_generator`` wheel from download.qt.io
(PyPI has no ``shiboken2_generator``, and its PySide2 wheels bundle their own
Qt, which Natron must then link too). If neither config package is found, CMake asks
``Python3_EXECUTABLE`` where the ``shiboken2``, ``shiboken2_generator`` and
``PySide2`` modules are (``cmake/PySide2FromPython.cmake``), and uses the
libraries, headers, typesystems and generator in their ``site-packages``
directories:

- the generator: ``-DSHIBOKEN2_GENERATOR=/path/to/shiboken2`` (default: the
  binary in ``site-packages/shiboken2_generator``);
- the headers and libraries: found from ``-DPython3_EXECUTABLE=/path/to/python3.11``;
- the RPATHs: automatic in the build tree; installed binaries get theirs from
  the install rules;
- the typesystems: ``site-packages/PySide2/typesystems``.

For example, with MacPorts::

    git submodule update --init --recursive   # --recursive: libs/SequenceParsing/tinydir
    cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="/opt/local/libexec/qt5;/opt/local" \
        -DPython3_EXECUTABLE=/opt/local/bin/python3.11

shiboken2 parses the headers with its own libclang (LLVM 18 in MacPorts), which
lacks some builtins and macros that the libc++ of recent SDKs uses (macOS SDK 27).
``Global/ShibokenClangCompat.h``, included first by the shiboken global headers,
provides parse-only stand-ins for them, so the macOS 27 SDK works, Xcode's
included. If a newer SDK needs another builtin or macro (``use of undeclared
identifier`` with a ``__builtin_...`` or a predefined macro such as
``__GCC_...``, while generating the bindings), add it to that header. For an
error that a macro can't fix (for example a type trait such as
``__is_nothrow_convertible``), use an older SDK: export
``SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.sdk`` for both the
configure and ``cmake --build``, since shiboken runs during the build. This
doesn't work with the Xcode generator (``-G Xcode``): with a Command Line Tools
SDK it finds no compiler.

Two compile definitions set in the CMake build are worth knowing about because
they affect how you must write code:

- ``QT_NO_CAST_FROM_ASCII`` — you cannot implicitly build a ``QString`` from a
  ``const char*``. Natron treats all strings as UTF-8, so wrap literals in
  ``QString::fromUtf8("…")`` (or the ``tr()`` machinery for translatable text).
- ``QT_NO_DEBUG_OUTPUT`` (release builds) — ``qDebug()`` output is compiled out
  of release builds.

Build type, sanitizers and debugging
------------------------------------

- CMake defaults to ``RelWithDebInfo`` when no build type is given; a ``Debug``
  build additionally defines ``DEBUG``.
- ``DEBUG`` builds enable **floating-point exception trapping** at startup (see
  ``Global/FloatingPointExceptions.h`` and the ``main()`` functions) so that a
  stray ``NaN`` or division by zero aborts immediately instead of silently
  propagating through the image pipeline.
- Sanitizer and coverage builds: ``NATRON_SANITIZE`` and ``NATRON_COVERAGE``
  (see `CMake build options`_).

macOS app bundle and install layout
-----------------------------------

On macOS, the build produces ``App/Natron.app`` in the build tree:
``Info.plist`` generated from
``App/NatronInfo.plist.in`` (version, ``fr.inria.Natron`` bundle identifier,
``natronIcon.icns``, the ``.ntp``/``.nps``/``.nl`` document types), ``PkgInfo``
(``APPLNtrn``), the icons ``natronIcon.icns`` and ``natronProjectIcon_osx.icns``
in ``Contents/Resources``, and ``Contents/Resources/etc/fonts`` (``fonts.conf``
generated from ``Gui/Resources/etc/fonts/fonts.conf.in``, plus ``conf.d``).
The OpenColorIO configs are copied to ``Contents/Resources/OpenColorIO-Configs``
when they are available (``NATRON_OCIO_CONFIGS_DIR``). ``NatronRenderer``, ``natron-python`` and
``Tests`` are plain executables, outside the bundle.

The ``Info.plist`` keeps the double quotes of its XML declaration. The DMG
installer script rebuilds the bundle from the executables, ``Info.plist`` and
``PkgInfo``.

``cmake --install`` supports two layouts, selected with
``NATRON_INSTALL_LAYOUT``:

- ``FHS`` (the default, on every platform): ``bin/Natron`` (``bin/Natron.app``
  on macOS), ``bin/NatronRenderer``, ``bin/natron-python``, and the
  ``.desktop``, AppStream, MIME and icon files in ``share/``, as before this
  option existed. In addition: on Linux, the bundled PyPlugs in
  ``share/Natron/Plugins``, with the ``natron_convert_project`` Python module
  (Natron finds both only when installed with ``--prefix /usr``), and, when
  ``NATRON_OCIO_CONFIGS_DIR`` is set, the OpenColorIO configs in
  ``share/OpenColorIO-Configs``; on Windows,
  ``fonts.conf`` and the OpenColorIO configs in ``Resources/``, the only place
  where Natron looks for them on Windows; on macOS, the configs and fonts are
  inside ``Natron.app``. Installed binaries
  keep the absolute RPATHs of the libraries they were linked with, so that
  they run in place (``-DCMAKE_INSTALL_RPATH_USE_LINK_PATH=OFF`` to drop them).
- ``PORTABLE``: the layout of the binary installers built by
  ``tools/jenkins/build-*-installer.sh``. On Linux and Windows: ``bin/``
  (executables), ``Resources/etc/fonts`` (``fonts.conf`` and ``conf.d``),
  ``Resources/OpenColorIO-Configs``, ``Resources/pixmaps`` (Linux PNG or
  Windows ICO icons), ``Resources/stylesheets/mainstyle.qss``,
  ``Plugins/PyPlugs``, the ``natron_convert_project`` Python module in
  ``Plugins/`` (always on the Python path), and the GPL 2.0 and GPL 3.0 texts
  (``docs/natron/LICENSE.txt`` and ``LICENSE-GPL-3.0.txt``). On macOS, the same
  inside ``Natron.app/Contents``: the executables in ``MacOS/``, everything
  else, the two licence texts included, in ``Resources/`` and ``Plugins/``.
  Installed binaries only get relative RPATHs: ``$ORIGIN/../lib`` on Linux;
  ``@loader_path/../Frameworks`` and the PySide/Shiboken directories in the
  bundled Python framework on macOS. The installer scripts still add the
  third-party libraries, Qt, Python, the OpenFX plug-ins, and on macOS the DMG
  background (``Gui/Resources/Images/splashscreen.*``).

Each destination can be overridden: ``NATRON_INSTALL_BUNDLEDIR``,
``NATRON_INSTALL_BINDIR``, ``NATRON_INSTALL_RESOURCESDIR``,
``NATRON_INSTALL_PYPLUGSDIR``, ``NATRON_INSTALL_OCIODIR``,
``NATRON_INSTALL_DOCDIR`` and ``NATRON_INSTALL_TESTSDIR`` (relative to
``CMAKE_INSTALL_PREFIX``; empty means "don't install").

The ``Tests`` binary is only installed by
``cmake --install <build> --component Tests``, to ``NATRON_INSTALL_TESTSDIR``
(``bin/``; with ``PORTABLE`` on macOS, ``Natron.app/Contents/MacOS``, where its
relative RPATHs resolve and where ``build-OSX-installer.sh`` runs it).

With ``PORTABLE``, a missing OpenColorIO config is an error, and so is an empty
``NATRON_OCIO_CONFIGS_DIR``, so that a release can't silently ship without
them; with ``FHS`` a missing config is a warning. ``NATRON_OCIO_CONFIGS``
lists the configs to bundle, ``natron;nuke-default`` by default (*blender*,
Natron 2.5's default, is a release asset of OpenColorIO-Configs, not bundled).
A build directory whose cache still has the old default list,
``blender;natron;nuke-default``, gets the new one when it is reconfigured;
any other list is kept. Set it, e.g.
``-DNATRON_OCIO_CONFIGS="blender;nuke-default"`` with the OCIO 2.0 configs,
which have no ``natron`` config (``build-natron.sh`` drops it the same way).

On macOS, the ``PORTABLE`` RPATHs point at the PySide/Shiboken directories of
the bundled Python framework, for the Python version CMake found (printed at
configure time). It must be the version the installer script bundles
(``PYVER``).

CMake build options
-------------------

These cache variables select the build options. Their defaults give a plain developer build; the installers
(``tools/jenkins/build-natron.sh``) turn on the release flavour and
``NATRON_NO_ASSERTIONS``, but not ``NATRON_FAST_MATH``: the release builds use
``-O3`` without fast math.

``NATRON_BUILD_CONFIG`` (empty by default)
   The release flavour shown in the version string, splash screen and About
   window: empty for a ``Devel`` build, or ``SNAPSHOT``, ``ALPHA``, ``BETA``,
   ``RC``, ``STABLE`` or ``CUSTOM``. It defines the matching
   ``NATRON_CONFIG_*`` macro read by ``Global/Macros.h``. ``CUSTOM`` is a
   ``STABLE`` build that shows "Natron for *name*" instead of the version, and
   needs ``NATRON_CUSTOM_BUILD_USER_NAME``. Only the build farm should set it.
``NATRON_BUILD_NUMBER`` (``0``)
   The build number of an ``ALPHA``, ``BETA`` or ``RC`` release, e.g. ``2``
   for RC2. It defines ``NATRON_BUILD_NUMBER``.
``NATRON_CUSTOM_BUILD_USER_NAME`` (empty)
   The name shown by a ``CUSTOM`` build. With ``NATRON_BUILD_CONFIG=CUSTOM``
   only, it defines ``NATRON_CUSTOM_BUILD_USER_TOKEN`` to the bare name, which
   ``Global/Macros.h`` turns into a string, so the name can't contain a comma,
   a quote, a backslash, a parenthesis, ``;``, ``#``, ``//`` or ``/*``:
   CMake stops with an error.
``NATRON_NO_ASSERTIONS`` (``OFF``)
   Define ``NDEBUG``, ``QT_NO_DEBUG``, ``QT_NO_DEBUG_OUTPUT`` and
   ``QT_NO_WARNING_OUTPUT`` in every configuration, which removes
   ``assert()`` and the ``qDebug()``/``qWarning()`` output. Release and
   RelWithDebInfo builds already define ``NDEBUG``.
``NATRON_FAST_MATH`` (``OFF``)
   Compile everything with ``-O3 -ffast-math`` (MSVC: ``/O2 /fp:fast``),
   which overrides the optimization level of the build type and allows
   floating-point computations that do not conform to IEEE 754 (``-Ofast``,
   which clang 19 and later deprecate, is not used). The installers don't use it.
``NATRON_SANITIZE`` (empty)
   Sanitizers passed to ``-fsanitize=``, comma-separated: ``address``,
   ``thread``, ``undefined``, ``address,undefined``… Use it with a ``Debug``
   or ``RelWithDebInfo`` build.
``NATRON_COVERAGE`` (``OFF``)
   Instrument for code coverage with ``--coverage`` (GCC and Clang). Use it
   with a ``Debug`` build.
``NATRON_THREAD_SAFETY_ANALYSIS`` (``ON``)
   Warn with Clang's ``-Wthread-safety`` where the compiler supports the
   annotations of ``Global/QtLocks.h`` (Clang 21 and later, Apple clang 21
   included); other compilers ignore it. See
   :ref:`maint-thread-safety-analysis`.
``NATRON_THREAD_SAFETY_WERROR`` (``OFF``)
   Make those warnings errors (``-Werror=thread-safety``), where
   ``NATRON_THREAD_SAFETY_ANALYSIS`` enables them; elsewhere it does nothing.
   The CI builds that only test turn it on: every build of the Tests workflow
   (pull requests, merge groups, pushes to the base branches, the weekly,
   tag and manual runs) and the manual Windows ARM64 build. The package and
   release builds leave it off, so that a warning that a newer compiler
   finds never holds back a package. Today only the Windows ARM64 build has
   the analysis (MSYS2's Clang): the Linux and Windows jobs of the Tests
   workflow use GCC, and its macOS job uses the Apple clang of the macOS
   SDK's Xcode, which gets the analysis only with Apple clang 21.

Release builds
--------------

The installers are built by ``tools/jenkins/launchBuildMain.sh``, which calls
``build-plugins.sh``, ``build-natron.sh`` and ``build-<OS>-installer.sh``
(macOS: through ``tools/tart/provision.sh``, by ``macos_arm64.yml`` and
``macos_x86_64.yml`` on GitHub Actions, or in a ``tools/tart`` VM; Linux: in the SDK Docker image, by
``linux_packages.yml`` on GitHub Actions; Windows: ``build_installer.yml``).
``build-plugins.sh`` builds openfx-misc, openfx-io, openfx-arena and
openfx-gmic with their CMake builds only (no Makefile fallback); a plug-in
checkout without one is an error.
``build-natron.sh`` builds Natron with CMake:

- it configures with ``-DNATRON_INSTALL_LAYOUT=PORTABLE``, the release flavour
  (``NATRON_BUILD_CONFIG``, ``NATRON_BUILD_NUMBER``,
  ``NATRON_CUSTOM_BUILD_USER_NAME``), ``NATRON_NO_ASSERTIONS`` (except for ``COMPILE_TYPE=debug``),
  the OpenColorIO configs it downloaded, and the compilers, Qt and Python
  chosen by ``common.sh`` and ``compiler-common.sh``. ``COMPILE_TYPE``
  ``release``, ``relwithdebinfo`` and ``debug`` become the ``Release``,
  ``RelWithDebInfo`` (with ``-O3``) and ``Debug`` build types;
- it runs ``cmake --install`` (plus ``--component Tests``) into a staging
  directory, and copies the result to the layout the installer scripts read
  in ``$TMP_BINARIES_PATH``: ``bin/`` (on macOS with ``Info.plist`` and
  ``PkgInfo``), ``Resources/``, ``PyPlugs/``, ``docs/natron/``, and on macOS
  the DMG background. The installer scripts are unchanged;
- the Python bindings are generated by the CMake build;
- it doesn't run the unit tests: ``build-<OS>-installer.sh`` runs the
  installed ``Tests`` once, from the package, where it checks the bundled
  libraries and plug-ins as well as the code, and a failed test fails the
  build.

``NATRON_EXTRA_CMAKE_FLAGS`` adds options, separated by spaces, e.g.
``NATRON_EXTRA_CMAKE_FLAGS=-DNATRON_FAST_MATH=ON``. The release builds have
no fast math, because
``-ffinite-math-only`` defeats the NaN and infinity checks
(``-DNATRON_FAST_MATH=ON`` brings it back), and there is no crash reporter (the
Breakpad one was removed in 2.6; sentry-native will replace it). The C++
standard is the one ``CMakeLists.txt`` sets; a ``-std=`` flag in ``$CXX`` is
ignored.

``tools/compare-builds.sh`` compares two builds: the
file lists, the resources, ``Info.plist``, the linked libraries and rpaths of
every binary, and with ``-r`` the version strings and the Python modules.

Code style and the pre-commit hook
----------------------------------

Natron enforces a consistent C++ style with **astyle**. The exact invocation is
pinned in ``.git-hooks/pre-commit``::

    astyle --options=none --project=none -p -H -j -z2 -c -m0 -M120 -o -O

``--options=none --project=none`` make astyle ignore the user's and the
environment's option files (``~/.astylerc``, ``ARTISTIC_STYLE_OPTIONS``,
``ARTISTIC_STYLE_PROJECT_OPTIONS``). The other flags were tuned with astyle
3.6.13 (the MacPorts ``astyle`` port) to change as little of the existing code
as possible; another astyle version may format some constructs differently.
They pad operators and commas (``-p``) and the parenthesis after
``if``/``for``/``while`` (``-H``), add braces to one-line conditionals
(``-j``), convert tabs to spaces (``-c``), use LF line endings (``-z2``), align
continuation lines with the opening parenthesis up to 120 columns of indent
(``-M120``), with no extra indent for continued conditions (``-m0``), and keep
one-line blocks and statements (``-o -O``). They leave alone what the code does
not do consistently: the padding inside parentheses, the pointer and reference
alignment, the blank lines around blocks and the brace placement.

``-p`` also pads the hyphens of the warning names in the ``*_DIAG_ON`` and
``*_DIAG_OFF`` macros: ``GCC_DIAG_OFF(unused-parameter)`` becomes
``GCC_DIAG_OFF(unused - parameter)``, which names an unknown warning, so the
warning is no longer silenced. The hook puts the hyphens back after running
astyle; astyle run by hand does not.

The hook runs on every staged ``.c``/``.cpp``/``.h`` file under ``Global/``,
``Engine/``, ``Gui/``, ``App/``, ``Renderer/``, ``PythonBin/`` and ``Tests/``
(not the bundled ``libs/``, nor the generated glad loaders in ``Global/``) and
**rejects the commit** if the file is not already formatted. It works with the
BSD (macOS) and the GNU (Linux, MSYS2) command-line tools. Install it once per
clone::

    cd Natron
    mkdir -p .git/hooks
    ln -s ../../.git-hooks/pre-commit .git/hooks/pre-commit

If the hook complains, re-format the offending file in place with the hook
itself, which runs astyle and restores the warning names, then re-stage it::

    .git-hooks/pre-commit --fix path/to/File.cpp
    git add path/to/File.cpp

The hook also checks that the ``SIGNAL()``/``SLOT()`` strings of these files are
normalized, with ``tools/normalize/normalize.py`` (Python 3.8 or later; see
``tools/normalize/README.md``). The string-based connections are the Qt 4 way,
not the recommended one with Qt 5 and Qt 6, where the pointer-to-member
``connect`` is checked at compile time; porting them is the long-term plan.
Until then, writing their strings in the normalized form (what
``QMetaObject::normalizedSignature()`` returns) avoids normalizing them again at
run time, at each ``connect()``. If the hook complains about the strings,
normalize and re-stage the file::

    python3 tools/normalize/normalize.py --modify path/to/File.cpp
    git add path/to/File.cpp

astyle's ``-p`` adds a space after the commas inside these strings, so the hook
normalizes astyle's output before comparing it, and ``--fix`` runs
``normalize.py`` after astyle. The Linux CI job runs ``normalize.py`` on the
whole of Natron's own code (the directories that ``.git-hooks/pre-commit --dirs``
prints) and fails when a file needs changes.

``normalize.py`` applies the rules of Qt 5.15's
``QMetaObject::normalizedSignature()`` by default, and those of Qt 6 with
``--qt=6``. On RB-2.6, Qt 5 is the reference, and the hook and CI check the Qt 5
spellings. Qt 6 spells some types differently (``QVector<T>`` and ``QList<T>``,
``> >`` and ``>>``, ``long int`` and ``long``, ...), and Qt 5 would not match
these spellings. The ``normalize`` program (``tools/normalize/main.cpp``, built
with the tests as ``build/tools/normalize/normalize``) calls Qt's own function,
so it applies the rules of the Qt it is built with; it is the reference that the
``normalize_tool`` test compares ``normalize.py`` with, using the same Qt's
rules.

On RB-2.6, fix the strings only with ``normalize.py`` without ``--qt``.
``--modify`` with ``--qt=6``, or with a Qt 6 build of ``normalize``, writes Qt 6
spellings (``QList<int>``, ``uchar``, ``std::pair<...>``) that a Qt 5 build does
not match, and that the Qt 5 check does not report, since Qt 5 leaves them as
they are.

A ``.clang-format`` file is also provided for editor integration, but astyle is
the authoritative formatter used by the hook.

Verifying a build
-----------------

The ``Tests`` module builds a Google Test suite from the ``Tests/*_Test.cpp``
files (``Curve_Test``, ``Image_Test``, ``KnobFile_Test``, the ``Ofx*_Test``
host-conformance tests, ``RenderThreadSafety_Test``…), listed in
``Tests/CMakeLists.txt``. The
tests are registered with CTest (``enable_testing()``) and built unless you pass
``-DNATRON_BUILD_TESTS=OFF``. Run them after building to confirm your toolchain
and your change are sane before opening a pull request.

The tests need an installed Google Test: googletest 1.14 or later, with its
CMake config (``find_package(GTest 1.14 CONFIG)``). The packages are ``gtest`` on macOS (MacPorts),
``mingw-w64-ucrt-x86_64-gtest`` on Windows (MSYS2 UCRT64;
``mingw-w64-clang-aarch64-gtest`` on CLANGARM64), ``libgtest-dev`` on Ubuntu
24.04 or later, ``gtest-devel`` on Fedora and RHEL 10 (EPEL), ``gtest`` on Arch Linux and
``googletest`` on FreeBSD; the Rocky Linux 9 SDK builds it (static). Ubuntu
22.04 (1.11), Debian 12 (1.12) and RHEL 9 (EPEL: 1.11) are too old. Without a usable googletest,
configuring stops with an error that names these packages: install one (or add
its prefix to ``CMAKE_PREFIX_PATH``), or configure with
``-DNATRON_BUILD_TESTS=OFF``. The configure log says which one is used
(``Tests: Google Test 1.18.0 (<prefix>/lib/cmake/GTest)``). Only Google Test is
linked, not Google Mock, which no test uses. The release scripts don't ship it:
it is a static library on macOS and in the Linux SDK, and the Windows packaging
script removes ``libgtest.dll`` with ``Tests.exe``.
