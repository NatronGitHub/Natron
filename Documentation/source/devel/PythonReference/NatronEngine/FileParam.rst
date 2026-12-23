.. currentmodule:: NatronEngine
.. _FileParam:

FileParam
*********

**Inherits** :doc:`StringParamBase`

Synopsis
--------

This parameter is used to specify an input file (i.e: a file that already exist). 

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

- def :meth:`openFile<NatronEngine.FileParam.openFile>` ()
- def :meth:`reloadFile<NatronEngine.FileParam.reloadFile>` ()
- def :meth:`setSequenceEnabled<NatronEngine.FileParam.setSequenceEnabled>` (enabled)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: FileParam.openFile()


When called in GUI mode, this will open a file dialog for the user. Does nothing in 
background mode.


.. method:: FileParam.reloadFile()


Force a refresh of the data read from the file. Any cached data associated to the file will be 
discarded. 




.. method:: FileParam.setSequenceEnabled(enabled)


    :param enabled: :class:`bool`

Determines whether the file dialog opened by :func:`openFile()<NatronEngine.FileParam.openFile>`
should have support for file sequences or not.





