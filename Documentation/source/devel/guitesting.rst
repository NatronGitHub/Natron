.. _guiTesting:

Testing Natron's GUI from scripts
=================================

A Python script can drive the graphical interface of Natron and check the result, e.g. to
write a regression test or to make screenshots for the documentation. These features make this
possible:

- the :option:`--no-dialogs` command-line option: the message and question dialogs,
  including the startup prompts, are not shown, they return their default button and are
  printed to the standard error, so that nothing blocks the script. "Save changes?" is answered
  Discard and the file dialogs count as cancelled (see the list of answers in
  :option:`--no-dialogs`);
- :meth:`natron.quit(exitCode)<NatronEngine.PyCoreApplication.quit>`: closes the projects
  without asking to save them and exits with *exitCode*, so that the result of the test is
  the exit status of Natron;
- :meth:`app.saveScreenshot(filePath, scriptName)<NatronGui.GuiApp.saveScreenshot>`: saves an
  image of the main window, or of a tab or pane, including the content of the viewers and of
  the other OpenGL widgets. Only the widgets of Natron are captured, never the screen;
- the test runner, :option:`--test`, and its test-only module ``NatronGuiTest`` (synthetic mouse and
  key events in the viewer and the node graph, a wait for the renders, dialog answers):
  see :ref:`guiTests`.

How the script runs
-------------------

Natron runs the script given on the command line while it creates the project, before the
event loop starts and before the main window is shown on screen. Do the test from a timer, so
that it runs once the GUI is up::

    Natron --no-dialogs --no-settings --cache-dir /tmp/natron-test-cache test_transform.py

*--no-settings* uses the default preferences, so that the test does not depend on the user's
preferences, and :option:`--cache-dir` gives it caches of its own, which leave the user's disk caches
alone. In the script, *app* is the :doc:`GuiApp<PythonReference/NatronGui/GuiApp>` of the
project. Import Qt through `qtpy <https://github.com/spyder-ide/qtpy>`_, which Natron bundles: it
gives the PySide module that Natron uses (PySide2 with Qt 5, PySide6 with Qt 6) under one name.

When Natron runs a script, it does not create a viewer: create one with
``app.createNode("fr.inria.built-in.Viewer")``.

Example: a screenshot of the viewer
-----------------------------------

This script creates Read → Transform → Viewer1, waits for the viewer, saves screenshots and
exits with 0 on success and 1 on failure. It needs the openfx-io and openfx-misc plug-ins (set
*OFX_PLUGIN_PATH* if they are not installed), and an image to read::

    from NatronGui import natron
    from qtpy import QtCore

    IMAGE = "/path/to/image.png"
    OUT = "/tmp"

    def setUp():
        try:
            read = app.createNode("fr.inria.built-in.Read")
            read.getParam("filename").set(IMAGE)
            transform = app.createNode("net.sf.openfx.TransformPlugin")
            transform.connectInput(0, read)
            viewerNode = app.createNode("fr.inria.built-in.Viewer")  # Viewer1
            viewerNode.connectInput(0, transform)
            app.getViewer("Viewer1").renderCurrentFrame(True)
        except Exception:
            natron.quit(1)
            return
        # let the viewer render and redraw, then check
        QtCore.QTimer.singleShot(3000, check)

    def check():
        status = 1
        try:
            ok = app.saveScreenshot(OUT + "/mainWindow.png")
            ok = app.saveScreenshot(OUT + "/Viewer1.png", "Viewer1") and ok
            status = 0 if ok else 1
        finally:
            natron.quit(status)  # the last call of the callback

    QtCore.QTimer.singleShot(500, setUp)

Run it and check the exit status::

    Natron --no-dialogs --no-settings --cache-dir /tmp/natron-test-cache test_screenshot.py; echo "exit status: $?"

The GUI smoke test of the Natron sources, ``Tests/gui/run_gui_smoke_test.py``, is a longer
version of this example that also checks that the screenshots are not black, and that
quitting with :meth:`natron.quit()<NatronEngine.PyCoreApplication.quit>` or by closing the main
window does not block on "Save changes?" and leaves no auto-save behind. CTest runs it as
*GuiSmokeTest*; it is skipped (exit status 77) when there is no display, in CI unless
*NATRON_GUI_TESTS=1* is set, or when the plug-ins are missing.

To catch crashes, run Natron under a debugger: with ``--debugger``, the smoke test runs Natron
through ``Tests/gui/natron-lldb.sh``, which runs it under lldb in batch mode, prints the
backtrace of all threads on a crash and exits with status 139 (on macOS, this also avoids the
system "quit unexpectedly" dialog). When it receives TERM, INT or HUP (e.g. on a timeout), it
kills Natron too, which lldb runs in its own process group. The environment variable *NATRON_TEST_WRAPPER* can give
another command to run Natron with. ``natron-lldb.sh`` also works for *NatronRenderer*,
*natron-python* and the *Tests* binary::

    Tests/gui/natron-lldb.sh -o backtrace.txt build/Renderer/NatronRenderer -t script.py

Tips
----

- Call :meth:`saveScreenshot<NatronGui.GuiApp.saveScreenshot>` from the main thread: from the
  script, a timer or a GUI callback. In render threads (e.g. the *afterFrameRender* callback)
  it does nothing and returns False.
- :meth:`natron.quit()<NatronEngine.PyCoreApplication.quit>` removes the auto-saves of the
  projects, and it waits until Natron has finished loading, no nested event loop of Natron (e.g. a
  modal dialog) is running and no project is being saved. Make it the last call of the callback:
  the projects may be closed as soon as the event loop runs, e.g. during a loop that calls PySide's
  ``QCoreApplication.processEvents()``, which Natron doesn't know about. For the same reason, a
  request to close the main window during such a loop is not deferred: wait with timers
  (``QTimer.singleShot()``), as in the example above, rather than with such loops.
- In the GUI, the output of the script (``print``) goes to the Script Editor. To see it in the
  terminal, write to ``sys.__stderr__``.
- A crash at exit, after the projects were closed, changes the exit status (139 for a
  segmentation fault): run the test under a debugger to get the backtrace, or also write the
  result of the test to a file before calling
  :meth:`natron.quit()<NatronEngine.PyCoreApplication.quit>`.
- :meth:`natron.quit()<NatronEngine.PyCoreApplication.quit>` also works with
  *NatronRenderer*, e.g. to make a rendering script exit with an error status.

.. _guiTests:

Automated GUI tests (Natron --test)
-----------------------------------

A GUI test is a Python script that drives the Natron user interface the way a user would (key
presses, mouse drags in the viewer and the node graph, dialog answers) and checks the result. Natron
runs it with :option:`--test`, then quits with a status that tells whether the test passed:

.. code-block:: sh

    Natron --test Tests/gui/test_smoke.py

The in-tree tests are in ``Tests/gui/`` (``test_*.py``, with the helpers of ``natrontest.py``).
CMake registers each one as a ``ctest`` test named ``gui.<name>`` with the ``gui`` label:
``ctest -L gui`` runs only the GUI tests, and ``ctest -LE gui`` all the other tests. They need a
display and OpenGL: without them (e.g. on Linux without ``DISPLAY``: run them under ``xvfb-run``),
they are reported as skipped. In CI (``CI`` set), they only run where the job sets
``NATRON_GUI_TESTS=1``, and are skipped otherwise: the Linux job of ``.github/workflows/ci.yml``
sets it, and runs them under ``xvfb-run`` with the openbox window manager (they are skipped if there is no OpenGL
context). Configure with ``-DNATRON_BUILD_GUI_TESTS=OFF`` (a CMake option, unlike the environment variable
``NATRON_GUI_TESTS``) not to register them. Their caches go to the build tree (:option:`--cache-dir`). The plug-ins of
``Tests/OfxTestPlugin`` are on their ``OFX_PLUGIN_PATH``,
before the user's one (with CMake older than 3.22, before the ``OFX_PLUGIN_PATH`` of the configure
step); a test that needs another plug-in (e.g. openfx-misc's Transform) is skipped
when that plug-in is not found. The built-in Tracker is always listed, but it is made of
openfx-misc's Transform and CornerPin: a test that creates or loads a Tracker requires
``TRACKER_PLUGINS`` (``natronheadless.py``, also in ``natrontest.py``).

A test that needs no user interface is a headless test instead: ``Tests/gui/headless_<name>.py``,
run by ``NatronRenderer --no-settings --cache-dir <folder> -t`` (the Natron settings are neither restored from the
user's preferences nor saved in them, and the caches go to the build tree, with their cache version) and
registered as ``headless.<name>`` with the ``headless`` label. It
uses the helpers of ``natronheadless.py`` (which only import ``NatronEngine``), and runs in CI on
every platform.

Testing plug-ins with a Natron build
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The tests of an OpenFX plug-in that run through Natron, headless (``NatronRenderer -t``) or with the
user interface (``Natron --test``; under ``xvfb-run`` on Linux), are in
`Natron-Tests <https://github.com/NatronGitHub/Natron-Tests>`_, in ``plugins/<repository>/``, each
directory with its own ``run_tests.sh``. The plug-in repositories' CI doesn't run them: Natron's
package workflows run them on each package, with the plug-ins bundled with it. To run them on a
plug-in under development, with a recent Natron build, use the public pre-release
`natron_testing <https://github.com/NatronGitHub/Natron/releases/tag/natron_testing>`_ of Natron,
which needs no token and has these assets:

- ``https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Linux-x86_64.tar.xz``
- ``https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Linux-aarch64.tar.xz``
- ``https://github.com/NatronGitHub/Natron/releases/download/natron_testing/natron_testing-commit.txt``:
  the Natron commit the archives were built from (one line).
- ``https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Linux-x86_64-commits.txt``
  and ``Natron-RB-2.6-Linux-aarch64-commits.txt``: the commits that each archive was built from,
  one ``<repository> <commit>`` line each, for ``Natron`` and the bundled plug-ins (``openfx-io``,
  ``openfx-misc``, ``openfx-arena``, ``openfx-gmic``), as shown in Natron's About dialog. The two
  archives have the same Natron commit, but the plug-ins are built from their moving branches, so
  their commits may differ between the archives.

The release also has a ``.sha256`` for each archive, the Natron-Tests results of each archive
(``Natron-RB-2.6-Linux-<arch>-tests-summary.txt``, ``-tests.txt`` and ``-tests-failures.zip``), and
the macOS and Windows packages with their results (see "The natron_testing pre-release" in
:doc:`../maintainers/github-builds`).

They are the Linux portable archives of the RB-2.6 branch, built in the Rocky Linux 9 SDK: they need
the system libraries listed in "Runtime requirements of the Linux binaries" in ``INSTALL_LINUX.md``,
and bundle the official plug-ins in ``Plugins/OFX/Natron``. Each archive has one top-level
directory (``Natron-RB-2.6-<date>-<commit>-Linux-<arch>-no-installer``), with the ``Natron`` and
``NatronRenderer`` launchers.

The ``Linux packages`` workflow (``.github/workflows/linux_packages.yml``) replaces these assets in
place, under the same names, on its weekly run (Sunday) and when it is run on demand on RB-2.6, only
if both archives were built and passed Natron-Tests (known failures excepted), together with their
test results, and ``natron_testing-commit.txt`` last. If either archive fails, none of the assets is
updated, so that they always come from the same Natron commit: a run that fails before the upload
leaves the previous assets. Pull requests, tags and other branches never update them. An update
deletes each asset before uploading its replacement, so during an update (a few minutes) a
download may fail or get files from two builds, and an asset may stay missing until the next run if
the upload fails: retry the download, and compare ``natron_testing-commit.txt`` before and after.

Each suite's ``run_tests.sh`` fetches the test helpers, ``natronheadless.py`` and ``natrontest.py``
(which are not in the archives), from ``Tests/gui`` at ``NATRON_COMMIT``: give it the published
commit, so that they match the build. Natron loads only the plug-ins of ``OFX_PLUGIN_PATH``, not its
bundled ones: give it the plug-in under test, and a copy of the bundled plug-ins without it (the
tests need openfx-misc's Constant, for example). With openfx-gmic::

    base=https://github.com/NatronGitHub/Natron/releases/download/natron_testing
    curl -fsSL -o natron.tar.xz "$base/Natron-RB-2.6-Linux-x86_64.tar.xz"
    commit=$(curl -fsSL "$base/natron_testing-commit.txt")
    mkdir natron && tar -xJf natron.tar.xz -C natron --strip-components=1
    cp -R natron/Plugins/OFX/Natron bundled && rm -rf bundled/GMIC*.ofx.bundle
    # the branch with the new test (that of its Natron-Tests pull request), or master
    git clone --depth 1 -b master https://github.com/NatronGitHub/Natron-Tests.git
    NATRON_BIN_DIR=$PWD/natron OFX_PLUGIN_PATH=$PWD/build/plugins:$PWD/bundled NATRON_COMMIT=$commit \
        NATRON_TESTS_NO_SKIP=1 xvfb-run -a -s "-screen 0 1920x1200x24" \
        Natron-Tests/plugins/openfx-gmic/run_tests.sh

Run it on the plug-in built with the fix and on the one built without it: the new test should
fail without the fix and pass with it (``NATRON_TESTS_NO_SKIP=1``: a test that skips fails, so
it can't look green). ``run_tests.sh`` prints one ``PASS``, ``FAIL`` or ``SKIP`` line per test,
and exits with status 1 if a test failed (or, with ``NATRON_TESTS_NO_SKIP=1``, skipped) or the
plug-in under test is missing, 77 if Natron is missing or no test passed, and 0 otherwise. Each
test's ``NatronRenderer -t`` or ``Natron --test`` exits with status 0 if it passed, 77 if it was
skipped (e.g. a plug-in it needs is missing, or no OpenGL context), and another status if it failed
(see `Test mode`_).

Test mode
~~~~~~~~~

``Natron --test script.py`` runs the script once the user interface is shown and the project is
created (or loaded, if a project file is also given on the command line), then quits. The exit
status is 0 if the script returns normally, 77 if it is skipped (:func:`NatronGuiTest.skip`, no
display or no OpenGL), and 1 if it raises an exception (e.g. a failed ``assert``), if Natron fails to
start, if a dialog or menu was unexpected, or if the test runs longer than ``NATRON_TEST_TIMEOUT``
seconds (120 by default: the test is then killed, after printing the Python tracebacks of all
threads). ctest gives each script 180 seconds; a script that needs longer has the line
``# NatronGuiTest: timeout <seconds>``, with the reason next to it, which sets both timeouts (Natron's
30 seconds before ctest's). A script that needs an environment variable has the line
``# NatronGuiTest: env <NAME>=<value>``, one per variable, which ctest sets for it: the value is taken
literally (no quotes, no variable expansion) and can't contain ``;``. A crash ends Natron with the
signal (ctest reports it as a failure). A ``sys.exit(status)`` or :meth:`natron.quit(status)<NatronEngine.PyCoreApplication.quit>` in the
script sets the exit status. The script still runs to its end after ``natron.quit()``, and if it
fails afterwards, the test fails. The Python output is not buffered (``PYTHONUNBUFFERED=1``).

The test mode implies :option:`--no-settings` (and the default shortcuts), and sets
``NATRON_TEST_NO_FOCUS=1``, so that the test never takes the keyboard focus or activates a window. It does **not** imply
:option:`--no-dialogs`, which hides parts of the user interface: the tests run in a clean environment
(e.g. a valid OpenColorIO configuration, so that there is no startup dialog), and the dialogs are shown
and work as usual. The test mode also isolates the test from the user's session:

- auto-saves are neither written nor restored, and the "An auto-saved project was found" question
  is never asked (the user's auto-saves are left untouched);
- Natron does not check for updates, and does not ask about the default appearance, the shortcuts or
  the OpenColorIO configuration (set ``OCIO``);
- a test that expects a modal dialog or a menu gives its answer beforehand with
  :func:`NatronGuiTest.setDialogAnswers`: when the dialog is shown, its button is clicked (or the menu
  item triggered), so that the real code runs. A modal dialog or menu that gets no answer is
  **unexpected**: it is printed, closed so that it does not block, and the test fails, even if it is
  skipped afterwards;
- the settings are neither read from nor written to the user's preferences: the Natron settings, the plug-in
  settings (which are not read either: the plug-ins keep their defaults), the shortcuts, the window geometry, the file dialog state, the Tab dialog's plug-in ranking, the colour palette and the
  cache version are not saved, and all the settings (these, and the others, e.g. the recent files) are
  read from and written to a temporary directory of the run, in the INI format, removed when Natron exits.
  Natron's own settings (all but the recent files) don't read the system-wide settings files either. A
  test that sets one of them for Natron to read writes it there:
  ``QtCore.QSettings(QtCore.QSettings.IniFormat, QtCore.QSettings.UserScope, "INRIA", "Natron")``.
  The renders in a separate process that a test starts run with :option:`--no-settings`, so they don't
  save the Natron settings either. The one setting still read from the
  user's preferences is the Windows option that opens a console window at startup, which Natron reads
  before it knows that it runs a test;
- the disk caches (the cached images, the OpenFX plug-in cache and the OpenCL program binaries) are in a
  folder of the run, in its temporary settings directory, removed when Natron exits, unless
  :option:`--cache-dir` is given (``ctest`` gives a folder of the build tree) or
  ``NATRON_DISK_CACHE_PATH`` is set: a test run by hand never uses the user's caches. The renders in a
  separate process that a test starts get the same folder, and keep its cache version in it, not in the
  user's preferences;
- the dialogs are recorded (:func:`NatronGuiTest.getDialogLog`).

The test mode does not isolate everything:

- a test that opens a project file, and is ended by the watchdog or a crash, leaves that project's
  ``.lock`` file: give the tests copies of the projects;
- a test run by hand that is ended by the watchdog or a crash leaves its temporary settings directory
  (``NatronGuiTest-settings-*`` in the temporary folder), with the disk caches of the run, which can be
  large: delete it by hand;
- ``NATRON_TEST_NO_FOCUS=0`` (set explicitly) lets the windows take the focus;
- debug builds do not trap floating point exceptions in test mode: the OpenGL driver's threads (e.g.
  Mesa llvmpipe's, under Xvfb) inherit the trapping, and their shaders raise exceptions.

In debug builds only, ``Natron`` and ``NatronRenderer`` trap floating point exceptions (e.g. a division
by zero). With the environment variable ``NATRON_NO_FP_TRAPS`` set to ``1``,
they don't, in any thread, and print a warning at startup. The test mode sets it for its child
processes, and so do the Python test drivers (``natron_env()`` in ``Tests/gui/natronrunner.py``),
except for a few checks that pass the caller's value through (e.g. the prompt check of
*RendererQuitTest*).

A test script runs from the event loop, once the main window is shown: it needs no timer, and
Natron quits when the script returns, as with
:meth:`natron.quit(status)<NatronEngine.PyCoreApplication.quit>`.

The output of the script (``print()``, tracebacks) goes to the terminal, not to the Script Editor.

Writing a test
~~~~~~~~~~~~~~

The script runs with the variable ``app`` set to the application instance (as ``app1``), and its
directory on ``sys.path``. A test is a sequence of user actions, each followed by a wait for the
renders and events it triggers, then checks:

.. code-block:: python

    import NatronGuiTest
    from natrontest import *          # Tests/gui/natrontest.py

    require_plugin(GENERATOR)         # skips the test if the plug-in is missing

    gen = app.createNode(GENERATOR)
    app.getNode("Viewer1").connectInput(0, gen)
    NatronGuiTest.sendKey("Viewer1", "F")   # fit the image in the viewer
    assert NatronGuiTest.waitIdle()

    app.selectNode(gen, True)
    NatronGuiTest.sendKey("NodeGraph", "Backspace")   # delete, as the user does
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+Z")      # and undo
    assert NatronGuiTest.waitIdle()
    assert app.getNode(gen.getScriptName()) is not None

Never use fixed delays: :func:`NatronGuiTest.waitIdle` returns as soon as the renders are done and
their results are displayed.

To find a widget (e.g. with PySide's ``QWidget.findChild()``), use its stable name (see
:ref:`widgetNames`): ``nodeGraph`` for the node graph, the fully qualified node name for a settings
panel, the param script name for the first widget of a parameter (and the ``paramName`` Qt
property for all its widgets), the tab script name (e.g. ``Viewer1``) for a viewer, ``TimeLine``,
``PropertiesBin``, and ``nodeCreationDialog`` (with its ``NodeCreationDialogLineEdit``) for the node
creation dialog.

The tests of the panes and windows use the helpers of ``Tests/gui/natronpanes.py``: the panes and their
tabs, the header buttons and the menu of a pane (``pane_menu(name, "Split vertical")``), tab drags,
the menu bar, a file dialog answer that types a path, and the description of the layout.

A widget that Natron deletes with ``QObject::deleteLater()`` (e.g. a closed pane) stays alive until
the test ends: the test runs from one event of the event loop, and :func:`NatronGuiTest.waitIdle`
does not delete it. Call ``QCoreApplication.sendPostedEvents(None, QEvent.DeferredDelete)`` first
(``process_deferred_deletes()`` in ``natronpanes.py``) to check that it was deleted.

A test lists the widgets with ``all_widgets()`` and ``top_level_widgets()`` of ``natrontest.py``, not
with ``QApplication.allWidgets()`` and ``QApplication.topLevelWidgets()``. Shiboken finds a wrapper by the
address of its C++ object. The wrapper of an object that is not a ``QObject`` (e.g. a ``QTreeWidgetItem``)
stays registered after C++ deletes the object, while Python still references it (seen with PySide6), and a
widget made later at the same address comes back as that wrapper. The helpers keep only the ``QWidget``
wrappers, so such a widget is missing from their list.

A test reads the rows of a tree view (e.g. the dope sheet's ``Natron::HierarchyView``) with ``tree_rows()``
and ``tree_children()`` of ``natrontest.py``, which go through the view's model (``QModelIndex`` values), not
with ``topLevelItem()`` and ``child()``. PySide6 makes the wrapper that ``child()`` returns a child of the
wrapper of its parent item: when the parent's wrapper is freed during a walk, its children's wrappers become
invalid while their rows still exist ("Internal C++ object already deleted"). Use a ``QModelIndex`` before
the rows change (e.g. ``visualRect(index)`` to click a row), and don't keep the wrappers of other objects that
are not a ``QObject`` longer than needed.

The helpers of ``natrontest.py`` drive the widgets that have no unique name: ``find_widgets()`` finds
widgets by a predicate (and keeps their PySide wrappers: with PySide, deleting the wrapper of a widget
can invalidate the wrappers of its children, which then raise "Internal C++ object already deleted"),
``param_widgets()`` the fields of a parameter in the open settings panels, ``param_field()`` one of them
by its class and dimension (with ``count``, it also checks how many such fields the parameter has), which
``click_param_field()`` clicks and ``field_keys()`` types keys in, ``set_field()`` types in a field and
presses *Return*, ``context_menu()`` chooses an item of the right-click menu of a widget,
``click_page()`` shows a page of a settings panel, and ``undo()`` and ``redo()`` press the shortcuts of
*Edit > Undo* and *Edit > Redo* in a panel or in the node graph. ``dot()`` creates a named Dot,
``input_name()`` gives the node connected to an input, ``input_index()`` the input that has a label,
``edge_point()`` a point of an arrow of the node graph, ``set_option()`` sets a menu parameter by its
option, ``rename_dialogs()`` lists the rename dialogs shown, ``roto_items()`` gives the items of a Roto
context, ``control_points()`` the positions of a shape's points, and ``displayed_red()`` the red value
that a viewer displays at a point (the alpha, when it shows the alpha channel).

The functional tests of the main panels:

- Node Graph: ``test_graph_create_connect.py`` (the *Tab* dialog, connecting and disconnecting arrows),
  ``test_graph_select_edit.py`` (selection, moves, rename, disable, delete, rearrange),
  ``test_graph_copy_paste.py`` (copy, cut, paste, duplicate, clone, declone),
  ``test_graph_group_backdrop_view.py`` (group and ungroup, backdrops, framing, the navigator),
  ``test_graph_insert_extract.py`` (dropping a node onto an arrow, extract, *Ctrl+click*, *Ctrl+F*, *Shift+X*);
- Properties panel: ``test_param_edit.py`` (each parameter type, folding groups, pages),
  ``test_param_animate_link_expr.py`` (keys, links, expressions, reset from the right-click menu),
  ``test_param_field_commit.py`` (what leaving a numeric field commits, also when it shows an expression),
  ``test_param_field_undo.py`` (*Ctrl+Z* and the redo keys while typing in a field and after *Return*),
  ``test_param_field_text.py`` (what leaving a multi-line text field commits),
  ``test_param_drag_link.py`` (*Ctrl+drag* and *Ctrl+Shift+drag* links), ``test_properties_bin.py``
  (several panels and the buttons of their header), ``test_hover_focus_committed_field.py`` (a field keeps the
  keyboard focus until Return, then the viewer under the mouse gets it, unless a modal dialog shows),
  ``test_param_interact_aspect.py`` (the size and aspect ratio of an OpenFX parameter interact),
  ``test_param_parametric.py`` (the curve view of a parametric parameter: deleting and adding control points, the
  Reset button for one, all or some of the curves, with their undo);
- Script Editor: ``test_script_editor.py`` (running a script, its output and errors, the history, script files),
  ``test_script_editor_output.py`` (the output shown as written, also that of pasted Python, the history,
  Show/Hide Output and auto-declared variables buttons), ``test_script_editor_callbacks.py`` (the output and errors
  of the Python callbacks);
- Python panels: ``test_pypanel_keys.py`` (the keys that a docked or floating Python panel doesn't take, Escape);
- Project: ``test_project_file.py`` (new, open, save, save as, recent files), ``test_project_reload_close_version.py``
  (reload, close, new project version, open in an empty window, a recent file that is gone),
  ``test_preferences_dialog.py``, ``test_preferences_appearance_colors.py`` (the Appearance colours apply when they
  change, with one restyle of the application for the changes of one pass of the event loop, which restyles each
  widget a few times),
  ``test_preferences_theme.py`` (the Dark, Light and Custom themes, and what must stay readable in the Light
  theme: the selected nodes and links of the node graph, also with a light selection colour, the derivative
  handles of the Curve Editor, the text of the tables, the curves of parametric parameters);
- Viewer, Roto/RotoPaint and Tracker: the tests listed in `Coverage: Viewer, Roto/RotoPaint and Tracker`_ below.
  They use the helpers of ``natrontest.py`` for the named controls of the viewer: ``find_widget()``,
  ``click_widget()``, ``choose()`` (an item of a menu button), ``menu_items()`` and ``type_in_field()``.

The NatronGuiTest module
~~~~~~~~~~~~~~~~~~~~~~~~

``NatronGuiTest`` is a test-only module: it exists only in Natron's test mode (:option:`--test`) and is
not part of the Natron Python API, which keeps its backward compatibility commitment. It sends
synthetic Qt events to the widgets; the real mouse cursor and the keyboard are not used. With the
synthetic focus (``NATRON_TEST_NO_FOCUS``), the Enter and Leave events that the window system sends for
the real mouse cursor are dropped, so that the panel under it never takes the undo stack or the focus
during a test.

.. module:: NatronGuiTest

.. function:: waitIdle(timeout=30.0, settle=0.2)

   Process the events until no render (viewer, Write, node preview) has been running for *settle*
   seconds, so that the results of the renders are displayed. Return ``True``, or ``False`` if this
   did not happen within *timeout* seconds. The Python lock is released while waiting, so that
   the renders can run Python expressions.

.. function:: isRendering()

   Return ``True`` if a render is running or queued.

.. function:: restartRenderTask(nodeName)

   Restart the Progress panel task of the render of the node *nodeName* (its fully qualified
   name), as its Restart button does: a finished task renders its frame range again, a paused one
   goes on from the first frame of the task that was not rendered. Raise :class:`ValueError` if
   the node has no task.

.. function:: renderTaskMessage(nodeName)

   Return the *Task* column of the Progress panel task of the render of the node *nodeName* (its
   fully qualified name): the file that the render writes, its *Proxy File* for a render at a
   render scale. Raise :class:`ValueError` if the node has no task.

.. function:: getTimelineKeyframes()

   Return the frames of the timeline's keyframe marks, as a list of integers: one per key of a parameter shown in
   an open settings panel, so that a frame where two parameters have a key is listed twice.

.. function:: penEvent(target, type, x, y, button='left', modifiers='', windowSystem=False)

   Send a mouse event to *target*: a viewer (its node script name, e.g. ``"Viewer1"``), at the
   canvas coordinates (*x*, *y*) (the coordinates of the image and of the overlays); the node graph
   of the project (``"nodeGraph"``, its object name, or ``"NodeGraph"``), or another node graph by its
   object name, at the node graph coordinates (*x*, *y*) (as returned by
   :func:`Effect.getPosition()<NatronEngine.Effect.getPosition>`); the curves of the Curve Editor
   (``"curveEditor"``, its tab script name, or ``"CurveEditorCurves"``), at the curve coordinates (*x* a
   time, *y* a value); the keyframes of the Dope Sheet (``"dopeSheetEditor"`` or ``"DopeSheetView"``) and a
   timeline of the first viewer (``"TimeLine"``, the first widget of that name; with several viewers, find the
   others' with PySide), at the time *x* and the widget *y* (for the Dope Sheet, the *y* of a
   row is given by :func:`getTreeItemPosition`); a tree (e.g. ``"CurveEditorTree"``,
   ``"DopeSheetHierarchy"``), at the coordinates of its items (see :func:`getTreeItemPosition`); or any
   other widget by its object name, at its widget coordinates (also a widget of the Curve Editor, the Dope Sheet
   or a timeline that has another object name). *type* is
   ``"press"``, ``"doubleclick"`` (the second press of a double click: Qt sends a press, a release, a
   double click and a release), ``"move"`` or ``"release"``; *button* is ``"left"``, ``"middle"``, ``"right"`` or
   ``"none"``; *modifiers* is a ``+``-separated list of ``Shift``, ``Ctrl``, ``Alt`` and ``Meta``
   (``Ctrl`` is the Command key on macOS, as in Natron's shortcuts). A move has the buttons pressed by
   the previous press events. The widget gets *Enter* and *Leave* events as the pointer moves from a
   widget to another. In test mode, the position of the last pen event is also the position of the
   cursor for the code that works at the cursor (a node created in the node graph, a zoom with the
   keyboard, a menu), which never reads the real cursor. Before the first pen event, that position is
   the centre of the main window.
   A press, and a key sent with :func:`sendKey`, first send *FocusOut* to the previous target and
   *FocusIn* to the new one, as a click or typing would: the window is not activated (no focus is
   taken from the user), but the widgets react as usual, e.g. the node graph becomes the last focused
   graph, which pasting and rendering with *F7* use. An *Enter* that gives the focus (inside Natron, the
   focus follows the mouse, unless a text field has it) moves the synthetic focus too, before the event
   itself, except in a window deactivated by :func:`setWindowActive`, whose widget then gets the focus
   when the window is activated again. A press in a window that is not active also sends
   it a *WindowActivate* event, once, as the activation by a real click would, without activating the
   window: e.g. the node graph's scene becomes active: its items are only active
   (``QGraphicsItem::isActive()``) in an active scene, and the node graph only picks active items.
   The node graph coordinates stay those of the nodes when the view is panned or framed (*F*).
   During a drag and drop started by the test (e.g. a *Ctrl+drag* of a parameter, which calls
   ``QDrag::exec()`` and would follow the real mouse), the move and release events go to their target as
   drag events instead, as ``QDrag::exec()`` sends them: to the nearest widget that accepts drops,
   *DragEnter* and *DragLeave* as the pointer goes from a widget to another, *DragMove*, and *Drop* on the
   release, with the modifiers of the event. A widget that refused the *DragEnter* or the last *DragMove*
   gets no *Drop*, only a *DragLeave*.
   With *windowSystem* ``True``, the event goes through ``QGuiApplication``, as a mouse event of the window
   system does (``qt_handleMouseEvent()``, which ``QTest`` uses), instead of being sent to the widget: Qt
   updates its own record of the pointer position and of the buttons, drops a move to the position of the
   previous one, and gives the event to the open popup, if there is one, else to the widget under the pointer in
   the target's window. Qt 6's ``QMenu`` needs it: it compares the pointer with Qt's record of where it was when
   the menu opened. Qt also sends its own *Enter* and *Leave* events then. The press comes later than the
   double-click interval after the previous one, so Qt never makes it a double click, and *type* can't be
   ``"doubleclick"``; a drag started by the test takes no such events.

.. function:: drag(target, x0, y0, x1, y1, steps=10, button='left', modifiers='')

   Drag from (*x0*, *y0*) to (*x1*, *y1*) in *target* (see :func:`penEvent`): a move, a press,
   *steps* moves, and a release.

.. function:: sendKey(target, keys)

   Send *keys* to *target* (a viewer node script name, the node graph, or a widget by its object name,
   as for :func:`penEvent`). *keys* uses the portable
   text of ``QKeySequence``, e.g. ``"F"``, ``"Ctrl+Z"``, ``"Backspace"``, ``"Return"``, or several keys
   separated by commas. As for a real key press, a key that the target does not handle itself
   triggers the matching shortcut of the window's menus, e.g. *Edit > Undo*.

.. function:: keyEvent(target, type, key, modifiers='')

   Send one key press (*type* ``"press"``) or key release (``"release"``) of *key* to *target* (as for
   :func:`sendKey`), without the shortcuts: e.g. a modifier key held during pen events, which the Roto
   overlay counts from its key events (the Ctrl and Shift modifiers of the ellipse and rectangle tools, Ctrl
   for the clone offset). *key* is a single key in the portable text of ``QKeySequence``, or ``"Shift"``,
   ``"Ctrl"``, ``"Alt"`` or ``"Meta"`` for a modifier key; *modifiers* (as for :func:`penEvent`) are the
   modifiers already held. The press of a modifier key has its own modifier, its release no longer has it,
   as the window system reports them. Pass the held modifiers to the pen events too, e.g.
   ``drag(..., modifiers="Ctrl")``.

.. function:: hasFocus(target)

   Whether *target* (as for :func:`penEvent`), resolved through its focus proxies, has the keyboard
   focus (the synthetic one with ``NATRON_TEST_NO_FOCUS``).

.. function:: syntheticFocus()

   ``True`` with the synthetic focus (``NATRON_TEST_NO_FOCUS``, the default in test mode), ``False`` with
   the real one (``NATRON_TEST_NO_FOCUS=0``); ``natrontest.synthetic_focus()`` returns it.

.. function:: draftRender()

   Whether the viewers render in draft mode, as they do during the drag of an overlay: ``False`` once the
   drag is over.

.. function:: setFocus(target, reason='other')

   A programmatic ``QWidget::setFocus()`` on *target* (as for :func:`penEvent`), resolved through its
   focus proxies: what a Python callback or Natron's own code can do, e.g. during a drag, which no user
   action can (a pointer held down keeps the focus where the drag started). With the synthetic focus, the
   synthetic focus moves as the real one would; in a window deactivated by :func:`setWindowActive`, the
   widget gets it when the window is activated again. With *reason* ``'mouse'``, the focus is the one that
   Qt gives for a mouse wheel over a widget that takes the wheel focus (``Qt::MouseFocusReason``), which
   the harness's wheel events don't give, since they are not spontaneous; the reason applies only in an
   active window. The numeric fields, which refuse the focus of a wheel in their ``focusInEvent()`` through
   ``GuiTest::clearFocus()``, lose the synthetic focus too; a widget that calls ``QWidget::clearFocus()``
   keeps it.

.. function:: setWindowActive(target, active)

   Deactivate the window of *target* (*active* ``False``), as when the user switches to another
   application: the widget that has the focus in that window gets *FocusOut*, and Natron sees the window
   as inactive. Activated again (*active* ``True``), the window gives the focus back to that widget
   (*FocusIn*). A key or a press in a deactivated window activates it, as a click would. No real window is
   activated or deactivated: it needs the synthetic focus (``NATRON_TEST_NO_FOCUS``, the default).

.. function:: getEdgeLine(node, inputNb)

   Return the arrow of the input *inputNb* of *node* (its fully qualified name, e.g. ``"Group1.Blur1"``), or its
   output arrow if *inputNb* is -1, as ``((x1, y1), (x2, y2))`` in the node graph coordinates of
   :func:`penEvent`: (*x1*, *y1*) is the end at the node (the arrow head of an input), (*x2*, *y2*) the other end
   (the source node, or the tail of an unconnected input). ``None`` if the arrow is hidden. A drag from a point
   of an input arrow to a node connects the input to that node, and to an empty area disconnects it.

.. function:: isEdgeDashed(node, inputNb)

   Return whether the arrow of the input *inputNb* of *node* (its fully qualified name) is drawn dashed, as those
   of the inputs that a Viewer doesn't show.

.. function:: isEdgeFaded(node, inputNb)

   Return whether the arrow of the input *inputNb* of *node* (its fully qualified name) is drawn faded, as those
   of the optional inputs that aren't dashed.

.. function:: getEdgeStyle(node, inputNb)

   Return how the arrow of the input *inputNb* of *node* (its fully qualified name), its output arrow if
   *inputNb* is -1, or the connection hint of the node graph of *node* to an input (-2) or from an output (-3),
   is drawn when it is not selected, highlighted or rendering, as a dict: ``width`` (the width of its pen),
   ``color`` (``(r, g, b, a)``, from 0 to 1), which the *Link thickness* and *Link color* preferences set, and
   ``dpiScale``, the interface scale that the *Link thickness* is multiplied by.

.. function:: getVisibleRect(graph='NodeGraph')

   Return the part of a node graph (as for :func:`penEvent`) shown in its view, as ``(x, y, width, height)``
   in the node graph coordinates of :func:`penEvent`.

.. function:: wheelEvent(target, x, y, delta, modifiers='')

   Turn the mouse wheel by *delta* at (*x*, *y*) in *target* (see :func:`penEvent`): 120 is one notch, positive
   away from the user (in a viewer: zoom in around that point).

.. function:: getDisplayedPixel(viewer, x, y)

   Return the 8-bit ``(r, g, b, a)`` colour that the viewer displays at the canvas coordinates
   (*x*, *y*), after the display LUT.

.. function:: getOverlayInfo(viewer)

   Return the overlays that the viewer (its node script name) drew at its last redraw, in drawing order (the last
   one is on top), as a list of dictionaries with the keys ``node`` (the fully qualified name of the node),
   ``kind``, ``param`` and ``time``. ``kind`` is ``"ofx"`` for the overlay interact of a node that is an OpenFX
   effect, ``"node"`` for the overlay of a built-in node (Roto, RotoPaint, Tracker, or the OpenFX reader or writer
   inside a Read or Write node), and ``"host"`` for a handle that Natron draws for a parameter (for
   ``kOfxParamPropUseHostOverlayHandle``, a PyPlug point interact, or the Tracker's transform and corner-pin
   handles); ``param`` is the script name of the parameter of a ``"host"`` handle (the position, ``translate`` or
   ``from1`` parameter), and ``None`` for the others; ``time`` is the time at which it was drawn: the viewer's time,
   with the time changes of the nodes between the node and the viewer applied. A node draws its overlays while its
   settings panel is open, and a ``"host"`` handle only while the page of its parameter is the current page of that
   panel; the list is empty while the overlays are hidden (the *O* key). Redraw the viewer and wait first
   (``PyViewer.redraw()``, :func:`waitIdle`).

.. function:: setDialogAnswers(answers)

   Set the answers of the next modal dialogs and menus (popups), used in order. Each answer is:

   - a button name (``"yes"``, ``"no"``, ``"ok"``, ``"cancel"``, ``"save"``, ``"discard"``,
     ``"close"``, …): clicks that button of the dialog;
   - for a menu, the text of the item to trigger (without ``&``), in the menu or, if not found there, in
     its submenus (breadth first: the first match wins), or its path, the item texts separated by ``/``
     (e.g. ``"Other/Dot"``): it is selected as the user does (the item is made active and *Return* is pressed,
     which opens the submenus on the way), so that the code that runs the menu gets that item;
   - a callable, called with ``(title, text, className)`` while the window is shown: it returns one of
     the above, or ``None`` if it handled the window itself (e.g. a file dialog, through PySide's
     ``QApplication.activeModalWidget()``).

   A dialog or menu shown when the list is empty, or without such a button or item, is unexpected: it
   is closed and the test fails. Every popup is watched: a popup that is not a menu (e.g. the list of a
   Qt combo box or of a completer) can only be answered with a callable. A callable that returns
   ``None`` without closing a modal dialog leaves the test blocked until the watchdog ends it.

.. function:: getDialogLog()

   Return the modal dialogs and menus shown so far, as a list of dictionaries with the keys ``type``
   (``"dialog"`` or ``"menu"`` when answered, ``"unexpected"`` when closed), ``title``, ``text`` and
   ``answer`` (the button name or menu item, ``"handler"`` when a callable handled it, or
   ``"reject"``).

.. function:: clearDialogLog()

   Clear the list returned by :func:`getDialogLog`.

.. function:: getMessageLog()

   Return the Qt messages (``qDebug()``, ``qWarning()``...) logged by any thread since Natron started or
   since the last :func:`clearMessageLog`, as a list of strings, without their type: e.g. a test checks
   that a drag logs no warning. The messages are still printed to the terminal.

.. function:: clearMessageLog()

   Clear the list returned by :func:`getMessageLog`.

.. function:: stderrText()

   Return, as a string, what Python wrote to ``sys.stderr`` since the test started or since the last
   :func:`clearStderrText`, such as the traceback of an expression that fails when it is evaluated. What
   C++ code writes to the standard error is not included. The text is still printed to the terminal.
   ``check_no_traceback()`` of ``natrontest.py`` fails if the text has a traceback, and then clears it.
   When Natron has no ``sys.__stderr__`` (no terminal), nothing is kept: the text is empty, and
   ``check_no_traceback()`` checks nothing.

.. function:: clearStderrText()

   Clear the text returned by :func:`stderrText`.

.. function:: getWidgetPosition(target, x, y)

   Return ``(wx, wy, width, height)``: the position in the *target* widget of the target coordinates
   (*x*, *y*) (see :func:`penEvent`), e.g. a keyframe of the Curve Editor, and the size of the widget, so
   that a test can check that something is shown: it is in the widget if ``0 <= wx < width`` and
   ``0 <= wy < height``.

.. function:: getTreeItemPosition(tree, path)

   Return the centre ``(x, y)`` of the visible item at *path* (the item texts separated by ``/``, e.g.
   ``"Transform1/Translate/x"``) of the tree with that object name, in the coordinates that
   :func:`penEvent` takes for the tree. Its parents are expanded and it is scrolled into view, as the user
   does before clicking it. Raise ``ValueError`` if there is no such visible item. The rows of the Dope
   Sheet are the items of ``"DopeSheetHierarchy"``: the *y* of an item is also the *y* of its row of
   keyframes.

.. function:: getCurveEditorSelection()

   Return the selected keyframes of the Curve Editor, as a list of dictionaries with the keys ``curve``
   (the name of the curve, e.g. ``"Translate.x"``), ``time``, ``value``, ``leftTangent`` and
   ``rightTangent`` (the curve coordinates of the handles of its derivatives, which a test can drag).

.. function:: getTimelineCachedFrames(viewer='Viewer1')

   Return the frames drawn as cached (in RAM or on disk) on the timeline of the viewer, in increasing
   order.

.. function:: getDopeSheetClip(node)

   Return ``(start, end)``, the times of the left and right edges of the clip that the Dope Sheet draws for the
   node (a Read node, a time node such as TimeOffset, FrameRange or Retime, or a group; *node*: its fully
   qualified name), or ``None`` if it draws none. *end* is one frame after the last frame shown: the clip of a
   Read node of frames 1 to 10 is ``(1, 11)``.

.. function:: getPluginFlags(pluginID, majorVersion=-1)

   Return the flags of a plug-in that *Preferences > Plug-ins* edits, for the version that a new node of
   *majorVersion* gets (-1: the highest major version; an offered minor version first), as a dictionary:
   ``version`` (``"major.minor"``), ``activated`` (the *Enabled* column), ``renderScale`` (*R-S*), ``multiThreading``
   (*M-T*), ``gpu`` (for each GPU API name, e.g. ``"OpenGL"``, whether it is enabled), ``gpuSupported``
   (for each GPU API name, whether the plug-in supports it) and ``deprecated``.

.. function:: getUndoStack(target)

   Return the undo stack of a node's settings panel (*target*: the :class:`Effect<NatronEngine.Effect>`
   or its fully qualified name), which holds its parameter and overlay edits, or of a panel (*target*:
   ``"nodeGraph"`` (or ``"NodeGraph"``), ``"curveEditor"`` or ``"dopeSheetEditor"``), as a dictionary:
   ``{"index": 2, "commands": ["Drag point", "Set p1"]}``, the texts of its commands, oldest first, and the
   number of them that can be undone. :meth:`App.undo()<NatronEngine.App.undo>` and the undo groups use
   the stack of the node graph.

.. function:: requireInteractive(reason='needs the real focus or mouse')

   Skip the test (exit status 77) unless the environment variable ``NATRON_TEST_INTERACTIVE`` is ``1``.
   A test that needs the real keyboard focus or mouse (which the synthetic events of this module do not
   use) calls it first, and has the line ``# NatronGuiTest: interactive``, which gives it the ctest label
   ``gui-interactive`` (in addition to ``gui``), and ``ctest`` runs it with the real focus
   (``NATRON_TEST_NO_FOCUS=0``; set it too to run the test by hand: under the synthetic focus, the
   default in test mode, it fails). They are meant for a display that no user works on, e.g. a
   CI job under Xvfb that sets the variable, or a virtual machine; on a desktop, they only run when the
   user opts in, because they take the keyboard and mouse. The Linux job of ``.github/workflows/ci.yml``
   sets ``NATRON_TEST_INTERACTIVE=1``.

.. function:: holdQuitAfterGuiClosing(seconds, afterProjectReset=False)

   When Natron quits at the end of the test, process the events for *seconds* (at most 60) once the main window
   is closing: before the project is closed, or, if *afterProjectReset* is ``True``, after it, once its nodes are
   destroyed and right before Natron processes the remaining events. The quit itself takes a few milliseconds, and
   a timer of a panel that was armed just before it (e.g. the one that a stop of the playback arms in the viewer)
   can fire in it; the hold makes the timers fire there. ``test_exit_after_playback_stop`` and
   ``test_exit_after_playback_stop_reset`` use it to check that Natron still exits cleanly. Outside a test, or with
   0 (the default), the quit does not wait.

   At every quit of a test, held or not, each registered panel must have dropped its pointer to the main window once
   the window is closing, those in no pane (the progress panel until a render first shows it) included: a panel
   that still has it fails the test (exit status 1, whatever the test's own status, a skip included), since its
   timers would use the closing window.

.. function:: skip(reason)

   Stop the test and report it as skipped (exit status 77), e.g. when a plug-in it needs is missing.
   It raises the ``NatronGuiTest.Skip`` exception.

Coverage: Viewer, Roto/RotoPaint and Tracker
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

These tests drive the viewer with its keys, toolbar buttons, menus and fields, and the mouse, and check the viewer
state, the project and the displayed pixels (``Tests/gui``):

- ``test_viewer_channels``: R, G, B, A, Y, M, Shift+R/G/B/A, the channels menu and the alpha channel menu.
- ``test_viewer_zoom_pan``: + and -, Ctrl+1, the zoom menu, the wheel zoom around the pointer, the middle-button
  pan, F and Fit.
- ``test_viewer_gain_gamma``: the gain and gamma fields and toggle buttons, Up in a field, the display curve menu.
- ``test_viewer_wipe``: the A and B menus, the number keys and Shift+number, W, the compositing menu, the wipe
  centre drag, Shift+F, Switch Input A and B (the right-click menu).
- ``test_viewer_proxy_roi_pause``: the proxy mode (Ctrl+P, its button, Alt+1 to Alt+5, its menu), the region of
  interest (Alt+W and a drag from each corner, an edge drag past the opposite edge, Shift+W), the pause (P and its button).
- ``test_viewer_color_picker``: the info bar (bounding box, pointer position and colour), Ctrl+click and
  Ctrl+Shift+drag colour picking.
- ``test_viewer_frame_stepping``: the frame, increment and keyframe keys and buttons, the current frame field, the
  playback in and out points, playback forward and backward (L, J) and stop (K), the frames it shows, its loop at
  the in and out points and the Bounce mode, a keyframe seek and parameter changes during a playback.
- ``test_viewer_display_options``: the checkerboard, clip to format (its button and Shift+C).
- ``test_viewer_overlay_info``: the overlays of the nodes whose settings panel is open, hidden parameters, O.
- ``test_overlay_focus``: the keyboard focus of the OpenFX interacts: GainFocus before any pen or key action, from
  the hover, a click or a key, LoseFocus when the focus goes (after the pen up of a drag, once a dialog is gone), with
  two viewers, a deactivated window and a deleted viewer; no pen motion and no passed key without the focus; the pen
  up at the last pen position of a drag whose release a dialog took, or that its viewer's deletion ended.
- ``test_overlay_builtin_hover``: Natron's own overlays (Roto) keep the pen motions of the hover while a text field
  has the focus.
- ``test_keys_inactive_window`` (interactive, X11): no key reaches Natron while another application's window has
  the focus, also with the mouse over the viewer.
- ``test_viewer_layer_full_frame``: the layer menu (a layer of a Shuffle, then the colour layer again), and Full
  Frame: zoomed in, the viewer renders what it shows, with Full Frame the rest of the image, which a pan then shows
  without rendering again (without Full Frame, the same pan renders).
- ``test_viewer_return_key`` (interactive): Return swaps the inputs A and B while the viewer has the keyboard
  focus.
- ``test_roto_shapes``: a Bezier drawn point by point and closed, a point drag, select all and delete, the ellipse
  and the rectangle, each with undo and redo, and the rendered shapes.
- ``test_roto_points``: the tangents of a point made by a drag, the Add, Remove, Cusp and Smooth Points tools, with
  undo and redo.
- ``test_rotopaint_strokes``: a brush stroke (its points and paint), Pencil points and the eraser, with undo and
  redo.
- ``test_rotopaint_smear``: a Smear stroke across an edge, which drags the dark side into the bright one.
- ``test_roto_shape_modifiers``: the Ellipse and Rectangle tools with Ctrl (from the centre), Shift (a circle or
  a square) and both, the keys held during the drag, each shape with undo and redo.
- ``test_roto_feather``: the Feather parameter of the selected shape, a feather point dragged with the Select
  Feather Points tool (Q), Remove Feather (Shift+E), each with undo and redo and the rendered soft edge.
- ``test_roto_shape_keyframes``: the keyframe of a new shape, the keyframes added (with auto-keying) by a drag, a
  transform, Add Points and Smooth Points at another frame, and the interpolation between them, the keyframes on
  the timeline, the Add Keyframe and Remove Keyframe buttons of the viewer, the Remove keyframe and Clear animation
  buttons of the Roto panel, the deletion of the shape's keyframes in the Curve Editor and their paste onto
  themselves, each with undo and redo and the rendered shape of each frame.
- ``test_roto_tangent_feather_keyframes``: a tangent drag and a feather-bar drag at a frame without a keyframe, with
  auto-keying: the keyframe each adds, and its undo (the points, tangents and feather points of that frame, and no
  keyframe there) and redo.
- ``test_rotopaint_clone``: the Clone tool (C), the clone offset set by a drag with Ctrl held, a stroke that
  paints the source there, with undo and redo.
- ``test_tracker_track_point``: a track added with Add Track (undo and redo) and tracked to the next frame (C).
- ``test_tracker_transform_handles``: the Tracker's transform and corner-pin handles, each drag one undo step and a
  user edit for ``onParamChanged``.

``test_viewer_return_key`` needs the real keyboard focus (Return swaps A and B only while the viewer has it, which
synthetic events don't give): it is an interactive test (see :func:`requireInteractive`), which the Linux CI job
runs.

Coverage: Curve Editor, Dope Sheet, timeline and undo stacks
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The functional tests of the animation panels, in ``Tests/gui/``, and what they drive (the suite grows panel by
panel; the ``*_regressions.py`` files hold the regression tests of fixed bugs, one check per bug):

- Curve Editor: ``test_curve_editor_keys.py`` (rows, Frame All, selecting, moving, scaling, deleting and adding
  keyframes), ``test_curve_editor_interpolation.py`` (the interpolation keys and menu, the derivatives),
  ``test_curve_editor_curves.py`` (the shown curves, copy and paste, expressions as curves and the expression
  field), ``test_curve_editor_predefined.py`` (Negate, Reverse, Loop), ``test_curve_editor_key_dialog_ascii.py``
  (the fields of a keyframe and of a derivative, export and import of ASCII files);
  ``test_curve_editor_regressions.py``.
- Dope Sheet: ``test_dope_sheet_keys.py`` (rows, moving, scaling, deleting, copying and adding keyframes, the
  interpolation keys), ``test_dope_sheet_clips.py`` (the clips of Read, TimeOffset, FrameRange and Retime nodes),
  ``test_dope_sheet_sync.py`` (with the Curve Editor and the timeline); ``test_dope_sheet_regressions.py``.
- Timeline: ``test_timeline.py`` (the current frame, the playback range and its in and out points, the
  cached-frames line), ``test_timeline_range_zoom.py`` (the playback range and the project's frame range, saved with
  the project; zoom and pan).
- The undo stacks of the panels: ``test_undo_stack.py``.
