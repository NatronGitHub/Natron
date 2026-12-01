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
    It keeps the node positions, sizes and colours, but not the Viewers, which NatronRenderer doesn't
    create (see the limitations below): it refuses to convert a project with Viewers unless asked to.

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
*.ntp* file saves, their visible and enabled state, and the defaults that the plug-ins set.

Writing a project by hand:

- Create the nodes with :meth:`App.createNode()<NatronEngine.App.createNode>`, and the Read and Write
  nodes with :meth:`App.createReader()<NatronEngine.App.createReader>` and
  :meth:`App.createWriter()<NatronEngine.App.createWriter>`, which give them their file when they are
  created. While the script runs, the nodes don't react to parameter changes, as when a PyPlug creates
  its nodes: a Read whose file is set later reads it once the script has run.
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
- The GUI data: the window layout, the viewer settings and the node graph zoom
  (see :meth:`App.projectFileHasGuiData()<NatronEngine.App.projectFileHasGuiData>`). A project saved
  by NatronRenderer keeps the positions, sizes and colours of the nodes that it loaded, but not its
  Viewer nodes, which NatronRenderer doesn't create.
- The nodes added or removed from Python inside a PyPlug instance that was never edited: the instance
  is saved as a reference to its PyPlug, which must be installed, with its parameters and the
  parameters of its nodes (editing a PyPlug instance converts it to a Group, which is saved with its
  nodes).
- The parameter definitions of such a PyPlug instance: the installed PyPlug creates its parameters,
  and the script only sets their values. The instance gets the help texts, menu entries, ranges,
  defaults and pages of the installed version of the PyPlug, and its user parameters (some may have
  been added or removed), where a *.ntp* file keeps the ones it saved. The values of the parameters
  that the installed PyPlug no longer has, and of the nodes inside it that it no longer creates, are
  left out. So a Python project always follows the installed version of the PyPlug (`#2014
  <https://github.com/NatronGitHub/Natron/issues/2014>`_).
- The project information that every save changes (*Last Saved On*, *Last Author*, *Saved With*), so
  that saving the same project twice writes the same file.
- A keyframe whose tangents Natron would compute differently (edited, or computed by an older Natron)
  gets them explicitly, and reloads as a free keyframe: Natron no longer recomputes them when its
  neighbours change (`#2009 <https://github.com/NatronGitHub/Natron/issues/2009>`_).
- A missing plug-in or PyPlug stops the load, where a *.ntp* file would load the rest of the project.
- Saving a reloaded project again writes the same file, except that the tangents of animated Roto shapes
  may change in their last digit (Natron stores them relative to their point).

These losses are known, each tracked by an issue:

- Clones: a clone is saved as a copy, which no longer follows its original
  (`#2016 <https://github.com/NatronGitHub/Natron/issues/2016>`_).
- The current frame: a Python project opens at frame 1
  (`#2012 <https://github.com/NatronGitHub/Natron/issues/2012>`_).
- The visibility and enabled state that some plug-ins give their parameters again when the project
  loads, e.g. a Read's decoder, which reads its file again once the script has run
  (`#2006 <https://github.com/NatronGitHub/Natron/issues/2006>`_), and the order of the pages of a
  node without user pages (`#2018 <https://github.com/NatronGitHub/Natron/issues/2018>`_).
- The parameters that a Read node's decoder sets from its file when it reads it again once the script
  has run, e.g. the frame rate of a movie whose saved frame rate is no longer the one of the file
  (`#2010 <https://github.com/NatronGitHub/Natron/issues/2010>`_). The decoder chosen in the
  *Decoder* menu is kept since Natron 2.6
  (`#1783 <https://github.com/NatronGitHub/Natron/issues/1783>`_), and the defaults that the decoders
  and encoders set from the file (e.g. the first and last frame) too.
- A few parameter values that a plug-in or Natron sets again when the project loads, e.g. the size of a
  Reformat node, which follows its format
  (`#2017 <https://github.com/NatronGitHub/Natron/issues/2017>`_).
- Roto: the control-point curves of the shapes, in their last digits
  (`#2015 <https://github.com/NatronGitHub/Natron/issues/2015>`_).
- The layer choices (e.g. *A Channels*) of older projects, when the images of their inputs are
  missing (`#2013 <https://github.com/NatronGitHub/Natron/issues/2013>`_).
- The font of the node labels of projects saved by Natron 2.0 to 2.3, and the automatic part of
  the labels (e.g. the Merge operation), which is generated again
  (`#2011 <https://github.com/NatronGitHub/Natron/issues/2011>`_).

Compatibility
-------------

- *.ntp* files (text and binary) are saved and loaded as before.
- A Python project is not a PyPlug: a PyPlug starts with ``# Natron PyPlug`` and defines
  ``createInstance(app, group)`` (see :ref:`pyplugWriting`), and the PyPlug scan ignores Python
  projects, also in a PyPlug search path. Natron never takes one for the other.
- Python projects need Natron 2.6 or later. An older Natron runs the file as a script, which may build
  the project, but doesn't treat it as one.
