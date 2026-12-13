.. _pythonProjects:

Projects as Python scripts
==========================

Natron 2.6 can save a project as a Python script, and open it again as a project. Unlike a *.ntp*
file, such a script is easy to read, to compare with ``diff``, to keep in a version control system,
and above all to **generate**: any program, in any language, can write a Natron project by writing
a short Python file, then render it with NatronRenderer.

.. contents::
    :local:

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

Loading a file runs it: open only the files you trust, as with any Python script.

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
*.ntp* file saves, their visible and enabled state, the defaults that the plug-ins set, the
clones (:meth:`Effect.setCloneOf()<NatronEngine.Effect.setCloneOf>`), and, for each Read, whether its
decoder already took its parameters from its file (its ``ParamExistingInstance`` parameter): when the
project loads, that Read keeps the values of the project and doesn't take them from the file again, as
with a *.ntp* file.

Writing a project by hand:

- Create the nodes with :meth:`App.createNode()<NatronEngine.App.createNode>`, and the Read and Write
  nodes with :meth:`App.createReader()<NatronEngine.App.createReader>` and
  :meth:`App.createWriter()<NatronEngine.App.createWriter>`, which give them their file when they are
  created. While the script runs, the nodes don't react to parameter changes, as when a PyPlug creates
  its nodes: each Read reads its file once the script has run, as when the user gives it a file (it
  takes its frame range, frame rate... from the file), and keeps the values and the state that the
  script gave its parameters, as a Read of a *.ntp* file keeps the saved ones. The Read doesn't
  update the parameters that depend on the ones that the script sets, as it does when the user sets
  them (setting ``firstFrame`` doesn't move ``startingTime``): set them too, as a saved project does.
  Don't set ``ParamExistingInstance``: a Read whose script sets it is the Read of a saved project, which
  doesn't take its parameters from its file.
- Set the project frame range (the ``frameRange`` project parameter) at the end of the script: the
  project keeps the frame range that the script leaves, as a *.ntp* file keeps the saved one, and the
  Reads don't extend it after the script.
- Use the script-names of the nodes and of their parameters (see :ref:`nodeScriptName` and
  :ref:`paramScriptName`), and connect the
  nodes with :meth:`Effect.connectInput()<NatronEngine.Effect.connectInput>`.
- Files saved by Natron are a good reference for the parameters of a node: save a small project
  as Python and read it.

Limitations
-----------

- The expressions and links of the parameters of Roto shapes, paint strokes and tracks (those of the
  node parameters are saved).
- A clone of a node in another group: it is saved with the links of its parameters, not as a clone.
- A Read whose decoder has no ``ParamExistingInstance`` parameter (a reader plug-in that is not from
  openfx-io or openfx-arena), or a Read of a Python project saved without it, loads as in a project
  written by hand: the parameters left at their defaults are taken from its file.
- The GUI data: the window layout, the viewer settings and the node graph zoom
  (see :meth:`App.projectFileHasGuiData()<NatronEngine.App.projectFileHasGuiData>`). A project saved
  by NatronRenderer keeps the positions, sizes and colours of the nodes that it loaded, and the
  Viewer nodes (their name, position and inputs), which the GUI creates when it opens the project.
  NatronRenderer doesn't create Viewers: it keeps those of a project, and a Python project sets
  their positions and inputs with
  :meth:`Group.setViewerWithoutGui()<NatronEngine.Group.setViewerWithoutGui>` when the Viewer is
  *None*.
- The nodes added or removed from Python inside a PyPlug instance that was never edited: the instance
  is saved as a reference to its PyPlug, which must be installed, with its parameters and the
  parameters of the nodes directly inside it that are not at their default value (editing a PyPlug
  instance converts it to a Group, which is saved with its nodes). These values are set whatever the
  version of the installed PyPlug. A *.ntp* file restores them only when the installed PyPlug has the
  saved version, and also restores the Roto shapes and the tracks of these nodes, and the nodes of the
  Groups and PyPlugs inside the instance; a project saved by Natron 2.6 or later also restores the
  parameters set back to their default value and the removed expressions.
- The parameter definitions of such a PyPlug instance: the installed PyPlug creates its parameters,
  and the script only sets their values. The instance gets the help texts, menu entries, ranges,
  defaults and pages of the installed version of the PyPlug, and its user parameters (some may have
  been added or removed), where a *.ntp* file keeps the ones it saved. The values of the parameters
  that the installed PyPlug no longer has, and of the nodes inside it that it no longer creates, are
  left out. So a Python project always follows the installed version of the PyPlug.
- The project information that every save changes (*Last Saved On*, *Last Author*, *Saved With*), so
  that saving the same project twice writes the same file.
- A keyframe whose tangents Natron would compute differently (edited, or computed by an older Natron)
  gets them explicitly, and reloads as a free keyframe: Natron no longer recomputes them when its
  neighbours change.
- The keyframes of a menu are written by their option index, except those of the OpenFX menus whose
  options the plug-in fixes (StrChoice parameters, and Choice parameters with option IDs), which are
  written by option ID: a layer menu, for instance, doesn't have its options yet when the script sets
  them. A *.ntp* file also saves the option of each keyframe of a menu whose options have IDs, which
  the keyframe gets back when the options change.
- A missing plug-in or PyPlug stops the load, where a *.ntp* file would load the rest of the project.
- Saving a reloaded project again writes the same file.

These losses are known:

- The layer choices (e.g. *A Channels*) of older projects, when the images of their inputs are
  missing.

Compatibility
-------------

- *.ntp* files (text and binary) are saved and loaded as before.
- A Python project is not a PyPlug: a PyPlug starts with ``# Natron PyPlug`` and defines
  ``createInstance(app, group)`` (see :ref:`pyplugWriting`), and the PyPlug scan ignores Python
  projects, also in a PyPlug search path. Natron never takes one for the other.
- Python projects need Natron 2.6 or later. An older Natron runs the file as a script, and doesn't
  treat it as a project; a file saved by Natron 2.6 stops at its first call to a 2.6 function (an
  ``AttributeError`` on ``app.timelineSetTime()``), before it creates the nodes.
