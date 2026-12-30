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

.. _compositing-projects-plugin-versions:

Plug-in and PyPlug versions
---------------------------

A plug-in or a PyPlug can be installed in several major versions, which may
render differently or have other parameters. A project keeps each node at the
version that it was saved with, so that it renders as it did. A new node gets
the newest installed version.

When a project has nodes whose plug-in or PyPlug has another version installed,
or none, the *Plug-in versions and color spaces* window lists them when the
project is opened, one node per line, with the version of the node and the
installed one. Each line starts with the name of the node, which **Find**
(:kbd:`Ctrl+F`) finds in the Node Graph. The window is not modal: it stays
open while you look for the nodes. **Copy** copies its text, and the Script
Editor gets the same text.

To move nodes to the newest installed version of their plug-in or PyPlug:

- For the whole project, click **Upgrade All Nodes** in that window. The
  button is shown when at least one node can be upgraded, and is disabled once
  it has been used; after an undo, the right-click menu upgrades the nodes
  again.
- For some nodes, select them, and choose :menuselection:`Edit --> Upgrade to
  Latest Version` in the right-click menu of the Node Graph. The menu item is
  enabled when a selected node can be upgraded. Give it a shortcut in the
  :ref:`Shortcut Editor <getstarted-environment-shortcut-editor>`.

The upgraded node replaces the old one. It keeps its name, label, position,
colour and connections, and the parameters that the new version still has
keep their values, animation, expressions and links, also those of the other
nodes that read them. A parameter whose type changed keeps its value when it
converts: integers and decimal numbers convert to each other, and so do a
checkbox and a menu of two options. A parameter left at a default that the new
version changed keeps the old default, so that the node renders as before; the
other parameters left at their defaults get those of the new version. The new
version of a PyPlug makes the nodes inside it again, and the node keeps the
values of its own parameters.

A window then lists, for each node that has a newer version, what the upgrade
did: the parameters that
were not carried over (missing in the new version, or of a type that the value
can't be converted to), the parameters converted to another type, the new
parameters, the parameters whose defaults changed, and the links, expressions
and inputs that could not be restored. The Script Editor gets the same text.
**Upgrade All Nodes** writes it at the top of the *Plug-in versions and color
spaces* window instead, above the list of the nodes as the project was opened.

The upgrades of one command are one step of the undo history of the Node
Graph: :menuselection:`Edit --> Undo` (:kbd:`Ctrl+Z`, :kbd:`Cmd+Z` on macOS)
in the Node Graph puts the old nodes back, with their values and connections,
and Redo upgrades them again. A link or an expression of another node that
you make, change or remove after the upgrade is kept that way by Undo and
Redo.

Some nodes are listed but are not upgraded, and the report says why: a Read or
Write node (choose its decoder or encoder again in its **Decoder** or
**Encoder** menu to get the newest version, see :ref:`decoder-version`), a node
inside a PyPlug, which the PyPlug makes, and a tracker made by Natron 2.0. A
node whose newest version is not installed, or is not offered on this computer,
is not upgraded either.

Scripts and render farms upgrade nodes with Python
(:func:`Effect.upgradeToLatestVersion()<NatronEngine.Effect.upgradeToLatestVersion>`
and :func:`app.upgradeAllNodes()<NatronEngine.App.upgradeAllNodes>`), or with
the :option:`--upgrade-nodes` option of NatronRenderer.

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
