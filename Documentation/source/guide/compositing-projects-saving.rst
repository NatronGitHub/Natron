.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _compositing-projects-saving:

Saving projects
===============

Save the project with **File > Save Project** (:kbd:`Ctrl+S`, :kbd:`Cmd+S` on
macOS), or under a new name with **File > Save Project As..**. **File > New
Project Version** saves the next numbered version (``shot_001.ntp``,
``shot_002.ntp``...). See :doc:`getstarted-environment-menus` for the other
commands of the File menu.

Project file formats
--------------------

Natron 2.6 saves a project in one of three formats. Choose it with the *File
format* menu of the *Save Project As..* dialog, which is also shown the first
time a new project is saved:

Binary (the default)
    A ``.ntp`` file, smaller and faster to load and save than a text file.
Text (XML)
    A ``.ntp`` file in XML. You can read it, or compare two versions, with a
    text tool.
Python script
    A ``.py`` file: a Python script that rebuilds the project. It is easy to
    read, compare and generate with other programs. It keeps the node
    positions, sizes and colours, but not the window layout, the viewer
    settings or the node graph zoom. See :ref:`pythonProjects`.

Natron 2.5 and earlier cannot open the projects saved by Natron 2.6, in any
of these formats, nor the nodes copied from Natron 2.6 or its node presets
(``.nps`` files).

Natron detects the format when it opens a project, and a project keeps its
format: **Save Project** saves a text project as text, a binary project as
binary, and a Python project as a Python script. To change the format, use
**Save Project As..**. The format of new projects is set by the *Save projects
as binary by default* preference (**Edit > Preferences > General**, on by
default).

Which format to choose:

- To keep projects in a version control system, or to compare them, use
  **Text** or **Python script**.
- Otherwise, keep the **Binary** default.

Projects of Natron 2.5
----------------------

Natron 2.6 opens the projects saved by Natron 2.5 and earlier. Where these
changed in 2.6, they keep the look they had:

- **Alpha-only images in color inputs** keep the alpha in red, green and
  blue (the project setting
  :ref:`Natron 2.5 Alpha to Color <project-natron25-alpha-to-color>`, turned
  on automatically and shown in the Project Settings panel, where you can
  turn it off), also when Natron 2.6 saves the project again.
  One-channel layers that are not an alpha, such as a depth pass, have their
  value in red, green, blue and alpha, as in Natron 2.5, in every project.
- **Roto feathers** keep the Natron 2.5 fall-off curve, and **RotoPaint
  strokes** the Natron 2.5 brush (see :doc:`compositing-rotopaint`), also when
  Natron 2.6 saves the project again, except for the shapes that a PyPlug
  makes: these get the Natron 2.6 render once Natron 2.6 saves the project.

Plug-ins that changed their output in 2.6 (for example after a library
upgrade) may render these projects differently; use Natron 2.5 to get the old
results.

Auto-saves
----------

Natron saves the open projects automatically a few seconds after each change
(the *Auto-save trigger delay* preference in **Edit > Preferences >
General**), so that the unsaved changes can be recovered after a crash: at the
next start, Natron offers to restore them. Auto-saves are always binary,
whatever the format of the project, and are named after the project with
``.binautosave`` added (``shot.ntp.binautosave``, ``shot.py.binautosave``), so
that Natron 2.5 never offers to restore them. A project restored from its
auto-save keeps its own format when you save it.

An auto-save that fails to load, for example because the file is damaged, is
set aside: Natron renames it with ``.failed`` added (``.failed2``,
``.failed3``... if that name is taken), says so in the error message, and no
longer offers it. Rename it back, for example once you have repaired it, to
have it offered again at the next start. A missing plug-in is not a failure:
as for any project, Natron first lists the nodes that need it, and if you
cancel the load there, the auto-save stays as it is and is offered again, for
example once the plug-in is installed. Only with :option:`--missing-plugins
fail <--missing-plugins>` does a missing plug-in set the auto-save aside. When
you decline to restore the auto-saves at start-up, Natron deletes the
auto-saves but keeps the files that were set aside; delete them by hand when
you no longer need them.

Converting projects
-------------------

To convert one project, open it and save it with **Save Project As..** in
another format. To convert many projects, for example in a script, use the
``natron_convert_project`` Python module, which is installed with Natron and
runs in NatronRenderer without opening the projects in the GUI. For example,
to convert a binary project to the text format::

    NatronRenderer -t -c "import natron_convert_project as c; c.convert_and_quit('in.ntp', 'out.ntp', 'text')"

It also converts to and from Python projects (``'python'``) and to binary
(``'binary'``). It refuses a project that loads with errors. A converted
project of Natron 2.5 keeps its look, as when Natron 2.6 saves it (see
*Projects of Natron 2.5* above). See :ref:`natron-convert-project` for the details.
