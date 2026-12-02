.. _maint-codebase-map:

Map of the Code Base
====================

This chapter is a directory-level tour. Use it to find *where* something lives;
the later chapters explain *how* each part works.

Top-level directories
---------------------

``Engine/``
    The core, GUI-free library. Nodes, the parameter ("knob") system, the
    rendering pipeline, the RAM/disk cache, the OpenFX host glue, the built-in
    effects (Roto, RotoPaint, Tracker, Read, Write, Group, Backdrop, Dot,
    Viewer, Precomp, …), color management, image classes, the project model,
    animation curves, serialization, and the Python API (the ``Py*`` classes).
    This is by far the largest and most important module. It links against Qt
    (for ``QObject``, threads, mutexes and containers) but **not** against any
    GUI widgets.

``Gui/``
    The Qt desktop application: the node graph (``NodeGraph*``), the OpenGL
    viewer (``ViewerGL``, ``ViewerTab*``), the animation curve editor
    (``CurveEditor``, ``CurveWidget``) and dope sheet (``DopeSheet*``), the
    dockable parameter panels (``DockablePanel``, ``KnobGui*``), roto and
    tracker panels, the preferences panel, the script editor, and dozens of
    custom widgets. Everything here can depend on ``Engine``; nothing in
    ``Engine`` may depend on anything here.

``App/``
    ``NatronApp_main.cpp`` — the ``main()`` for the ``Natron`` GUI executable.

``Renderer/``
    ``NatronRenderer_main.cpp`` — the ``main()`` for the headless
    ``NatronRenderer`` executable.

``PythonBin/``
    ``python_main.cpp`` — the ``natron-python`` interpreter: a plain Python
    interpreter set up with Natron's Python environment (it does not link the
    Engine). It doubles as Natron's Python package manager (see
    :ref:`maint-python`).

``Global/``
    Small shared headers used across all modules: ``Macros.h`` (namespace,
    version and compiler-diagnostic macros), ``Enums.h`` and ``GlobalDefines.h``
    (project-wide enums and typedefs), ``QtCompat.h`` (Qt5/Qt6 shims),
    ``GLIncludes.h`` (the ``glad`` OpenGL loader), ``KeySymbols.h`` (toolkit-
    independent key codes), and utility code (``StrUtils``, ``ProcInfo``,
    ``PythonUtils``, ``FStreamsSupport``).

``libs/OpenFX/HostSupport``
    Natron's OpenFX **host** support library: the C++ classes that
    implement the host side of the OpenFX plug-in contract, built with the parametric parameters of
    ``libs/OpenFX_extensions``. CMake builds openfx's own ``OfxHost`` target
    (``add_subdirectory(libs/OpenFX EXCLUDE_FROM_ALL)`` in the top-level
    ``CMakeLists.txt``, with Natron's ``OFX_*`` options).

``libs/``
    Bundled third-party libraries built from source: ``OpenFX`` and
    ``OpenFX_extensions`` (the plug-in API), ``ceres``/``openMVG``/``libmv``
    (the tracker's solver and matcher), ``Eigen3`` (linear algebra headers),
    ``md4c`` (Markdown), ``libtess`` (tessellation),
    ``qhttpserver`` (internal docs server) and ``SequenceParsing``.

``Tests/``
    The Google Test unit tests (``Tests/*_Test.cpp``, built as the ``Tests``
    executable), the Python drivers of the GUI tests and the headless tests
    (``Tests/gui/``), the OpenFX test plug-in ``NatronTestPlugin``
    (``Tests/OfxTestPlugin/``), and the test projects and images
    (``Tests/data/``). How to run them: :ref:`maint-tests`; the test layout
    and rules: the "Tests" section of :ref:`maint-guidelines`.

``Documentation/``
    The Sphinx sources for this manual (see :ref:`maint-contributing` for how the
    manual is organized and built).

``cmake/``
    CMake helper modules (for example ``PySide2FromPython.cmake``).

``.github/``
    The GitHub Actions workflows (CI, installers, forward merges).

``.git-hooks/``
    The ``pre-commit`` hook that runs astyle (see :ref:`maint-contributing`).

``tools/``
    Release and CI engineering: ``jenkins`` (the release build scripts),
    ``MacPorts`` and ``MINGW-packages`` port files,
    ``docker`` images (the Linux SDK), ``tart`` (macOS build virtual machines),
    ``utils`` (helper scripts, including the Python binding helpers
    ``sourceList.py`` and ``sourceCleanup.py``), ``valgrind`` suppressions, and
    ``genStaticDocs.sh``.

The file-name suffixes used in ``Engine`` and ``Gui`` (``FooFwd.h``,
``FooI.h``, ``FooPrivate.h``, ``FooSerialization.h``, ``PyFoo.h``,
``OfxFoo.h``, numbered ``Gui20.cpp`` files) are explained in
:ref:`maint-naming`.
