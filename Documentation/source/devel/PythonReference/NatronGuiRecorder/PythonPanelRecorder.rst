.. currentmodule:: NatronGuiRecorder
.. _PythonPanelRecorder:

PythonPanelRecorder
*******************

.. versionadded:: 2.6

Synopsis
--------

Records the parameters of a Python panel: :meth:`ProjectGuiRecorder.pythonPanel()<NatronGuiRecorder.ProjectGuiRecorder.pythonPanel>`
returns it.

Functions
^^^^^^^^^

- def :meth:`param<NatronGuiRecorder.PythonPanelRecorder.param>` (scriptName,typeName[, dimension=1])

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: NatronGuiRecorder.PythonPanelRecorder.param(scriptName, typeName[, dimension=1])

    :param scriptName: :class:`str`
    :param typeName: :class:`str`
    :param dimension: :class:`int`
    :rtype: :class:`Param<NatronEngine.Param>`

    Returns a parameter of type *typeName* (the type names of the *.ntp* files: ``Bool``, ``Int``,
    ``Double``, ``Color``, ``Choice``, ``String``, ``InputFile``, ``OutputFile``, ``Path``...), with
    *dimension* dimensions, that belongs to no node. Its values and its animation, set with the functions
    of :class:`Param<NatronEngine.Param>` and its subclasses (e.g. :meth:`setValueAtTime()<NatronEngine.DoubleParam.setValueAtTime>`),
    are given to the parameter *scriptName* of the panel when the GUI creates it. Raises
    :class:`ValueError` if the type is unknown, or if the panel already has a parameter *scriptName*.
