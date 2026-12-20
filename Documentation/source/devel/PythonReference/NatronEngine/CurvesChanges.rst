.. currentmodule:: NatronEngine
.. _CurvesChanges:

CurvesChanges
*************

Synopsis
--------

The context manager returned by :meth:`Param.curvesChanges()<NatronEngine.Param.curvesChanges>`,
which makes the changes of the keyframes or control points of a parameter, in a block of Python
code, one bracket of changes::

    with param.curvesChanges():
        for i in range(10000):
            param.setValueAtTime(math.sin(i * 0.1), i)

Entering the ``with`` block calls :meth:`Param.beginCurvesChanges()<NatronEngine.Param.beginCurvesChanges>`,
and leaving it calls :meth:`Param.endCurvesChanges()<NatronEngine.Param.endCurvesChanges>`, also when
the block raises an exception, which is not caught. What a bracket defers, and how brackets nest, is
described in :meth:`Param.beginCurvesChanges()<NatronEngine.Param.beginCurvesChanges>`.

A CurvesChanges is only made by :meth:`Param.curvesChanges()<NatronEngine.Param.curvesChanges>`.
``NatronEngine.CurvesChanges()`` makes a Python object without the C++ object behind it: entering it
raises ``RuntimeError: Internal C++ object (NatronEngine.CurvesChanges) already deleted.``

.. versionadded:: 2.6

.. class:: CurvesChanges

    Not created directly: see above.

Functions
^^^^^^^^^

- def :meth:`__enter__<NatronEngine.CurvesChanges.__enter__>` ()
- def :meth:`__exit__<NatronEngine.CurvesChanges.__exit__>` (excType, excValue, traceback)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: CurvesChanges.__enter__()

    :rtype: :class:`CurvesChanges<NatronEngine.CurvesChanges>`

    Starts the bracket, and returns the CurvesChanges itself (``with param.curvesChanges() as changes:``).

.. method:: CurvesChanges.__exit__(excType, excValue, traceback)

    :rtype: :class:`bool`

    Ends the bracket, and returns *False*, so that an exception raised in the block goes on.
