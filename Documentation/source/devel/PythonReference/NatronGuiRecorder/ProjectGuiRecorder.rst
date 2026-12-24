.. currentmodule:: NatronGuiRecorder
.. _ProjectGuiRecorder:

ProjectGuiRecorder
******************

.. versionadded:: 2.6

Synopsis
--------

Records the GUI data of a project, then hands them to it. See :ref:`detailed<ProjectGuiRecorder.details>` description...

Functions
^^^^^^^^^

- def :meth:`ProjectGuiRecorder<NatronGuiRecorder.ProjectGuiRecorder.ProjectGuiRecorder>` ()
- def :meth:`mainWindow<NatronGuiRecorder.ProjectGuiRecorder.mainWindow>` (x,y,width,height)
- def :meth:`floatingWindow<NatronGuiRecorder.ProjectGuiRecorder.floatingWindow>` (x,y,width,height)
- def :meth:`floatingPanel<NatronGuiRecorder.ProjectGuiRecorder.floatingPanel>` (name,x,y,width,height)
- def :meth:`viewer<NatronGuiRecorder.ProjectGuiRecorder.viewer>` (name)
- def :meth:`openPanel<NatronGuiRecorder.ProjectGuiRecorder.openPanel>` (name[, minimized=False[, hideUnmodified=False]])
- def :meth:`histogram<NatronGuiRecorder.ProjectGuiRecorder.histogram>` (scriptName)
- def :meth:`setScriptEditorInput<NatronGuiRecorder.ProjectGuiRecorder.setScriptEditorInput>` (script)
- def :meth:`pythonPanel<NatronGuiRecorder.ProjectGuiRecorder.pythonPanel>` (label,pythonFunction[, userData=""])
- def :meth:`apply<NatronGuiRecorder.ProjectGuiRecorder.apply>` (app)

.. _ProjectGuiRecorder.details:

Detailed Description
--------------------

A ProjectGuiRecorder starts empty: the data that are not recorded are those of a new project. The window
layout is restored only if the main window is recorded, and the windows replace the current ones, as when
a *.ntp* file is opened (unless the preferences say not to load the layout of the projects). The recorders
that its functions return record in it, until :meth:`apply()<NatronGuiRecorder.ProjectGuiRecorder.apply>`;
after it, they raise :class:`RuntimeError`.

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: NatronGuiRecorder.ProjectGuiRecorder.ProjectGuiRecorder()

    Makes an empty recorder.

.. method:: NatronGuiRecorder.ProjectGuiRecorder.mainWindow(x, y, width, height)

    :rtype: :doc:`WindowRecorder`

    Records the main window, at (*x*, *y*) on the screen, of size *width* x *height*. Its content is
    recorded with the returned :doc:`WindowRecorder`. Raises :class:`ValueError` if the main window was
    already recorded, or if the size is not positive.

.. method:: NatronGuiRecorder.ProjectGuiRecorder.floatingWindow(x, y, width, height)

    :rtype: :doc:`WindowRecorder`

    Records a floating window, after those recorded before (see
    :meth:`mainWindow()<NatronGuiRecorder.ProjectGuiRecorder.mainWindow>`).

.. method:: NatronGuiRecorder.ProjectGuiRecorder.floatingPanel(name, x, y, width, height)

    Records a floating window that holds the settings panel *name*: the script name of a node, or
    ``Natron_Project_Settings_Panel`` for the project settings.

.. method:: NatronGuiRecorder.ProjectGuiRecorder.viewer(name)

    :rtype: :doc:`ViewerRecorder`

    Returns the recorder of the settings of the Viewer node *name*, its fully qualified name
    (``Group1.Viewer1`` for a Viewer inside the group ``Group1``). They start with those of a new Viewer;
    calling it again for the same Viewer returns a recorder of the same settings.

.. method:: NatronGuiRecorder.ProjectGuiRecorder.openPanel(name[, minimized=False[, hideUnmodified=False]])

    Records that the settings panel *name* (the fully qualified name of a node, e.g. ``Group1.Blur1``, or
    ``Natron_Project_Settings_Panel``) is open, below those recorded before: folded if *minimized*, and
    showing only the modified parameters if *hideUnmodified*. Raises :class:`ValueError` if it is already
    recorded.

.. method:: NatronGuiRecorder.ProjectGuiRecorder.histogram(scriptName)

    Records a histogram panel, named *scriptName* (the name that the tabs of the panes give it, such as
    ``histogram1``). The GUI restores it under that name, unless another histogram of the window has it.

.. method:: NatronGuiRecorder.ProjectGuiRecorder.setScriptEditorInput(script)

    Records the text of the input of the Script Editor.

.. method:: NatronGuiRecorder.ProjectGuiRecorder.pythonPanel(label, pythonFunction[, userData=""])

    :rtype: :doc:`PythonPanelRecorder`

    Records a Python panel (:doc:`../NatronGui/PyPanel`) of *label*, which the GUI creates by calling the
    Python function *pythonFunction* (a function name, as for
    :meth:`registerPythonPanel()<NatronGui.GuiApp.registerPythonPanel>`), then restores with *userData*
    (see :meth:`PyPanel.restore()<NatronGui.PyPanel.restore>`) and the parameter values recorded with the
    returned recorder.

.. method:: NatronGuiRecorder.ProjectGuiRecorder.apply(app)

    :param app: :class:`App<NatronEngine.App>`

    Hands the recorded data to the project of *app*. In the GUI, they are restored as from a *.ntp* file;
    without a GUI, the project keeps them, to save them with it. Raises :class:`ValueError` if the layout
    is incomplete (a window, or a side of a splitter, without a pane or a splitter; floating windows
    without the main window; two panes of the same name), and :class:`RuntimeError` if the data were
    already applied, if GUI data were already applied to the project (by :meth:`apply()<NatronGuiRecorder.ProjectGuiRecorder.apply>`, not those of a
    *.ntp* file) since it was loaded or created (a Python project applies its GUI data once, after it creates its nodes), or when not called
    from the main thread.
