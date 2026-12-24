.. currentmodule:: NatronEngine
.. _OutputFileParam:

OutputFileParam
***************

**Inherits** :doc:`StringParamBase`


Synopsis
--------

This parameter is used to specify an output file 

A path that uses ``[Project]`` is refused (:class:`ValueError`) while the project has never been saved: see
:ref:`StringParamBase<stringBaseProjectPath>`.

:meth:`getValue()<NatronEngine.StringParamBase.getValue>` returns the value as the project saved it, without expanding
its project paths: once the project is loaded, a file in the project's folder, or in the folder of another project
path, starts with that project path (``[Project]/plates/a.exr``), even if it was set as an absolute path.
To get the full path, replace the project path by its folder, from the table of the project's ``projectPaths``
parameter: ``dict(app.getProjectParam("projectPaths").getTable())`` gives the folder of each project path by its
name, ``Project`` included. A folder may itself start with another project path, such as ``[Project]/shots``.

Functions
^^^^^^^^^

- def :meth:`openFile<NatronEngine.OutputFileParam.openFile>` ()
- def :meth:`setSequenceEnabled<NatronEngine.OutputFileParam.setSequenceEnabled>` (enabled)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: OutputFileParam.openFile()

   When called in GUI mode, this will open a file dialog for the user. Does nothing in
   background mode.




.. method:: OutputFileParam.setSequenceEnabled(enabled)


    :param enabled: :class:`bool`

   Determines whether the file dialog opened by :func:`openFile()<NatronEngine.FileParam.openFile>`
   should have support for file sequences or not.
