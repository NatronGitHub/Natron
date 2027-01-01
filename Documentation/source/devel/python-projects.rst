.. _pythonProjects:

Projects as Python scripts
==========================

Natron 2.6 can save a project as a Python script, and open it again as a project. Unlike a *.ntp*
file, such a script is easy to read, to compare with ``diff``, to keep in a version control system,
and above all to **generate**: any program, in any language, can write a Natron project by writing
a short Python file, then render it with NatronRenderer.

The format
----------

A Python project is a *.py* file that rebuilds the project when Natron runs it::

    # -*- coding: utf-8 -*-
    # Natron Project
    # Saved by Natron 2.6.0 (Python project format version 1).

    import NatronEngine


    def createProject(app):
        group = app
        # the project settings, then the nodes, their parameters and their connections
        ...


    if __name__ == "__main__":
        createProject(app)

- The ``# Natron Project`` line, the first or the second one of the file, tells Natron that the file is
  a project. Without it, a *.py* file is a script, which Natron runs as before (see :ref:`natronExec`).
- ``createProject(app)`` builds the project in ``app``, an empty project (:doc:`App<PythonReference/NatronEngine/App>`).
- The ``__main__`` guard calls it when Natron loads the file. The file can also be imported by another
  script, which then calls ``createProject()`` itself.

When Natron opens such a file, it starts a new project, sets ``[Project]`` to the folder of the file
(and ``[OCIO]`` to the OCIO configuration in use), runs the script, and then treats the project as
loaded from a *.ntp* file: the ``afterProjectLoad`` callback runs (see :ref:`callbacks`), and
:meth:`App.projectLoadedWithErrors()<NatronEngine.App.projectLoadedWithErrors>` tells whether
it failed. The script stops at the first Python error: the load then fails.

Loading a file runs it: open only the files you trust, as with any Python script. Only a file whose
name has the *.py* extension is run: a *.ntp* file (or a file of any other extension) whose content is
a Python project fails to load, without running. A save in the Python format is refused for a name
without the *.py* extension.

Saving and opening
------------------

In the GUI
    *File > Save Project As...* has a *File format* menu: *Binary*, *Text*, or *Python script*. A
    project opened from a *.py* file is saved again as Python by *File > Save*. *File > Open Project...*
    opens *.ntp* and Python project files, as does dropping the file on the node graph.

From the command line
    ``Natron project.py`` opens it in the GUI; ``NatronRenderer project.py`` loads it and renders its
    Write nodes, as for a *.ntp* file (see :ref:`natronExec`).

From Python
    :meth:`App.saveProjectAs()<NatronEngine.App.saveProjectAs>`, :meth:`App.saveProject()<NatronEngine.App.saveProject>`
    and :meth:`App.saveProjectCopy()<NatronEngine.App.saveProjectCopy>` save in the Python format
    when the file name ends in *.py*, or with
    ``NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatPython`` as their *format*.
    :meth:`App.saveProjectAsPython()<NatronEngine.App.saveProjectAsPython>` saves a copy.
    :meth:`App.loadProject()<NatronEngine.App.loadProject>` opens a Python project as a project.

Converting projects
    The ``natron_convert_project`` module converts projects to and from the Python format in
    NatronRenderer (see :ref:`natron-convert-project`), e.g.
    ``NatronRenderer -t -c "import natron_convert_project as c; c.convert_and_quit('in.ntp', 'in.py', 'python')"``.
    It keeps the node positions, sizes and colours, and the Viewers, with their positions and
    inputs.

The auto-saves of a Python project are binary, as for every project; a restored auto-save is saved
as Python again.

Generating a project from another program
-----------------------------------------

The script below is a standalone program, run with any Python 3 (not with Natron). It writes a
project that reads an image sequence, grades it, and writes the result as PNG files, then
NatronRenderer renders it::

    #!/usr/bin/env python3
    """Writes grade.py, a Natron project that grades an image sequence."""

    PROJECT = '''# -*- coding: utf-8 -*-
    # Natron Project

    import NatronEngine


    def createProject(app):
        source = app.createReader({source!r})
        source.setScriptName("Source")

        grade = app.createNode("net.sf.openfx.GradePlugin")
        grade.setScriptName("Grade")
        for channel in range(3):
            grade.getParam("multiply").setValue({gain}, channel)
        grade.connectInput(0, source)

        output = app.createWriter({output!r})
        output.setScriptName("Output")
        output.connectInput(0, grade)
        output.getParam("frameRange").setValue(2)  # manual
        output.getParam("firstFrame").setValue({first})
        output.getParam("lastFrame").setValue({last})

        # after the Read, which extends it when it reads its sequence
        frames = app.getProjectParam("frameRange")
        frames.setValue({first}, 0)
        frames.setValue({last}, 1)


    if __name__ == "__main__":
        createProject(app)
    '''

    with open("grade.py", "w", encoding="utf-8") as f:
        f.write(PROJECT.format(first=1, last=10, gain=1.2,
                               source="[Project]/plates/plate.####.exr",
                               output="[Project]/graded/graded.####.png"))

Then::

    NatronRenderer grade.py

renders frames 1 to 10 to *graded/* (create that folder first), next to *grade.py*. ``[Project]`` is the folder of the project
file, so the project can be moved with its images. Open *grade.py* in Natron to see the node graph,
and *File > Save* it: Natron writes it again in its own, longer form, with the parameters that a
*.ntp* file saves, their visible and enabled state, the defaults that the plug-ins set, the clones
(:meth:`Effect.setCloneOf()<NatronEngine.Effect.setCloneOf>`), and, for each Read and Write, whether
its decoder (encoder) already took its parameters from its file (its ``ParamExistingInstance``
parameter): when the project loads, that Read (Write) keeps the values of the project and doesn't take
them from the file again, as with a *.ntp* file. Once the script has run, the decoder of each Read and
the encoder of each Write whose script sets ``ParamExistingInstance`` are created again from the
values that the script set, whatever the header of the file, as a *.ntp* file creates them: the
plug-in sees them when it creates its instance, and may update them there (e.g. a value saved by an
older version of the plug-in, or a layer that the file doesn't have, which the reader replaces with a
layer of the file). As while the script runs, the node's ``onParamChanged`` callback is called, with
``userEdited`` False, for the values that the new decoder (encoder) gets. A decoder or an encoder that
has no ``ParamExistingInstance`` parameter (a reader that is not from openfx-io or openfx-arena, a
writer that is not from openfx-io) is created again when the file is one that Natron saved (its third
line is ``# Saved by Natron...``). A Read or a Write that has that parameter and that was added by
hand to such a file, without setting it, loads as in a project written by hand (see below). A decoder
or an encoder with an expression or a link on one of its parameters, or whose parameter another
parameter reads (e.g. a parameter of a Read inside a PyPlug that the PyPlug shows as its own), keeps
its instance: it gets the values after it created its instance, then reads its file as after a *.ntp*
load, without taking its parameters from it. The links, aliases and expressions of the parameters come
last, once all the nodes exist, as a *.ntp* file restores them: a parameter can be linked to a node
that the script creates later, or to a node in another Group. These lines name each node by its path,
e.g. ``group.getNode("Dot1")`` or ``group.getNode("Group1.Dot1")``.

Writing a project by hand:

- Create the nodes with :meth:`App.createNode()<NatronEngine.App.createNode>`, and the Read and Write
  nodes with :meth:`App.createReader()<NatronEngine.App.createReader>` and
  :meth:`App.createWriter()<NatronEngine.App.createWriter>`, which give them their file when they are
  created. While the script runs, the nodes don't react to parameter changes, as when a PyPlug creates
  its nodes: each Read reads its file once the script has run, as when the user gives it a file (it
  takes its frame range, frame rate... from the file), and keeps the values that the script gave its
  parameters. The encoder of each Write handles its file then too: it shows and enables its parameters
  for the file, and keeps the values that the script gave them. Then the decoder of each Read and the
  encoder of each Write (in a file that Natron saved, also those of the Read and Write nodes added by
  hand, when their decoder or encoder has ``ParamExistingInstance``) are told of each value that the
  script set, as if the user had set it in the interface: they update the parameters that depend on it
  (setting ``firstFrame`` moves ``startingTime``). The values are told in the order of the first
  change of each parameter, of its value, its default, or its visible or enabled state (a parameter
  set twice is told once, with its last value, at the place of its first change), and each parameter
  has the value that the script gave it when it is told. As in the interface, a value that depends on
  another one is replaced when the other one is told after it: set a parameter after the parameters
  that it depends on (``startingTime`` after ``firstFrame``). Each told value also runs the node's
  ``onParamChanged`` callback, with ``userEdited`` true, as an edit in the interface does, which a
  *.ntp* load doesn't. A colorspace that the script sets (``ocioInputSpace``) is told too: it is the
  user's choice, as in the interface, and the Read no longer takes its colorspace from the name of a
  new file. Don't set ``ParamExistingInstance``: a Read (Write) whose script sets it is one of a saved
  project, whose decoder (encoder) is created again with the values that the script set, isn't told of
  them, and doesn't take its parameters from its file.
- Set the project frame range (the ``frameRange`` project parameter) at the end of the script: the
  project keeps the frame range that the script leaves, as a *.ntp* file keeps the saved one, and the
  Reads don't extend it after the script.
- Use the script-names of the nodes and of their parameters (see :ref:`nodeScriptName` and
  :ref:`paramScriptName`), and connect the
  nodes with :meth:`Effect.connectInput()<NatronEngine.Effect.connectInput>`.
- Files saved by Natron are a good reference for the parameters of a node: save a small project
  as Python and read it.
- A saved project keeps the keys of the images of its nodes in the caches: the project creation
  time and cache ID tag, with the project settings
  (:meth:`App.setProjectCreationTime()<NatronEngine.App.setProjectCreationTime>`), and at its end the
  cache ID, the parameters age and the digest of the values of each node
  (:meth:`Effect.setCacheKeys()<NatronEngine.Effect.setCacheKeys>`), with which reopening it reuses the
  images that it left in the disk and viewer caches, as with a *.ntp* file. A node whose values were
  edited in the script gets a new age, and new images, and so do the nodes that read its values by
  an expression or a link, and the nodes that read a project setting that was edited
  (:meth:`App.setProjectSettingsDigest()<NatronEngine.App.setProjectSettingsDigest>`). A project
  written by hand doesn't need the keys: its nodes get new ones.

Limitations
-----------

- The links of the parameters of Roto shapes and paint strokes (their expressions are saved), and the
  expressions and links of the parameters of tracks (those of the node parameters are saved).
- A clone of a node in another group: it is saved with the links of its parameters, not as a clone.
- A decoder or an encoder that keeps its instance in a file that Natron saved (an expression or a
  link on one of its parameters, see above) gets its values after it created its instance, as in a
  PyPlug.
- The GUI data: the window layout, the viewer settings and the node graph zoom
  (see :meth:`App.projectFileHasGuiData()<NatronEngine.App.projectFileHasGuiData>`). A project saved
  by NatronRenderer keeps the positions, sizes and colours of the nodes that it loaded, and the
  Viewer nodes (their name, position and inputs), which the GUI creates when it opens the project.
  A Viewer node has no parameters: those that a project of Natron 1 saved for it are dropped.
  NatronRenderer doesn't create Viewers: it keeps those of a project, and a Python project sets
  their positions and inputs with
  :meth:`Group.setViewerWithoutGui()<NatronEngine.Group.setViewerWithoutGui>` when the Viewer is
  *None*. Saving a project that has a window layout or viewer settings as Python (in the GUI, or a
  *.ntp* file with them in NatronRenderer) writes in the Script Editor, or on the standard output,
  that the file doesn't keep them.
- What the script of a PyPlug does when it makes a node, and its callbacks. The script writes each
  PyPlug node, edited or not, as a Group with all its parameters and its nodes, PyPlugs inside it
  included, then makes it that PyPlug again with
  :meth:`Effect.setSavedGroupPyPlug()<NatronEngine.Effect.setSavedGroupPyPlug>`, as a *.ntp* file
  saves it: the project renders as it was saved, whether the saved version of the PyPlug, another
  one or none is installed, and the load lists the PyPlug nodes whose version is not installed. Each
  graph of each PyPlug and version is written once, in a function near the end of the script, which
  each node with that graph calls once it is created, before it sets its own parameter values and
  links. The function is named after the PyPlug ID and the version: the first graph that the script
  meets gets ``_natronPyPlug_fr_inria_Glow_v2``, and the graphs with other values in their nodes,
  in the order the script meets them, get ``_natronPyPlug_fr_inria_Glow_v2_2``, and so on. The
  function doesn't write the value of a parameter that an expression, a link or an alias gives,
  such as the parameters of its nodes that a PyPlug shows as its own: the node's own parameter
  gives it. The text that a plug-in with such a parameter shows on its node, e.g. the operation of a
  Merge, is set after the call, by each PyPlug node. A node whose graph links to a node outside its Group,
  or that was edited (it is then a Group), is written in full. The
  installed PyPlug's ``createInstance()`` and ``createInstanceExt()`` don't run, even when it has the
  saved version, where a *.ntp* file runs them: what they set that the node's parameters don't hold
  is not restored, except the lock of the node's graph that ``setSubGraphEditable(False)`` hides,
  which the script writes after ``setSavedGroupPyPlug()``. As
  when a *.ntp* file loads a node from what it saved, the callbacks of the node are those of the
  installed version of the PyPlug, if one is installed. A script that creates a PyPlug with
  :meth:`App.createNode()<NatronEngine.App.createNode>` and a version that isn't installed gets the
  installed version, and the load lists the node.
- The project information that every save changes (*Last Saved On*, *Last Author*, *Saved With*), so
  that saving the same project twice writes the same file.
- A keyframe whose tangents Natron would compute differently (edited, or computed by an older Natron)
  gets them explicitly, and reloads as a free keyframe: Natron no longer recomputes them when its
  neighbours change.
- The keyframes of a menu are written by their option index, except those of the OpenFX menus whose
  options the plug-in fixes (StrChoice parameters, and Choice parameters with option IDs), which are
  written by option ID: a layer menu, for instance, doesn't have its options yet when the script sets
  them. A keyframe of a Choice parameter whose options have IDs and don't change, and whose option the
  menu doesn't have (the plug-in removed it, or a layer menu has the options of its plug-in's
  description while its input is not connected), is written by its index. A keyframe that a script
  sets by its index on a node whose input is not connected yet keeps that index when the options of
  the input come. The value of such a menu is
  written by its index, then its option, which the menu keeps. A *.ntp* file also saves the option of
  each keyframe of a menu whose options have IDs, which the keyframe gets back when the options change.
- A missing plug-in stops the load, where a *.ntp* file would load the rest of the project.
- Saving a reloaded project again writes the same file.

These losses are known:

- The layer choices (e.g. *A Channels*) of older projects, when the images of their inputs are
  missing.
- The option that a keyframe of a Choice parameter whose options have IDs and don't change had, when
  the menu doesn't have it (see above): the keyframe keeps its index, so it doesn't get its option
  back if a later version of the plug-in adds it again.

Compatibility
-------------

- *.ntp* files (text and binary) are saved and loaded as before.
- A Python project is not a PyPlug: a PyPlug starts with ``# Natron PyPlug`` and defines
  ``createInstance(app, group)`` (see :ref:`pyplugWriting`), and the PyPlug scan ignores Python
  projects, also in a PyPlug search path. Natron never takes one for the other.
- Python projects need Natron 2.6 or later. An older Natron runs the file as a script, and doesn't
  treat it as a project; a file saved by Natron 2.6 stops at its first call to a 2.6 function (an
  ``AttributeError`` on ``app.timelineSetTime()``), before it creates the nodes.
