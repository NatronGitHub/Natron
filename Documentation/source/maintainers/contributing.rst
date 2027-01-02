.. _maint-contributing:

Contributing and Workflow
=========================

This chapter covers the mechanics of getting a change accepted and of building
this manual.

Coordination and communication
------------------------------

Development is coordinated through the `GitHub issue tracker
<https://github.com/NatronGitHub/Natron/issues>`_ and discussed on the
`pixls.us Natron forum <https://discuss.pixls.us/c/software/natron>`_ and the
project Discord. Natron is actively "looking for developers and maintainers"; if
you intend to work on something substantial, open or comment on an issue first so
effort is not duplicated.

Branches
--------

Fork the repository, make your change on a topic branch, and open a pull
request against **RB-2.6**, the current release branch, where the bug fixes
and the new features of Natron 2.x go. ``master`` holds older development work
(last updated in 2021): don't open pull requests against it. Follow the
pull-request template (``.github/PULL_REQUEST_TEMPLATE.md``) and reference the
issue(s) your change addresses.

The rules that send a change to another branch are in the guidelines'
:ref:`maint-guidelines-branches`: RB-2.6 builds with Qt 5 and Qt 6 and must
keep Qt 5 working exactly as before; RB-2.7, the Qt 6 branch, takes pull
requests only for the Qt 6 work that can't keep Qt 5 working; RB-2.8 will
drop Qt 5. You don't need to open the same pull request twice: open it on
RB-2.6 only, and the maintainers forward-merge RB-2.6 into RB-2.7, as
described below.

.. _maint-forward-merge:

Forward-merging RB-2.6 into RB-2.7
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The ``.github/workflows/forward_merge.yml`` workflow runs on every push
to RB-2.6 (and to RB-2.7, or by hand). It keeps one pull request open, "Merge
RB-2.6 into RB-2.7", whose head branch is RB-2.6 itself, so GitHub updates it
with every push. The workflow never pushes anything. Maintainers handle that
pull request as follows:

- Check that the Tests run passes. A pull request opened by a workflow doesn't
  start Tests by itself the first time: close and reopen it.
- Merge it with a **merge commit**, never squash or rebase, so that the next
  forward merge only brings the new commits.
- Then revert or adapt the Qt 5-only changes to Natron itself (PySide2 code,
  Qt 5 workarounds) in a follow-up commit or pull request on RB-2.7. The SDK
  definitions (the MacPorts overlay, its ``aqua/qt5`` ports included, the
  Linux SDK scripts, the Windows package repository, ``tools/sdk-pins.txt``)
  stay as they are: RB-2.6 and RB-2.7 keep them identical.
- If the two branches conflict, the workflow opens an issue, "Forward-merge of
  RB-2.6 into RB-2.7 has conflicts", with the commands to run. Resolve the
  conflicts on a separate branch, ``merge-RB-2.6-into-RB-2.7``, made from
  RB-2.7, keeping RB-2.7's Qt 6 code. Open a pull request from that branch to
  RB-2.7 and merge it with a merge commit. Don't use GitHub's "Resolve
  conflicts" button: it would merge RB-2.7 into the head branch, RB-2.6. The
  workflow closes the issue once RB-2.7 contains RB-2.6 or the conflicts are
  gone.

When a pull request mixes Qt 5-specific changes, Qt 6 work that can't keep
Qt 5 working and other changes, split it along the same lines, so that each
part can be merged, forward-merged and tested on both Qt versions on its own.
(Related fixes in the same area are otherwise grouped into one pull request,
one commit per issue: see :doc:`guidelines`.)

Code style
----------

Style is enforced automatically by **astyle** through the pre-commit hook, as
described in :ref:`maint-building`. Install the hook, and if it rejects a
commit, re-format the file with ``.git-hooks/pre-commit --fix`` and re-stage.
Pull requests that do not match the style can still be merged after a
maintainer reformats them, but you save everyone time by formatting first.
Beyond formatting, match the surrounding code: the idioms in
:ref:`maint-design` (namespace macros, ``Fwd`` typedefs, PIMPL, the ``…I``
interfaces, ``shared_ptr`` ownership rules) are conventions, not suggestions.

.. _maint-tests:

Tests
-----

The ``Tests`` module (Google Test, about a hundred ``Tests/*_Test.cpp`` files)
covers the engine (curves, LUTs, images, caches, hashing, knobs and
expressions, rendering and its threads, tracking, projects, the Python API)
and the OpenFX host (one ``Ofx*_Test.cpp`` per area). Before every push, build
locally and run the tests that cover your change (``ctest -R`` or
``--gtest_filter``); the CI runs the whole suite (see :doc:`github-builds`). GUI
behaviour can be tested by a GUI test script in ``Tests/gui/``, run by ``Natron --test``
(see :ref:`guiTests` and :ref:`maint-gui-tests`; ``ctest -L gui`` runs them); when a bug can't be tested
automatically, describe your manual test steps in the pull request.

This describes the current layout. The test rules, including the regression test that
every bug fix needs, the ``Tests/functional/`` and ``Tests/regression/`` layout (which
doesn't exist yet: today all tests are in ``Tests/`` and ``Tests/gui/``), how a test is
documented, and when one may be removed or fused, are in :doc:`guidelines`, "Tests".

Before writing a helper in a test, look in the shared ones: ``Tests/TestUtils.h``
(skipping a test or a part of it, the plug-ins it needs, creating nodes, destroying
them and resetting the project when the test ends, a small project format, reading and
writing files, a deadlock watchdog, a joining thread, OpenGL rendering) and
``Tests/OfxTestPlugin.h`` (the test plug-ins: whether they are loaded, their counters,
rendering a frame or a sequence).

Two changes deserve special care because they can silently break users:

- **Serialization** (``*Serialization.h``): version every change and keep a
  read path for old projects (see :ref:`maint-design`).
- **The Python API** (``Py*`` classes and typesystems): keep it backward
  compatible (see :ref:`maint-python`).

.. _maint-gui-tests:

GUI and headless tests of the sources
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The Developers Guide chapter :ref:`guiTesting` explains, for anyone who tests a script, a PyPlug or
a plug-in, how a script drives Natron's user interface, the test mode (:option:`--test`) and the
``NatronGuiTest`` module. This section is about the tests of Natron's own sources: how CTest registers
them, how the CI runs them, and which tests cover which panel.

The GUI smoke test
^^^^^^^^^^^^^^^^^^

GUI behavior can also be tested by a Python script run by the Natron GUI with
``--no-dialogs``: the script builds a graph, checks the result, saves screenshots
of Natron's own widgets (``GuiApp.saveScreenshot()``, never a screen capture) and
exits with ``natron.quit(status)``. The Developers Guide chapter :ref:`guiTesting` has a
complete example. ``Tests/gui/run_gui_smoke_test.py`` is the smoke test of the
sources, a longer version of that example: it also checks that the screenshots are not
black, that quitting with ``natron.quit()`` or by closing the main window does not
block on "Save changes?" and leaves no auto-save behind, and that a script can also quit
with ``QApplication.quit()``. CTest runs it as *GuiSmokeTest*::

    cd build
    OFX_PLUGIN_PATH=/path/to/Plugins OCIO=/path/to/config.ocio ctest -R GuiSmokeTest -V
    # or, keeping the screenshots:
    python3 ../Tests/gui/run_gui_smoke_test.py App/Natron.app/Contents/MacOS/Natron --keep

It is skipped (exit status 77) without a display, in CI unless
``NATRON_GUI_TESTS=1`` is set, or without the openfx-io and openfx-misc
plug-ins. It opens Natron windows (without taking the focus): run GUI tests one at
a time. A crash at exit with some plug-ins only prints a warning, unless
``--strict-exit`` is given. ``--debugger``
runs Natron under lldb with ``Tests/gui/natron-lldb.sh``, and ``NATRON_TEST_WRAPPER`` gives another
command to run Natron with (e.g. ``valgrind -q``). Under lldb, a crash prints the backtraces
of all threads and exits with status 139, without the macOS crash dialog. The same
script can run ``NatronRenderer``, ``natron-python`` or ``Tests``
(``Tests/gui/natron-lldb.sh -o backtrace.txt build/Renderer/NatronRenderer -t script.py``
also writes the backtrace to a file). It passes SIGTERM and SIGINT to the program, and
kills the program when it is itself interrupted (TERM, INT or HUP, e.g. by
``timeout -s TERM``). ``NATRON_LLDB_STDIN`` gives the program's input (``/dev/null`` by
default), ``NATRON_LLDB_ENV="NAME=value ..."`` sets environment variables that macOS
strips from lldb's own (``DYLD_*``), and ``NATRON_LLDB_PASSTHROUGH=1`` keeps the caller's
standard input and outputs for the program; the script's header has the details.

CTest registration and the CI
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

The in-tree tests are in ``Tests/gui/`` (``test_*.py``, with the helpers of ``natrontest.py``).
CMake registers each one as a ``ctest`` test named ``gui.<name>`` with the ``gui`` label:
``ctest -L gui`` runs only the GUI tests, and ``ctest -LE gui`` all the other tests. They need a
display and OpenGL: without them (e.g. on Linux without ``DISPLAY``: run them under ``xvfb-run``),
they are reported as skipped. In CI (``CI`` set), they only run where the job sets
``NATRON_GUI_TESTS=1``, and are skipped otherwise: the Linux and macOS jobs of
``.github/workflows/ci.yml`` set it; the Linux job runs them under ``xvfb-run`` with the openbox
window manager, the macOS job in the runner's login session (they are skipped if there is no OpenGL
context). The Linux job's screen is 1280x1024; the macOS runner's is 1024x768 at a device pixel ratio of 1, where
the viewer and the node graph of the default layout are small. Run a new GUI test at both sizes
(``xvfb-run -a -s "-screen 0 1024x768x24"``); "Writing a test" in :doc:`../devel/guitesting` says when a test
gives its pane room. Configure with ``-DNATRON_BUILD_GUI_TESTS=OFF`` (a CMake option, unlike the environment
variable ``NATRON_GUI_TESTS``) not to register them. Their caches go to the build tree
(:option:`--cache-dir`). The plug-ins of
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

ctest gives each GUI test script 180 seconds; a script that needs longer has the line
``# NatronGuiTest: timeout <seconds>`` (60 or more), with the reason next to it, which sets both
timeouts (Natron's ``NATRON_TEST_TIMEOUT`` 30 seconds before ctest's). A script that needs an
environment variable has the line ``# NatronGuiTest: env <NAME>=<value>``, one per variable, which
ctest sets for it: the value is taken literally (no quotes, no variable expansion) and can't contain
``;``. ctest reports a crash as a failure.

A test that needs the real keyboard focus or mouse calls
:func:`NatronGuiTest.requireInteractive` and has the line ``# NatronGuiTest: interactive``, which gives
it the ctest label ``gui-interactive`` (in addition to ``gui``); ``ctest`` runs it with the real focus
(``NATRON_TEST_NO_FOCUS=0``). The Linux and macOS jobs of ``.github/workflows/ci.yml`` set
``NATRON_TEST_INTERACTIVE=1``, so that they run there.

Floating-point exceptions in debug builds
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

In debug builds only, ``Natron`` and ``NatronRenderer`` trap floating point exceptions (e.g. a division
by zero). With the environment variable ``NATRON_NO_FP_TRAPS`` set to ``1``,
they don't, in any thread, and print a warning at startup. They also stop trapping them, with a
warning, when the OpenGL renderer is Mesa's llvmpipe (its ``GL_RENDERER`` string), whose threads inherit the
trapping and whose shaders raise exceptions: when llvmpipe is one of the renderers used for OpenGL rendering, when
the machine lists no hardware renderer, or when the viewer's renderer is llvmpipe. Real GPUs keep the trapping, even
when Mesa lists llvmpipe next to them. The test mode sets ``NATRON_NO_FP_TRAPS`` for its child
processes, and so do the Python test drivers (``natron_env()`` in ``Tests/gui/natronrunner.py``),
except for a few checks that pass the caller's value through (e.g. the prompt check of
*RendererQuitTest*).

The test mode (:option:`--test`) doesn't trap them either, in debug builds: the OpenGL driver's threads
(e.g. Mesa llvmpipe's, under Xvfb) inherit the trapping, and their shaders raise exceptions.

The tests and their helpers
^^^^^^^^^^^^^^^^^^^^^^^^^^^

The tests of the panes and windows use the helpers of ``Tests/gui/natronpanes.py``: the panes and their
tabs, the header buttons and the menu of a pane (``pane_menu(name, "Split vertical")``), tab drags,
the menu bar, a file dialog answer that types a path, and the description of the layout.

The functional tests of the main panels:

- Node Graph: ``test_graph_create_connect.py`` (the *Tab* dialog, connecting and disconnecting arrows),
  ``test_graph_select_edit.py`` (selection, moves, rename, disable, delete, rearrange),
  ``test_graph_copy_paste.py`` (copy, cut, paste, duplicate, clone, declone),
  ``test_graph_group_backdrop_view.py`` (group and ungroup, backdrops, framing, the navigator),
  ``test_graph_insert_extract.py`` (dropping a node onto an arrow, extract, *Ctrl+click*, *Ctrl+F*, *Shift+X*),
  ``test_graph_replace_node.py`` (*Replace With...*),
  ``test_graph_read_from_write.py`` (*Create Read Nodes from Write Nodes*);
- Properties panel: ``test_param_edit.py`` (each parameter type, folding groups, pages),
  ``test_param_animate_link_expr.py`` (keys, links, expressions, reset from the right-click menu),
  ``test_param_field_commit.py`` (what leaving a numeric field commits, also when it shows an expression),
  ``test_param_field_undo.py`` (*Ctrl+Z* and the redo keys while typing in a field and after *Return*),
  ``test_param_field_text.py`` (what leaving a multi-line text field commits),
  ``test_param_drag_link.py`` (*Ctrl+drag* and *Ctrl+Shift+drag* links), ``test_properties_bin.py``
  (several panels and the buttons of their header), ``test_hover_focus_committed_field.py`` (a field keeps the
  keyboard focus until Return, then the viewer under the mouse gets it, unless a modal dialog shows; also after a
  dialog, another window or its right-click menu took the focus and gave it back, while a field that only the mouse
  over it focused still gives the focus to the viewer after its right-click menu;
  ``test_hover_focus_committed_field_real_focus.py``, interactive, runs it with the real focus),
  ``test_param_interact_aspect.py`` (the size and aspect ratio of an OpenFX parameter interact),
  ``test_parametric_background_time.py`` (the parameter interacts and the background interact of a parametric
  parameter are drawn at the current frame, and again when it changes),
  ``test_interact_swap_buffers.py`` (an interact that swaps the buffers in its Draw action, in the viewer and in the
  curve widget of a parametric parameter, is not drawn again and again; a swap outside a paint redraws),
  ``test_field_increment.py`` (the step of the numeric fields when it doesn't depend on the cursor position:
  the plug-in's increment, in pixels for a normalised parameter, and tenths of it with *Control*),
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
  handles of the Curve Editor, the text of the tables, the curves of the parametric parameters and of the Curve
  Editor, also when selected, new backdrops; and, in both themes, the selected, highlighted and rendering links;
  the Start from Dark and Start from Light buttons),
  ``test_theme_contrast.py`` (in both themes, the contrast of the text of the main window, its menus, panels and
  dialogs with its background, measured on the rendered pixels with ``natroncontrast.py``, after a theme change too),
  ``test_about_window_theme.py`` (the text and links of every page of the About window, opened after a theme change
  or shown during one);
- Viewer, Roto/RotoPaint and Tracker: the tests listed in `Coverage: Viewer, Roto/RotoPaint and Tracker`_ below.
  They use the helpers of ``natrontest.py`` for the named controls of the viewer: ``find_widget()``,
  ``click_widget()``, ``choose()`` (an item of a menu button), ``menu_items()`` and ``type_in_field()``.

Coverage: Viewer, Roto/RotoPaint and Tracker
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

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
- ``test_viewer_button_state``: the keys of the pause, clip to format, region of interest and playback buttons after a
  press on the button released outside it, and clicks on clip to format and full frame after a script changed them.
- ``test_viewer_color_picker``: the info bar (bounding box, pointer position and colour), Ctrl+click and
  Ctrl+Shift+drag colour picking.
- ``test_viewer_pick_input_color``: Ctrl+Alt+click and Ctrl+Alt+Shift+drag, which pick the colour of the input of the
  viewed node: a Grade (also into its own white point), a Dot after it, the disabled Grade, a Merge, a Group, a Viewer
  inside a Group, an input that only renders at full scale, a pixel aspect ratio of 2, a node without input, and a wipe.
- ``test_viewer_pick_displayed_pixel``: the information bar and the pickers give the pixel displayed under the pointer
  at 50 %, 100 % and 400 %, with a pixel aspect ratio of 2, and with synchronized viewers of different heights, also
  after a render; a rectangle averages the pixels displayed inside it.
- ``test_viewer_pick_input_gil``: Ctrl+Alt+click from a script, while a render of the picked node evaluates an expression.
- ``test_viewer_synchronized_pick``: the colour pickers with synchronized viewers: each viewer shows the colour of its
  image, the colour parameter gets that of the viewer clicked.
- ``test_viewer_pick_curve_color``: the picked colour that a parameter interact is drawn with (as the curves of
  ColorLookup), which is that of the input A, without a wipe, with one, and once it is turned off.
- ``test_viewer_frame_stepping``: the frame, increment and keyframe keys and buttons, the current frame field, the
  playback in and out points, playback forward and backward (L, J) and stop (K), the frames it shows, its loop at
  the in and out points and the Bounce mode, a keyframe seek and parameter changes during a playback.
- ``test_viewer_cached_frame_during_render``: a seek to a frame in the cache while another one renders: the late frame
  doesn't replace the current one. A render that fails: the next ones are not aborted, and a newer frame stays displayed.
- ``test_viewer_display_options``: the checkerboard, clip to format (its button and Shift+C).
- ``test_viewer_overlay_info``: the overlays of the nodes whose settings panel is open, hidden parameters, O.
- ``test_overlay_focus``: the keyboard focus of the OpenFX interacts: GainFocus before any pen or key action, from
  the hover, a click or a key, LoseFocus when the focus goes (after the pen up of a drag, once a dialog is gone), with
  two viewers, a deactivated window and a deleted viewer; no pen motion and no passed key without the focus; the pen
  up at the last pen position of a drag whose release a dialog took, or that its viewer's deletion ended.
  ``test_overlay_focus_real_focus`` (interactive) runs it with the real focus, without its window-switch steps.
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
- ``test_rotopaint_neat_after_preview``: the pen-up of a stroke during which the viewer pans shows the whole view, also
  when a preview of the stroke is displayed just before.
- ``test_rotopaint_smear``: a Smear stroke across an edge, which drags the dark side into the bright one.
- ``test_roto_shape_modifiers``: the Ellipse and Rectangle tools with Ctrl (from the centre), Shift (a circle or
  a square) and both, the keys held during the drag, each shape with undo and redo.
- ``test_roto_feather``: the Feather parameter of the selected shape, a feather point dragged with the Select
  Feather Points tool (Q), Remove Feather (Shift+E), each with undo and redo and the rendered soft edge.
- ``test_roto_reverse_feather``: Reverse Selected Item(s) Feather, in the right-click menu of a shape with two
  keyframes: the feather points on the other side of the shape at each frame, with undo and redo and the rendered
  soft edge.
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
synthetic events don't give): it is an interactive test (see :func:`NatronGuiTest.requireInteractive`), which the Linux CI job
runs.

Coverage: Curve Editor, Dope Sheet, timeline and undo stacks
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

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

Caches of the test runs
~~~~~~~~~~~~~~~~~~~~~~~

The tests never use the user's disk caches, because the OpenFX plug-in cache
(``<disk cache>/OFXLoadCache/OFXCache_<version>.xml``) has the same name for every build of a
version: two test runs at the same time would rewrite each other's.

- ``Tests`` keeps ``NATRON_DISK_CACHE_PATH`` if it is set. Otherwise, it uses
  ``NATRON_TESTS_CACHE_DIR``, which ``ctest`` sets to ``<build>/Tests/tests-cache`` for
  both *Tests* and *TestsOfxCache* (*TestsOfxCacheCorrupt* copies it, never at the same time
  as *TestsOfxCache*), and to a directory of its own for every other entry that runs
  ``Tests``. Without either variable (``Tests`` run by hand), it uses a temporary directory,
  removed at exit.
- *TestsOfxCache* runs ``Tests`` with ``NATRON_TESTS_KEEP_OFX_CACHE=1``: it reads the OFX
  plug-in cache that the previous *Tests* run wrote, instead of scanning the plug-ins. By
  hand, set ``NATRON_DISK_CACHE_PATH`` or ``NATRON_TESTS_CACHE_DIR`` to the same directory
  for both runs, since a temporary directory would be empty.
- ``Tests`` also enables Qt's test mode (``QStandardPaths::setTestModeEnabled()``): the
  auto-saves that the tests write go to ``~/.qttest/...``, not to the user's ``Autosaves``
  directory (on Linux, the native ``QSettings`` also go to ``~/.qttest/config``).
- The GUI tests (``gui.*``) and the headless tests (``headless.*``) use a cache directory of the build tree,
  and the driver scripts of ``Tests/gui`` (``run_*.py``) a temporary one, removed at the end,
  unless ``NATRON_DISK_CACHE_PATH`` is set.
- Every test gives its cache directory with ``--cache-dir`` (``Tests`` in ``wmain.cpp``, the drivers through
  ``natronrunner.with_cache_dir()``). A GUI test run by hand (``Natron --test``) without ``--cache-dir``
  or ``NATRON_DISK_CACHE_PATH`` uses a folder of its own, in the temporary settings directory of the run,
  removed when it exits, never the user's caches. The OpenCL program binaries are in that folder too.
  Outside of the default folder, Natron keeps the cache version in the folder: a test run never writes it
  to the user's preferences, where it would make an installed Natron of another cache version clear its
  disk caches.

So ``ctest -j`` can run them in parallel, next to other test runs or a running Natron: the
CI jobs do, on every OS. Only two ``ctest`` runs in the same build tree at the same time
share ``<build>/Tests/tests-cache``.

OSMesa renders
~~~~~~~~~~~~~~

``ShadertoyOSMesaTest.*`` (``Tests/ShadertoyOSMesa_Test.cpp``) renders fixed shaders with
openfx-misc's Shadertoy on the CPU, through OSMesa (llvmpipe, and softpipe if it can be
selected), and compares them with ``Tests/data/osmesa/*.pfm`` (largest difference 0.001). This
is what tests an OSMesa, Mesa or LLVM upgrade of the packages. The tests are skipped without
Shadertoy or with a Shadertoy built without OSMesa, and fail instead with
``NATRON_TESTS_REQUIRE_OSMESA=1``, which ``tools/jenkins/common.sh`` sets for the release
builds, and ``ci.yml`` for its Linux and Windows jobs, whose ``natron_testing`` openfx-misc
has the OSMesa Shadertoy. After an intended change of the renders (never to hide an OSMesa
regression), write new ones with
``NATRON_TESTS_OSMESA_OUTPUT_DIR=<dir> Tests --gtest_filter='ShadertoyOSMesaTest.*'``, look at
them, and copy them to ``Tests/data/osmesa/``.

.. _maint-debugging:

Debugging and profiling
-----------------------

The tools for diagnosing a Natron bug are spread across the code base; this is
the consolidated list:

- **Debug build.** Build with ``-DCMAKE_BUILD_TYPE=Debug``. This defines ``DEBUG`` and
  enables **floating-point exception trapping** at startup
  (``Global/FloatingPointExceptions.h``), so a stray ``NaN`` or division by
  zero aborts at the source instead of silently polluting the image pipeline.
- **AddressSanitizer.** Configure with
  ``-DCMAKE_C_FLAGS="-fsanitize=address -fno-omit-frame-pointer"``,
  ``-DCMAKE_CXX_FLAGS="-fsanitize=address -fno-omit-frame-pointer"`` and
  ``-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address``
  (or ``-DNATRON_SANITIZE=address``) — the fastest way into
  use-after-free and destruction-order bugs such as crashes when a project is
  closed, or opened and closed repeatedly.
- **Thread sanitizer / stuck-thread backtraces.** For data races, configure
  with ``-DNATRON_SANITIZE=thread`` and run the tests as the weekly
  ThreadSanitizer job does (see :doc:`github-builds`), on Linux:
  ``TSAN_OPTIONS="suppressions=<source>/Tests/tsan.supp
  ignore_noninstrumented_modules=1 allocator_may_return_null=1"
  OFX_PLUGIN_PATH=<plug-ins> OCIO=<config.ocio> setarch -R Tests/Tests
  --gtest_filter=...``. Such a build doesn't detect lock-order inversions of
  Qt's mutexes. For deadlocks and stalls, attach a debugger and dump all
  thread backtraces (see :ref:`maint-debugging-leads`).
- **Headless reproduction.** Reproduce render bugs with ``NatronRenderer`` (no
  GUI) to isolate engine issues from GUI ones and to run under sanitizers
  cleanly.
- **Render statistics.** ``RenderStats`` (surfaced in the GUI's
  ``RenderStatsDialog``) reports per-node render times and cache hits/misses —
  use it to find where a slow or repeated render is spent.
- **Logging.** Route diagnostics through ``Engine/Log`` (visible in the GUI
  ``LogWindow``) rather than raw ``std::cout`` so they appear in user bug
  reports (see :ref:`maint-subsystems`).
- **Crashes in the field.** Natron 2.6 has no crash reporter, so ask reporters
  for a backtrace (debugger or system crash log); see the crash-reporting notes
  in :ref:`maint-subsystems`.

.. _maint-debugging-leads:

Where to start on crashes and stalls
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The most serious reports are of three kinds, each with its own places in the
code to look at first. These are starting points, not known causes.

**Crashes at startup, and OpenGL.** A crash before the main window appears
is often in OpenGL. Natron checks OpenGL twice before it creates the first
window: the renderers that plug-ins render with, listed once by
``GPUContextPool::probe()`` (from ``AppManagerPrivate::probeOpenGLRendering()``,
before the plug-in scan, on openfx HostSupport's OpenGL backends), and the
viewer's OpenGL, in a context of Qt's
(``GuiApplicationManager::initializeQApp()``). A failed check disables
OpenGL rendering, or the viewer's OpenGL, with a message instead of aborting,
so a crash there is in the code of the check or inside the graphics driver
that it loads. With a Mesa driver on Linux, run Natron with Mesa's software
renderer (``LIBGL_ALWAYS_SOFTWARE=1``) to tell the two apart: if the crash
goes away, look at the driver, and if it doesn't, at what the checks use
without testing it first. The variable is Mesa's and changes nothing with
another vendor's driver. Without ``NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1``,
the probe rejects software renderers, so plug-ins don't render with OpenGL
in that test: set it too to run the probe's own code with the software
renderer.

**Renders that stall with the CPU near zero.** A render that stops with
the CPU idle is waiting, not busy: a deadlock or a lost wake-up. Dump the
backtraces of all its threads and check the threads that wait against the
lock order of :ref:`maint-threading`. Three places are worth checking
together:

- the scheduler threads, ``OutputSchedulerThread`` and
  ``GenericSchedulerThread`` (the queue of render tasks and its condition
  variables), and ``AbortableRenderInfo``;
- the locking of cache entries, ``CacheEntry`` and ``ImageLocker``, where a
  thread can wait for an entry that never becomes ready;
- the wait for an image that another thread is rendering
  (``waitForImageBeingRenderedElsewhere``, in the worked trace of
  :ref:`maint-rendering`), where a thread can wait for a tile that is never
  finished.

The stalls found so far followed four patterns: a render thread that waited
for its own tiles (with several parallel renders, two such threads waited for
each other forever); a race in the reference count of the images being
rendered that left tiles marked as being rendered forever; a wait on a
condition variable without a predicate, which missed a notification sent
just before it started waiting (a lost wake-up, in
``OutputSchedulerThread``'s wait on its buffer); and a writer that needs its
frames in order (WriteFFmpeg), whose render of a frame waited for the
previous frame while it kept a read lock on a cached input image that the
previous frame had to render into.
Reproduce headless with ``NatronRenderer``, under ThreadSanitizer or with a
backtrace of the stuck threads. The *Render soak* workflow
(``render_soak.yml``, see :doc:`github-builds`) renders for hours and saves
the backtraces of all the threads of a render that stops making progress.

**Crashes when a project is closed, or opened and closed repeatedly.**
These are lifecycle bugs. Suspect the order of destruction in the
``shared_ptr`` graph (a ``weak_ptr`` that should be a strong reference
during teardown, or the reverse), Engine objects that call a GUI object
through the ``…I`` interfaces (``NodeGuiI`` and the others) after it is
destroyed, and GUI objects that outlive the Engine objects they show. Start
with an AddressSanitizer build (see above). A crash while a Read or
Write node is created, or when its file dialog is closed, is a different
kind: it happens while the plug-in is described, in OpenColorIO's config
loading, and points to the libraries of the package. A bundled library that
exports C++ standard library symbols (the Boost.Serialization library of
the 2.5 Linux packages did) makes OpenColorIO call them
in place of its own, and an ABI mismatch between the two then aborts in
``free()``.

.. _maint-changelog:

CHANGELOG
---------

Pull requests don't edit ``CHANGELOG.md``: when several pull requests added
their lines to it, every one of them conflicted with the others. Instead, the
description of each pull request ends with a ``### CHANGELOG`` section that
holds its lines, each under the heading of ``CHANGELOG.md`` it belongs to
(for 2.6.0: ``New features``, ``Known issues``, ``Changes``, ``Plugins``),
written either as ``Changes:`` or as ``#### Changes``. A pull request that
users won't notice (refactoring, tests, CI, documentation only) says
``none``, which a reason may follow (``none (tests only)``, or ``none: tests
only`` on a line without a bullet). ``Fixes #N`` lines go before the
section, not inside it::

    ### CHANGELOG

    Changes:
    - Viewer: autocontrast works in the Matte display mode. #NNNN

``tools/utils/collect-changelog.py`` (see below) also reads these formats,
which the plug-in repositories use:

- ``*`` instead of ``-`` before a line. A ``-`` or ``*`` line indented more
  than the one above it continues it, and one indented the same or less is a
  new line; another indented line continues the line above it.
- ``### Changes``, ``**Changes**`` or ``**Changes:**`` as a heading. The first
  two only work with the headings above and the names below: another ``###``
  heading (e.g. ``### Tests``) ends the section, as any ``#`` or ``##`` heading
  does, and another bold line is reported as a line that can't be parsed.
- ``Changed``, ``Fixed``, ``Fixes``, ``Bug fixes``, ``Behaviour changes`` and
  ``Behavior changes`` for ``Changes``, ``Added`` for ``New features``, and
  ``Plug-ins`` for ``Plugins``. Upper and lower case are the same.

Start each line with the component it is about (``Python:``, ``Viewer:``,
``Node graph:``, ``Roto/RotoPaint:``, ``Tracker:``, ``OpenFX:``,
``Read/Write:``, ``Preferences:``, ``Build/packaging:``; a plug-in name under
``Plugins``), and write it for users: what they see, not how the code changed.
A line without a ``#NNN`` reference gets the number of its pull request. The
plug-in repositories' pull requests (openfx-io, openfx-misc, openfx-arena,
openfx-gmic) carry the same section, with ``Plugins:`` lines such as
``- ReadFFmpeg: ... (openfx-io#NNN)``; their lines under ``Changes`` or
``New features`` (or an alias, such as ``Fixed`` or ``Added``) go to
``Plugins`` too, and only their ``Known issues`` lines stay under that
heading. In them, a bare ``#NNN`` is an issue of
that repository and becomes ``openfx-io#NNN``: write a Natron reference as
``Natron#NNN``. openfx-gmic's ``CHANGELOG.md`` and openfx-arena's
``ChangeLog.md`` are updated from these lines when a pre-release is tagged;
pull requests don't edit them. Pull requests opened against
RB-2.7 only (Qt 6 work) are not collected: the script reads RB-2.6.

``tools/utils/collect-changelog.py`` collects the lines of the pull requests
merged since the last collection into ``CHANGELOG.md``, in one commit, every
week and always before a pre-release tag. The recurring task is the open
issue labelled ``changelog``. Before you start:

- The previous collection pull request must be merged: otherwise the new run
  collects the same pull requests again, and the two pull requests conflict.
- After a release, add the section of the next version (``## Version x.y.z``
  with its ``###`` headings) at the top first: the script always writes to,
  and regroups, the topmost version.

The procedure, from an up-to-date RB-2.6 checkout with ``gh`` authenticated:

1. ``git fetch origin && git switch -c changelog-collect-$(date +%F)
   origin/RB-2.6``.
2. Run the script without ``--write`` or ``--commit`` (a dry run, which prints
   the diff)::

       tools/utils/collect-changelog.py --extra-repo NatronGitHub/openfx-io \
           --extra-repo NatronGitHub/openfx-misc \
           --extra-repo NatronGitHub/openfx-arena \
           --extra-repo NatronGitHub/openfx-gmic

   The first run needs ``--since 7225f4239``, the merge commit that started
   this process ("CHANGELOG lines live in PR descriptions"); the later runs start where the last
   collection ended. The script reports, on the standard error, the pull
   requests without a ``### CHANGELOG`` section, the lines under a heading
   that the topmost version of ``CHANGELOG.md`` doesn't have, and the lines it
   can't parse. Fix those pull request descriptions (``gh pr edit N
   --body-file ...``) and run it again.
3. Run the same command with ``--write``. The script adds the new lines to the
   topmost version, grouped by component (in ``Plugins``, by bundle and
   plug-in), and drops and reports the lines of pull requests that say
   ``none`` or have an internal label; ``--help`` lists the options. It
   refuses to run when ``CHANGELOG.md`` has uncommitted changes: a second
   ``--write`` would add the lines again.
4. **Editorial pass**, which can't be automated: a person rewrites (or reviews
   a rewrite of) the topmost version for users, who should be able to read
   it in a few minutes. It keeps only user-facing changes, in short lines:
   related changes merged into as few lines as possible, grouped by feature
   area (in ``Plugins``, at most one line per plug-in, named as in Natron's
   menus; several plug-ins may share a line), and what users must know when
   they upgrade (format changes, removed features, new requirements such as
   the minimum OS version, renders that change) stated explicitly, as a line
   or a short clause. Internal changes (build system, CI, packaging
   internals, tests, refactors, documentation for maintainers, crashes and
   races that users would not describe, fixes of features that no release
   has shipped) and the fixes users would not notice are folded into one
   ``Bug fixes, performance improvements.`` line at the end of ``Changes``
   and of ``Plugins``; their references are dropped (the pull request
   descriptions keep them). The edited version is the reference: the next
   ``--write`` keeps its lines and only adds and regroups the new ones.
5. Run the same command with ``--commit``. It commits ``CHANGELOG.md`` as it
   is, with the message saved by ``--write`` (``CHANGELOG: collect #a..#b``,
   and one ``Merged-until:`` trailer per repository); it fetches and pushes
   nothing.
6. Push the branch and open a pull request whose ``### CHANGELOG`` section
   says ``none``. It merges through RB-2.6's merge queue, with a merge
   commit, never squashed, so that the commit keeps its message: the next run
   starts after the merge times in its ``Merged-until:`` trailers, and stops
   with an error if it finds none for Natron (``--since`` overrides them).

The script's unit tests (``tools/utils/test_collect_changelog.py``, with
fixtures in ``tools/utils/testdata/collect_changelog``) run in the Linux CI
job: ``python3 -m unittest discover -s tools/utils -p 'test_*.py'``.

Continuous integration
----------------------

Every pull request that is ready for review is built and tested on GitHub
Actions (Linux, Windows, then macOS); the packages are built weekly, on
demand and for tags. :doc:`github-builds` explains every workflow, and how to
run one by hand.

Where to start
--------------

The project README grades starter tasks by difficulty. A reasonable on-ramp is:
build Natron locally; fix a small, well-scoped bug labeled ``difficulty:easy``;
then take on a ``difficulty:medium`` item. The open issues labelled
`difficulty:easy
<https://github.com/NatronGitHub/Natron/issues?q=is%3Aissue+is%3Aopen+label%3Adifficulty%3Aeasy>`__
are the current good first issues.

.. _maint-building-manual:

Building this manual
--------------------

The documentation is `Sphinx <https://www.sphinx-doc.org/>`_ with the `Furo
<https://pradyunsg.me/furo/>`_ theme (Sphinx's alabaster theme when Furo is
not installed, and in the documentation bundled with Natron); sources are under
``Documentation/source``. Furo shows the table of contents of each page in its
right sidebar and marks a ``.. contents::`` directive as an error, so the pages
have none, and a Furo build stops on one. Install the Python requirements in a
virtual environment, then build the HTML with::

    pip install -r Documentation/source/requirements.txt
    python3 Documentation/source/_ext/natron_plugin_tutorials.py
    cd Documentation
    sphinx-build -b html source html

and the PDF with::

    sphinx-build -b latex source pdf
    (cd pdf; latexmk -pdf Natron)

The Developers Guide includes the OpenFX documentation of the ``libs/OpenFX``
submodule (``Documentation/source/_ext/natron_openfx.py`` copies it into
``devel/openfx/``, which git ignores). It needs the submodule
(``git submodule update --init libs/OpenFX``), breathe and Doxygen; without
them, or with ``NATRON_DOCS_OPENFX=0`` (which the installers set, to keep the
documentation bundled with Natron small), those pages are placeholders.

The User Guide's tutorials end with those of the openfx-misc plug-ins, the
``*-tutorial.md`` files of openfx-misc at the commit of
``Documentation/openfx-misc.commit`` (bumped as a submodule would be).
``natron_plugin_tutorials.py`` fetches them with git and copies them, with
their figures, into ``guide/plugin-tutorials/`` (which git ignores); Read the
Docs runs it before each build. ``--source DIR`` copies them from a checkout
of openfx-misc instead. MyST (``myst-parser``) reads these Markdown pages.
Without network access, without ``myst-parser`` (as in the documentation
bundled with Natron), or before the script is run, a short page that says
where the tutorials are takes their place.

Use Doxygen 1.17 or earlier (Read the Docs uses the Doxygen of Ubuntu 22.04,
1.9.1). Doxygen 1.18 writes the suite function pointers in a form that breathe
cannot parse, so the reference would lose those declarations, with about 330
warnings: with Doxygen 1.18 or later, ``natron_openfx.py`` writes the
placeholders instead and says so in the build log (look for
``natron_openfx:``). ``NATRON_DOCS_OPENFX=force`` builds the OpenFX pages
anyway, e.g. to check a change to them; MacPorts and Homebrew ship Doxygen
1.18 or later.

Read the Docs builds HTML, PDF and ePub for each push to a release branch
(see ``.readthedocs.yaml``), but only the HTML for a pull request: check the
PDF and ePub locally when a change can affect them.

.. _maint-math:

Math
~~~~

Write math in LaTeX, with the standard ``:math:`` role inline and the
``.. math::`` directive for a displayed equation, not as images or Unicode
art. For example::

    A pixel blended with an opacity :math:`\alpha \in [0, 1]`:

    .. math::

       c_{\mathrm{out}} = \alpha\, c_{\mathrm{in}} + (1 - \alpha)\, c_{\mathrm{bg}}

- Use the LaTeX subset that `KaTeX supports
  <https://katex.org/docs/supported.html>`_, which the PDF build typesets as
  well; try a formula in the `KaTeX demo <https://katex.org/>`_.
- Introduce each formula with a sentence and name its symbols: math
  complements the text, it does not replace it.

The HTML pages draw the math with `KaTeX <https://katex.org/>`_, through
`sphinxcontrib-katex <https://github.com/hagenw/sphinxcontrib-katex>`_ (in
``requirements.txt``), which ships KaTeX's JavaScript. KaTeX's style sheet and
fonts come from the ``katex`` package of ``Documentation/package.json``, which
``npm ci`` installs (see `Diagrams`_ below) and the build copies to
``_static/katex/``, so that a local or offline build works without a network
connection; its version must be the one that sphinxcontrib-katex expects.
Without ``node_modules``, or with another KaTeX version there, the style sheet
comes from the jsDelivr CDN. Without sphinxcontrib-katex, as in the
documentation bundled with Natron, Sphinx's default renderer, MathJax, draws
the math from its CDN, and an offline reader sees the LaTeX source. The PDF
typesets the math with LaTeX itself, and the ePub shows the LaTeX source unless
the e-book reader runs the scripts. ``_ext/natron_katex.py`` makes these
choices, and the build log says which one it made (look for ``katex:``).

.. _maint-diagrams:

Diagrams
~~~~~~~~

Write diagrams as `Mermaid <https://mermaid.js.org/>`_ text in a ``mermaid``
directive (from `sphinxcontrib-mermaid
<https://github.com/mgaitan/sphinxcontrib-mermaid>`_), not as image files, so
that they can be reviewed and updated like the rest of the text. For example::

    .. mermaid::
       :alt: Gui links Engine, Engine links HostSupport.
       :caption: What links what.

       flowchart TB
           Gui["Gui/"] --> Engine["Engine/"]
           Engine --> HostSupport["libs/OpenFX/HostSupport"]

- Use the diagram types of `Mermaid 11 <https://mermaid.js.org/intro/>`_
  (``flowchart``, ``sequenceDiagram``, ``classDiagram``, ``stateDiagram-v2``,
  …), and try them in the `Mermaid live editor <https://mermaid.live/>`_.
- Always give an ``:alt:`` text that says what the diagram shows, and keep
  diagrams small: a diagram complements the text, it does not replace it.
- Quote labels that contain punctuation (``A["Engine/ (NatronEngine)"]``);
  ``<br/>`` breaks a line.

The pictures come from the Node.js packages of ``Documentation/package.json``
(versions locked in ``package-lock.json``). Install them once, with Node.js
22.13 or later::

    cd Documentation
    npm ci    # node_modules/ is ignored by git

The HTML pages draw the diagrams in the browser, with the mermaid.js of
``node_modules`` (copied to ``_static/mermaid/``, so that a local or offline
build works without a network connection). ``tools/jenkins/gen-natron-doc.sh``,
which builds the documentation bundled with Natron, does not run ``npm ci``:
unless ``Documentation/node_modules`` already exists there, the bundled
documentation shows the diagrams as source. The PDF and ePub need pictures,
which `mermaid-cli <https://github.com/mermaid-js/mermaid-cli>`_ draws with a
headless Chrome; ``_ext/natron_mermaid.py`` checks that it works before the PDF
or ePub build. Without sphinxcontrib-mermaid or ``node_modules``, or if
mermaid-cli doesn't work, the diagrams are shown as source, and the build log
says why (look for ``mermaid:``).

Figures
~~~~~~~

A figure that math can't express (a plot, a pixel grid) is an SVG file in the
``_images`` directory of its guide, next to the script that draws it, with an
``:alt:`` text. The HTML and the ePub show it as it is; for the PDF,
``_ext/natron_svg.py`` converts it with ``rsvg-convert`` (librsvg), or,
without it, shows its ``:alt:`` text instead (look for ``svg:``).

Two rules from ``Documentation/README-Natron-documentation.md`` are important:

- **Do not hand-edit** ``index.rst``, files whose names start with ``_``, or
  anything under ``plugins/``. The per-node pages in ``plugins/`` are generated
  from the plug-ins themselves with ``tools/genStaticDocs.sh`` (which runs
  ``NatronRenderer`` to dump each node's parameters as reStructuredText).
  The same run generates the Reference Guide page (``_group.rst``), the
  "Nodes" page (``_nodes.rst``), and one ``_group<id>.rst`` page per node group
  and sub-group. Each level of a plug-in's OFX grouping is a group (empty
  levels are skipped, and a plug-in without a grouping goes to "Other"). The
  ``<id>`` keeps the ASCII letters and digits of each level, drops the other
  ASCII characters, encodes non-ASCII characters as ``xHHHH``, and joins the
  levels with ``_`` (``G'MIC/Colors`` gives ``_groupGMIC_Colors.rst``); an id
  that differs from an existing one only by case gets a ``-2`` suffix. See
  ``Engine/DocumentationGroups.h``; the in-app documentation server
  (``Gui/DocumentationManager.cpp``) builds the same pages on the fly.
- Everything else — the User Guide (``guide/``), the Developers Guide
  (``devel/``) and this Maintainer Guide (``maintainers/``) — is written by
  hand.

The hand-written pages never cite GitHub issues or pull requests (no
``#NNNN``, no issue or pull-request links): they describe what is true now,
checked against the code, and what is known not to work (see
:doc:`guidelines`, "Descriptions and the CHANGELOG").

.. note::

   The root table of contents in ``Documentation/source/index.rst``
   (``master_doc`` in ``conf.py``, which Sphinx now calls ``root_doc``)
   normally should not be edited, but adding a whole new guide (such as this
   one) is one of the rare cases where it must be: the ``maintainers/index.rst``
   entry has to be listed in the root ``toctree`` for the guide to appear. Keep
   such edits minimal and deliberate.
