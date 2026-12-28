.. _natronExec:

Command-line usage (Natron and NatronRenderer)
==============================================

Natron can be run from the command line, for example to render a project on a render farm,
to batch-process files with a Python script, or to type Python commands in an interpreter.
This page lists the command-line options and gives a few recipes.

The executables
---------------

Natron comes with two executables:

- **Natron** starts the graphical user interface. With the :option:`-b` option, it runs in
  background mode, without any window.
- **NatronRenderer** always runs in background mode. It doesn't need a display, and it doesn't
  run the startup scripts that build the user interface (:ref:`initGui.py<startupScripts>`).

NatronRenderer is installed next to the Natron executable: in the ``bin`` directory of the
Linux and Windows installations (``NatronRenderer.exe`` on Windows), and in
``Natron.app/Contents/MacOS`` on macOS.

Run ``NatronRenderer --help`` to print the options of your version.

Execution modes
---------------

The command line selects one of these modes:

- **GUI mode**: ``Natron [<project or script>]``, without :option:`-b` or :option:`-t`, opens the
  user interface. A project (``.ntp``) is loaded as if it were opened from the *File* menu. A Python script is run before the user
  interface is created, and nothing is rendered.
- **Background project**: ``NatronRenderer <project.ntp>`` (or ``Natron -b <project.ntp>``)
  loads the project and renders its Write nodes.
- **Background script**: ``NatronRenderer <script.py>`` runs a Python script that builds a
  node graph, then renders its Write nodes (see :ref:`below<cl-python-scripts>`).
- **Interpreter**: ``NatronRenderer -t [<script.py|project.ntp> [<arguments>]]`` runs the optional
  script, or loads the optional project, then reads Python commands from the standard input.

In all modes, a project saved as a Python script by
:meth:`App.saveProjectAsPython<NatronEngine.App.saveProjectAsPython>` (a ``.py`` file with the
``# Natron Project`` header) is loaded as a project, as a ``.ntp`` file is, not run as a script.

In all modes, the Python variable ``app`` points to the application instance (the project).

General options
---------------

.. option:: -h, --help

   Print the usage and exit.

.. option:: -v, --version

   Print the Natron version, with the git commit and branch it was built from, and exit.

.. option:: -b, --background

   Run in background mode: no user interface is shown. NatronRenderer and :option:`-t` imply it.
   The messages that the error log window would show, such as the log messages of the OpenFX
   plug-ins, their errors and warnings during a render, the errors of the plug-in scan, and the
   warnings of a project load, are printed on the standard error, once, when they are written,
   most as ``<context>: <message>``, where the context is the node or what the message is about
   (``Plug-in`` for an OpenFX message that is not about a node). The error or warning that a node
   shows (its persistent message) is printed on the standard output, as
   ``Persistent message: <node> error: <message>`` (or ``warning:``).

.. option:: -t [<script.py|project.ntp> [<arguments>]], --interpreter [<script.py|project.ntp> [<arguments>]]

   Interpreter mode: run the optional Python script, or load the optional project, then read Python commands from the
   standard input and execute them. Write nodes are not rendered automatically: call
   :func:`app.render()<NatronEngine.App.render>` yourself. Only ``init.py`` is run, not
   ``initGui.py``, even with the Natron executable. The script reads the arguments that follow it in ``sys.argv``
   (see :ref:`below<cl-interpreter>`).

.. option:: -c <PythonCommand>, --cmd <PythonCommand>

   Run a line of Python code before the project is loaded or the script is run. This option can be
   given several times; the commands run in the order they are given. Use it to pass
   parameters to a script (see :ref:`the example below<cl-example-python>`).

.. option:: --setting <name>=<value>

   Set the Natron setting (preference) *name* to *value*. The value is a Python expression, so
   a string must be quoted, as in ``--setting enableOpenGLRendering='"enabled"'``; for a choice
   setting, the value may also be the index of the option. The names are the script names of the
   settings, as used by ``natron.getSettings().getParam(name)``. The option can be given several
   times. The settings are applied after the preferences are read and before the plug-ins are
   loaded, and when this option is given the settings are **not saved**: the preferences file is
   left unchanged.

.. option:: --no-settings

   Ignore the preferences file and use the default settings. The settings are not saved either.

.. option:: --no-dialogs

   Do not show the message and question dialogs: errors, warnings, questions and the startup
   prompts. Each dialog is printed to the standard error as ``[dialog dismissed] <title>: <message>``
   and counts as dismissed. This option is meant for scripts only, not for an interactive session:
   the answers never block and never delete or overwrite a file, but unsaved changes are discarded
   when the project is closed, without warning:

   - a question returns its default button, as if Enter was pressed, or the button Escape would
     pick if there is no default button (Cancel, Close, Abort or No). The "Do not show this
     again" answers are not saved;
   - "Save changes to <project>?", when closing or quitting, is answered **Discard**, so the
     unsaved changes are lost (the default, Save, would open the Save As file dialog for an
     untitled project). Save the project from the script if needed, e.g. with
     :meth:`app.saveProjectAs(filename)<NatronEngine.App.saveProjectAs>`;
   - the file dialogs opened by Natron (Open, Save As, the file of a new Read or Write node) and
     by :doc:`GuiApp<PythonReference/NatronGui/GuiApp>` (:meth:`getFilenameDialog<NatronGui.GuiApp.getFilenameDialog>`,
     :meth:`getRGBColorDialog<NatronGui.GuiApp.getRGBColorDialog>`...) count as cancelled;
   - the startup prompts: the OpenColorIO configuration check answers Yes (use the default
     configuration) only if the selected one is unusable, No otherwise; the auto-saves are
     never recovered nor deleted: the question to restore an auto-saved untitled project is not
     asked, and a project given on the command line is loaded from its file even if a more recent
     auto-save exists, and that project is then not auto-saved during the session, so that its
     auto-save is not overwritten (the same applies after a Save As to a project that has an
     auto-save). Only the auto-saves written during the session are removed: when quitting, when
     answering Discard, and by *Clear All Caches* (or :option:`--clear-cache`); the new default
     appearance and the new default shortcuts are not applied (No); the question about checking
     for updates is not answered, so it is asked again at the next launch without
     :option:`--no-dialogs`;
   - custom modal dialogs (:doc:`PyModalDialog<PythonReference/NatronGui/PyModalDialog>`, group
     parameters shown as a dialog) count as rejected, and the error log is printed to the
     standard error instead of opening the log window.

   None of these answers is saved in the preferences, and neither are the window geometry and the
   last directories of the file dialogs (they are not saved with :option:`--no-settings` either):
   e.g. when the OpenColorIO configuration check switches to the default configuration, it is only
   for this session, and the questions about the new appearance or shortcuts are asked again at the
   next launch.

   As a project that has an auto-save is not auto-saved during the session (see above), a crash
   loses the changes made in that session. The main window is shown without taking the focus.
   This is meant to drive the graphical interface from scripts, see :ref:`guiTesting`. In background mode (NatronRenderer,
   :option:`-b` or :option:`-t`), where dialogs are never shown, the questions are then also
   answered with their default button, instead of *Yes*.

.. option:: --test <script.py>

   Run a GUI test script, then quit with its status (0: passed, 77: skipped, 1: failed). It
   implies :option:`--no-settings`, not :option:`--no-dialogs`: a dialog that the test does not
   answer fails it. See :ref:`guiTests`.

.. option:: --opengl <enabled|disabled|foreground>

   Select whether OpenGL rendering is used: ``enabled`` (if available), ``disabled`` (even if a
   project enables GPU rendering), or ``foreground`` (only when not using NatronRenderer and when
   rendering runs in the foreground). This is a shortcut for the ``enableOpenGLRendering`` setting.

.. option:: --missing-plugins <fail|delete|placeholder>

   What to do when a project has nodes whose plug-in is missing or unsupported on this machine
   (not installed, or it needs OpenGL rendering, which is not available): ``fail`` (the default:
   the project does not load, the error lists these nodes, and NatronRenderer exits with status
   1), ``delete`` (they are deleted, and the rest of the project is loaded), or ``placeholder``
   (each one is a placeholder node, which keeps the parameters and the connections of the node,
   so that saving the project keeps them, and is disabled: it passes its input through, and its
   error message names the plug-in). It also applies to the
   projects that a script loads with :meth:`app.loadProject()<NatronEngine.App.loadProject>`
   without its *missingPlugins* argument. Without this option, Natron (with a GUI) asks, with a
   dialog that lists these nodes and offers the placeholders, the deletion, or not to load the
   project.

   .. versionadded:: 2.6

.. option:: --upgrade-nodes <filename>

   Load the project, upgrade each of its nodes, the nodes of its Groups included, to the latest
   installed major version of its plug-in, print what changed for each upgraded node, and save
   the project to *filename* (a ``.ntp`` file, or a ``.py`` file for a Python project), without
   rendering. A node keeps its script name, label, position, colour and connections; its
   parameters are carried over by script name, with their values, animation, expressions and
   links, unless the parameter is missing in the new version or has another type or number of
   dimensions. A parameter left at its default gets the default of the new version. For each
   node, the report lists the parameters that were not carried over, the new parameters (left
   at their defaults), the parameters whose defaults changed, with both defaults, and the links,
   expressions and inputs that could not be restored. PyPlugs are upgraded to the latest
   installed version of the PyPlug. Read and Write nodes (choose their decoder or encoder again
   in their *Decoder* or *Encoder* menu to get the latest version) and the multi-instance
   trackers of Natron 2.0 are listed with the reason, and not upgraded; the nodes inside a
   PyPlug are the PyPlug's, and are not listed. The project file
   that was loaded is not changed. This option needs NatronRenderer (or Natron in background
   mode), without :option:`-t`, and without the render options (:option:`-w`, :option:`-i`,
   :option:`-o`, :option:`--proxy-file`, :option:`--render-scale`, :option:`-s`, a frame range):
   it renders nothing. :option:`-c` runs before the project loads, and :option:`-l` after it
   loads, before the upgrade. The exit status is 0 when the project was saved.
   Python scripts do the same with :meth:`app.upgradeAllNodes()<NatronEngine.App.upgradeAllNodes>`.

   Example::

       NatronRenderer --upgrade-nodes MyProject-upgraded.ntp MyProject.ntp

   .. versionadded:: 2.6

.. option:: --clear-cache

   Clear the image cache on startup.

.. option:: --clear-openfx-cache

   Clear the OpenFX plug-ins cache on startup, so that all OpenFX plug-ins are loaded again.

.. option:: --cache-dir <folder>

   Put the disk caches (the cached images, the OpenFX plug-ins cache and the OpenCL program
   binaries) in *folder*, which is created if needed. This is the command-line form of the
   ``NATRON_DISK_CACHE_PATH`` environment variable, and it takes precedence over it, which takes
   precedence over the *Disk cache path* preference. The cache version of the default folder is in
   the preferences, which the installed Natron versions share; the cache version of any other
   folder is kept in a file of that folder (``NatronCacheVersion.txt``), so that the caches of a
   folder are cleared only when the version that last used *that folder* was different. The file is
   written at the first start that uses the folder; a folder without it (e.g. used by an earlier
   version) keeps its caches, whose files are checked against their own version when they are
   restored. Natron does not start if the folder of ``--cache-dir`` can't be created. Tests and
   scripts give a folder of their own with :option:`--no-settings` and ``--cache-dir``, so that
   they never make an installed Natron clear its disk caches.

.. option:: --export-docs <directory>

   Write the reStructuredText documentation of the loaded nodes and of the preferences to
   *directory*, and exit. ``tools/genStaticDocs.sh`` uses it to generate the node pages of
   this documentation.

.. option:: --

   End of the options: what follows is the project or script file name, even if it starts with ``-``. In
   interpreter mode, a ``--`` after the script ends the options too: the arguments that follow it are the script's
   (see :ref:`below<cl-interpreter>`).

Rendering a project
-------------------

::

    NatronRenderer [options] [--] <project.ntp> [<frameRanges>]

.. option:: -w <WriteNode> [<filename>], --writer <WriteNode> [<filename>]

   Render only with the Write node whose script name is *WriteNode*. A node inside a group is given
   by its fully qualified name, with dots between the groups and the node: ``Group1.Write1``. If there is no such node,
   Natron exits with an error. Without any :option:`-w` option, all the Write nodes of the
   project are rendered. The option can be given several times to render several Write nodes.

   The optional *filename* replaces the output file name of the Write node. The argument is only
   taken as a file name if it doesn't look like a frame range and doesn't end with ``.py`` or ``.ntp``.

.. option:: -i <ReadNode> <filename>, --reader <ReadNode> <filename>

   Set the file (or image sequence, or video) read by the Read node whose script name is
   *ReadNode*, which is a fully qualified name for a node inside a group (``Group1.Read1``), as for
   :option:`-w`. If there is no such node, Natron exits with an error.

.. option:: -l <script.py>, --onload <script.py>

   Run a Python script after the project is created or loaded, and after the
   *After project created* and *After project loaded* callbacks. This also works in GUI mode.
   The rules for :ref:`Python scripts<cl-python-scripts>` apply to this script.

.. option:: -s, --render-stats

   Write render statistics for each frame, in a text file next to each rendered image, with the
   same name and a ``-stats.txt`` suffix. It lists, for each node, the render time and other
   information, which helps to check or debug a render. It doesn't work when writing video files.

.. option:: --render-scale <scale>

   Render the Write nodes at a render scale, as the proxy mode of the viewer does: the images
   are rendered and written at the size of the full-size images times *scale*, which can be 1
   (the default: full-size images), 0.5, 0.25, 0.125, 0.0625 or 0.03125. Another value is an
   error of the command line, and so is this option in interactive or interpreter mode. At a
   scale other than 1, the images are written to the *Proxy File* of the Write node, never to
   its *File*, so that a reduced render never overwrites the full-size images: set it in the
   Write node, or with :option:`--proxy-file`. A render at scale 1 writes to the *File*, as
   before. The writer must support rendering at a render scale and have a *Proxy File* and a
   *Proxy Scale*; its *Proxy File* must be set, with the extension of its *File* but another
   file, and its *Proxy Scale* (the render scale that the *Proxy File* is for, between 0 and 1,
   excluded, 0.5 by default) must be *scale*: otherwise the render fails (see
   :ref:`cl-exit-status`). This option never sets the *Proxy Scale*: set it in the Write node,
   or in a script. The Write nodes that :option:`-o` creates have no *Proxy File*: :option:`-o`
   with a scale other than 1 is an error of the command line. The Write plug-ins that come with
   Natron (WriteOIIO, WritePNG, WriteFFmpeg...) write the images at the render scale, to their
   *Proxy File*; a movie is written at the scale of the whole render. In a Python script,
   :func:`app.render()<NatronEngine.App.render>` takes the render scale as its fifth argument.
   This option does not change the renders that a script starts itself.

   .. versionadded:: 2.6

.. option:: --proxy-file <WriteNode> <filename>

   Set the *Proxy File* of the Write node whose script name is *WriteNode* (a fully qualified
   name for a node inside a group, ``Group1.Write1``, as for :option:`-w`): the file that its
   renders at a render scale other than 1 (:option:`--render-scale`) write to, as the
   *filename* of :option:`-w` sets its *File*. *filename* must be an absolute file path. If
   there is no such node, or if its writer has no *Proxy File* (it then can't render at a
   render scale), Natron exits with an error. The option can be given several times, for
   several Write nodes. This option does not change the renders that a script starts itself. In
   a Python script, the *Proxy File* is the ``proxy`` parameter of the Write node:
   ``writer.getParam("proxy").set(path)``. For instance, this renders frames 1 to 100 of
   ``MyWriter`` at half size to ``/FastDisk/half###.exr``, if its *Proxy Scale* is 0.5 (the
   default) and its *File* is an EXR file::

       NatronRenderer -w MyWriter --proxy-file MyWriter /FastDisk/half###.exr --render-scale 0.5 MyProject.ntp 1-100

   .. versionadded:: 2.6

The :option:`-w`, :option:`-i`, :option:`--proxy-file`, :option:`--render-scale` and :option:`-o`
options are only accepted in background mode, and all of them but :option:`-o` are also refused in
interpreter mode.
Node names are script names (see :ref:`autoVar`), so they can't contain spaces or
other characters that are not allowed in Python names.

*frameRanges* is a positional argument: one or more frame ranges, separated by commas.
Each range is one of:

- ``<frame>``: a single frame, e.g. ``57``;
- ``<firstFrame>-<lastFrame>``: e.g. ``10-40``;
- ``<firstFrame>-<lastFrame>:<frameStep>``: e.g. ``1-10:2`` renders the frames 1, 3, 5, 7 and 9.

For example ``1-10:1,20-30:2,40-50`` or ``1329,2450,123,1-10:2``. The same frame ranges are used for
all the Write nodes.

.. note::

    Put the frame ranges after the project file name. Right after ``-w <WriteNode>``, a frame
    range with a step (``1-10:2``) would be taken as an output file name.

Use absolute file paths for the project, the script and the file names given to :option:`-w`
and :option:`-i`. On Linux and macOS, Natron also expands a leading ``~`` itself, e.g. when the
file name is quoted. In some shells ``#`` or ``(`` are special characters: quote file names
such as ``'/FastDisk/Pictures/sequence###.exr'``.

Examples::

    Natron /Users/Me/MyNatronProjects/MyProject.ntp

    Natron -b -w MyWriter /Users/Me/MyNatronProjects/MyProject.ntp

    NatronRenderer -w MyWriter /Users/Me/MyNatronProjects/MyProject.ntp

    NatronRenderer -w MyWriter /FastDisk/Pictures/sequence###.exr /Users/Me/MyNatronProjects/MyProject.ntp 1-100

    NatronRenderer -w MyWriter -w MySecondWriter /Users/Me/MyNatronProjects/MyProject.ntp 1-10

    NatronRenderer -w MyWriter -l /Users/Me/Scripts/onProjectLoaded.py /Users/Me/MyNatronProjects/MyProject.ntp 1-10

An example of a script passed to :option:`--onload`, which creates a Write node in every project
that is created or loaded (:func:`createWriter()<NatronEngine.App.createWriter>` picks the
Write plug-in from the file extension)::

    writer = app.createWriter("/FastDisk/Pictures/output###.exr")

.. _cl-python-scripts:

Running a Python script
-----------------------

::

    NatronRenderer [options] [--] <script.py> [<frameRanges>]

This doesn't apply to the interpreter mode (:option:`-t`).

The script can be a PyPlug (a Group exported from the user interface), an exported
project, or a script written by hand. Natron first looks for a function with the
following signature in the script::

    def createInstance(app,group):

If the function is found, the script is loaded from its file as a module, whatever its file name, and the
function is called.
As after an ``import``, the module is in ``sys.modules`` and in the global variables under the name of the file
without its extension, and its top-level code runs only the first time that the script is loaded; later loads
reuse the module and call the function again.
When that name already belongs to another module (``os.py``, ``sys.py``), the module is not stored under that
name: it is loaded again, its top-level code included, each time that the script is loaded.
When it is the name of another global variable (``app.py``), that variable stays.
The script then only sees the variables passed to *createInstance* and the modules it imports.
Otherwise, the whole script is run as if it were given to Python, and it can use the
variables declared by Natron (``app``, ``app1``, the nodes...).

In both cases, ``app`` is defined and points to the application instance.
In GUI mode, Natron runs the script before creating the user interface, and doesn't render.
In background mode, Natron then renders the Write nodes given with :option:`-w`, or the
Output nodes given with :option:`-o`; without these options, it renders all the Write nodes
of the graph.

.. option:: -o <filename>, --output <filename>

   Replace the node named *Output1* in the script with a Write node that writes *filename*, as
   when a Write node is created in the user interface, and render it. A frame range must be given.
   It renders only at scale 1: that Write node has no *Proxy File*, and :option:`--render-scale`
   with another scale is an error. For a render at a render scale, use :option:`-w` with
   :option:`--proxy-file`.

.. option:: -o<N> <filename>, --output<N> <filename>

   The same, for the node named *Output<N>*: ``-o1`` uses *Output1*, ``-o2`` uses *Output2*, etc.
   Use it to render several Output nodes.

Examples::

    Natron /Users/Me/MyNatronScripts/MyScript.py

    Natron -b -w MyWriter /Users/Me/MyNatronScripts/MyScript.py

    NatronRenderer -w MyWriter /Users/Me/MyNatronScripts/MyScript.py

    NatronRenderer -o /FastDisk/Pictures/sequence###.exr /Users/Me/MyNatronScripts/MyScript.py 1-100

    NatronRenderer -o1 /FastDisk/Pictures/sequence###.exr -o2 /FastDisk/Pictures/test###.exr /Users/Me/MyNatronScripts/MyScript.py 1-100

    NatronRenderer -w MyWriter -o /FastDisk/Pictures/sequence###.exr /Users/Me/MyNatronScripts/MyScript.py 1-100

    NatronRenderer -c 'print("Now executing MyScript.py...")' -w MyWriter /FastDisk/Pictures/sequence.mov /Users/Me/MyNatronScripts/MyScript.py 1-100

.. _cl-interpreter:

Using the interpreter
---------------------

::

    NatronRenderer -t [--] [<script.py|project.ntp> [<arguments>]]

Natron runs the script, or loads the project, given as argument, if any, and then reads
Python commands from the standard input.

``sys.argv`` is the whole command line of Natron: ``sys.argv[0]`` is the Natron executable,
not the script. The script reads its own arguments in ``sys.argv``, after its own path. The
options of Natron may also follow the script, where they remain options of Natron (and are in
``sys.argv`` too). A ``--`` among the arguments of the script (if none came before the script)
ends the options of Natron: every argument after it is the script's, also one that looks like an
option of Natron, such as ``-c``.
Examples::

    Natron -t

    NatronRenderer -t

    NatronRenderer -t /Users/Me/MyNatronScripts/MyScript.py

    NatronRenderer -t /Users/Me/MyNatronScripts/MakeProject.py /Users/Me/Out

    NatronRenderer -t /Users/Me/MyNatronScripts/MakeProject.py -- -c 2

A script finds its own arguments after its path, for example::

    import sys
    i = next(i for i, a in enumerate(sys.argv) if a.endswith("MakeProject.py"))
    args = sys.argv[i + 1:]

In the last two examples, ``args`` is ``['/Users/Me/Out']`` and ``['--', '-c', '2']``.

Order of execution
------------------

In background mode, Natron does the following, in this order:

1. read the preferences (unless :option:`--no-settings` is given), then apply the
   :option:`--setting` and :option:`--opengl` options;
2. load the plug-ins, and run the :ref:`startup scripts<startupScripts>` (``init.py``) and
   load the PyPlugs;
3. run the :option:`-c` commands;
4. load the project, or run the Python script;
5. run the :option:`--onload` script;
6. apply the :option:`-w` and :option:`-o` options, then the :option:`-i` file names, then the
   :option:`--proxy-file` file names;
7. render (in interpreter mode, read commands from the standard input instead).

.. _cl-exit-status:

Exit status
-----------

NatronRenderer exits with status 0 when it succeeds (and after :option:`-h` or :option:`-v`),
and with status 1 when the command line is wrong, when the project can't be loaded
(for example when a node given to :option:`-w`, :option:`-i` or :option:`--proxy-file` doesn't
exist, when a node given to :option:`--proxy-file` has no *Proxy File*, or when a node's
plug-in is missing, see :option:`--missing-plugins`), or when a
Python script raises an exception: Natron prints the error, and the Write nodes (those given
with :option:`-w`, or all the Write nodes of the graph) are not rendered. Renders that the
script started itself with :func:`app.render()<NatronEngine.App.render>` before the error
have already run. This applies to:

- the Python script given on the command line, including an exception raised by its
  ``createInstance()`` function;
- the :option:`--onload` script, also when it runs after a project (``.ntp``) that
  loaded without error: a failing :option:`--onload` script stops the render of the project.

A script can also call ``sys.exit(status)`` to exit with its own status.
Up to Natron 2.5, a Python error in these scripts did not set status 1, and the Write nodes
were still rendered.

In interpreter mode (:option:`-t`), a Python error in the script or in the :option:`--onload` script,
or a script that doesn't exist, is printed, and the interpreter still starts, so that the error can be
inspected. NatronRenderer then exits with status 1, unless ``natron.quit(status)`` is called, or the
commands read at the prompt fail with another status. Up to Natron 2.5, it exited with status 0.
An :option:`--onload` script that doesn't exist is an error of the command line: NatronRenderer exits
with status 1 at once, without starting the interpreter.

NatronRenderer also exits with status 1 when the render of a Write node fails, for example
when the output file can't be written, or when a movie writer can't open its file or rejects
the codec. Natron prints an error, for example ``Error while rendering``. This applies to
the Write nodes given with :option:`-w`, or to all the Write nodes of the graph, and to the
renders that a script starts with :func:`app.render()<NatronEngine.App.render>`:

- One failed Write node is enough. The other Write nodes are still rendered.
- A failure is remembered until the process exits: a script that renders the same Write node
  again, successfully, still exits with status 1.
- In a script, ``natron.quit(status)`` and ``sys.exit(status)`` take precedence: the script
  chooses the status, also 0, and the renders that they stop are not failures.
- A render that is stopped while a frame is being rendered may count as failed, for example
  when a render run in a separate process is cancelled from the GUI. A render callback can't close
  the project: it runs on a render thread, where
  :func:`app.closeProject()<NatronEngine.App.closeProject>` and
  :func:`app.resetProject()<NatronEngine.App.resetProject>` raise :class:`RuntimeError`, which
  fails the render as any exception in a render callback does.
- A render callback that raises an exception, or whose signature is wrong (see
  :ref:`renderCallbacks`), fails the render. With the *afterRender* callback, the frames are
  already written, and stay.
- A render at a render scale (:option:`--render-scale`, or the *renderScale* of
  :func:`app.render()<NatronEngine.App.render>`) fails when the writer only writes full-size
  images, or when it has no *Proxy File* or no *Proxy Scale*: Natron prints that the node
  "cannot render at the render scale", and why, and writes nothing. It also fails when the
  *Proxy Scale* of the writer is 0 or 1, or is not the render scale, or when its *Proxy File*
  is empty, has another extension than its *File*, or is the same file: the writer's message
  says so (it gives both scales when they differ), and nothing is written.
- A render also fails when a node upstream reports an error, for example a Read node whose
  file doesn't exist, with "On missing frame: Error" (the default). With "On missing frame:
  Black", the missing frames are rendered black and the render succeeds.

Up to Natron 2.5, a failed render exited with status 0.

GUI tests in the background
---------------------------

GUI tests (Python scripts that drive the Natron interface with synthetic Qt events) can run on a
desktop that someone is using. Set the ``NATRON_TEST_NO_FOCUS`` environment variable to any
value except ``0`` (an empty value doesn't count), and Natron never takes the keyboard focus:

- the windows are shown without being activated, and Natron doesn't raise or activate its windows
  by itself;
- on macOS, the process never becomes the active (frontmost) application: it has no Dock icon and
  no Cmd-Tab entry, and App Nap is disabled. The "reopen windows?" alert shown after a crash is
  also disabled.

Natron prints a warning at startup when the variable is set. Don't set it for interactive use:
the windows and dialogs open behind the other applications, and Natron looks hung.

The test scripts must send their events directly to the target widgets
(``QApplication.sendEvent``), never move the real pointer, and should read the viewer with
``QOpenGLWidget.grabFramebuffer()``, which renders the viewer into an offscreen buffer, also when
its window is not active. A screen capture only shows what is visible on the screen. For example::

    NATRON_TEST_NO_FOCUS=1 Natron --no-settings

with the test started from an ``initGui.py`` startup script (see :doc:`natronpath`).

Example: converting an image sequence
-------------------------------------

A typical example is converting an image sequence to another format. This can be done with a
project file or with a Python script.

With a Natron project (.ntp) file
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Let's suppose the user already set up the project in the user interface, with two nodes::

    MyReader ---> MyWriter

The render can then be launched from the command line::

    NatronRenderer -w MyWriter /path/to/myProject.ntp 10-20

The Read and Write file names can be changed from the command line::

    NatronRenderer -i MyReader /Users/Toto/Sequences/AnotherSequence__####.exr -w MyWriter /Users/Toto/Sequences/mySequence.mov /path/to/myProject.ntp 10-20

.. _cl-example-python:

With a Python script file
^^^^^^^^^^^^^^^^^^^^^^^^^

We write a Python script that we pass to the command line::

    # This is the content of myStartupScript.py

    reader = app.createReader("/Users/Toto/Sequences/Sequence__####.exr")
    writer = app.createWriter("/Users/Toto/Sequences/Sequence.mov")

    # The node will be accessible via app.MyWriter after this call
    # We do this so that we can reference it from the command-line arguments
    writer.setScriptName("MyWriter")

    # The node will be accessible via app.MyReader after this call
    reader.setScriptName("MyReader")

    # Set the format type parameter of the Write node to Input Stream Format so that the video
    # is written to the size of the input images and not to the size of the project
    formatType = writer.getParam("formatType")
    formatType.setValue(0)

    # Connect the Writer to the Reader
    writer.connectInput(0,reader)

    # When using Natron (Gui) then the render must explicitly be requested.
    # Otherwise if using NatronRenderer or Natron -b the render will be automatically started
    # using the command-line arguments

    # To use with Natron (Gui) to start render
    # app.render(writer, 10, 20)

To run this script in the background::

    NatronRenderer -w MyWriter /path/to/myStartupScript.py 10-20

The input sequence and the output file name are fixed in the script. The command-line options
can change them::

    NatronRenderer -i MyReader /Users/Toto/Sequences/AnotherSequence__####.exr -w MyWriter /Users/Toto/Sequences/mySequence.mov /path/to/myStartupScript.py 10-20

Now let's suppose that the frame rate of the output video must also change for each sequence.
No command-line option sets it, but the :option:`-c` option runs Python code before the
script, so it can define variables that the script uses::

    NatronRenderer -c "fpsValue=60" -w MyWriter /path/to/myStartupScript.py 10-20

with this line added at the end of the script::

    writer.getParam("fps").set(fpsValue)

The Read and Write file names can be passed the same way::

    NatronRenderer -c "fpsValue=60" -c "readFileName='/Users/Toto/Sequences/AnotherSequence__####.exr'" -c "writeFileName='/Users/Toto/Sequences/mySequence.mov'" /path/to/myStartupScript.py 10-20

with the following changes to the script::

    ...
    reader = app.createReader(readFileName)
    writer = app.createWriter(writeFileName)
    ...
    writer.getParam("fps").set(fpsValue)

:option:`-w` is not needed here: without it, all the Write nodes of the graph are rendered.

.. _natron-convert-project:

Example: converting a project between the binary, text and Python formats
--------------------------------------------------------------------------

Projects are saved in a binary format, in a human-readable text (XML) format (both are
``.ntp`` files, see :meth:`App.getProjectFormat<NatronEngine.App.getProjectFormat>`),
or as a Python script (a ``.py`` file, see :ref:`pythonProjects`). The
``natron_convert_project`` Python module, installed in the ``Plugins`` directory of Natron
(``Natron.app/Contents/Plugins`` on macOS, ``/usr/share/Natron/Plugins`` in a Linux
distribution), which is on its Python path, converts a project from one format to another
without rendering anything::

    NatronRenderer -t -c "import natron_convert_project as c; c.convert_and_quit('/path/to/in.ntp', '/path/to/out.ntp', 'text')"

``convert_and_quit(src, dst=None, to="text")`` saves ``src`` in the format
``to`` (``"text"``, ``"binary"`` or ``"python"``) as ``dst``, then quits. ``dst`` must have the
extension of the format (``.ntp`` for text and binary, ``.py`` for Python): a mismatch is
refused. Without ``dst``, the project is saved as ``src`` with that extension: ``src`` itself if
it has it, else a file next to it (``in.ntp`` converted to Python is saved as ``in.py``), which
must not exist: pass ``dst`` to replace a file. The exit status is 0 if the project was
converted, 1 otherwise, with the reason printed. In a script, ``convert()`` takes the same
arguments, raises an exception instead, and doesn't quit; end the script with
``natron.quit(status)``, with a non-zero status if a conversion failed: without
``natron.quit()``, the prompt starts and exits with status 0. The project is not
converted if it loads with errors (see :meth:`App.projectLoadedWithErrors<NatronEngine.App.projectLoadedWithErrors>`).
NatronRenderer keeps the GUI data of the project (see
:meth:`App.projectFileHasGuiData<NatronEngine.App.projectFileHasGuiData>`) that the destination
format can hold (the Python format has no viewer settings or window layout), and the Viewer
nodes, with their positions and inputs.

The Python format doesn't save everything (see the limitations in :ref:`pythonProjects`). A
Python project is converted by running it, which builds the project, then saving that project:
its comments and its other code are not kept. Loading a Python project runs it, as any Python
script: convert only the files you trust. See the docstring of
``tools/natron_convert_project.py`` for the details.
