.. module:: NatronGuiRecorder

.. _NatronGuiRecorder:

NatronGuiRecorder
*****************

.. versionadded:: 2.6

Detailed Description
--------------------

This module records the GUI data of a project: the window layout, the settings of the Viewers, the
settings panels that are open, the histograms, the input of the Script Editor and the Python panels. It
is the part of a project that a *.ntp* file keeps besides the nodes, and the part of a Python project
(see :ref:`pythonProjects`) that rebuilds them.

Natron and NatronRenderer both have the module: a script imports it with ``import NatronGuiRecorder``.
A :doc:`ProjectGuiRecorder` records the data, then its :meth:`apply()<NatronGuiRecorder.ProjectGuiRecorder.apply>`
hands them to the project. In the GUI, they are restored as from a *.ntp* file; in NatronRenderer, the
project keeps them, and saves them with it, so that converting a Python project to a *.ntp* file keeps
them. The recorders only record: to change the windows or a Viewer of a running GUI, use the
:mod:`NatronGui` module (:doc:`../NatronGui/PyTabWidget`, :doc:`../NatronGui/PyViewer`).

E.g.::

    import NatronEngine
    import NatronGuiRecorder

    gui = NatronGuiRecorder.ProjectGuiRecorder()
    window = gui.mainWindow(0, 0, 1920, 1080)
    split = window.splitter(NatronEngine.Natron.OrientationEnum.eOrientationHorizontal, [1200, 720])
    split.pane("pane1", ["Viewer1"])
    split.pane("pane2", ["properties", "nodeGraph"], currentIndex=1)
    viewer = gui.viewer("Viewer1")
    viewer.setGain(2.0)
    viewer.setCheckerboardEnabled(True)
    gui.openPanel("Blur1")
    gui.apply(app)

.. toctree::
    :maxdepth: 1

    ProjectGuiRecorder
    WindowRecorder
    SplitterRecorder
    ViewerRecorder
    PythonPanelRecorder
