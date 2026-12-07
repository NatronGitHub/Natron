.. currentmodule:: NatronEngine
.. _UndoGroup:

UndoGroup
*********

Synopsis
--------

The context manager returned by :meth:`App.undoGroup(text)<NatronEngine.App.undoGroup>`, which
makes the edits of a block of Python code one undo step named *text*::

    constant = app.createNode("net.sf.openfx.ConstantPlugin")
    with app.undoGroup("Add a blur"):
        blur = app.createNode("net.sf.cimg.CImgBlur")
        blur.connectInput(0, constant)

Entering the ``with`` block calls :meth:`App.beginUndoGroup(text)<NatronEngine.App.beginUndoGroup>`,
and leaving it calls :meth:`App.endUndoGroup()<NatronEngine.App.endUndoGroup>`, also when the block
raises an exception, which is not caught: the edits made until the exception are the undo step.
What an undo group records, and how groups nest, is described in
:meth:`App.undoGroup()<NatronEngine.App.undoGroup>`. In background mode (NatronRenderer), where
there is no undo stack, the block runs and nothing is recorded.

An UndoGroup is only made by :meth:`App.undoGroup()<NatronEngine.App.undoGroup>`.
``NatronEngine.UndoGroup()`` makes a Python object without the C++ object behind it: entering it
raises ``RuntimeError: Internal C++ object (NatronEngine.UndoGroup) already deleted.``

.. versionadded:: 2.6

.. class:: UndoGroup

    Not created directly: see above.

Functions
^^^^^^^^^

- def :meth:`__enter__<NatronEngine.UndoGroup.__enter__>` ()
- def :meth:`__exit__<NatronEngine.UndoGroup.__exit__>` (excType, excValue, traceback)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: UndoGroup.__enter__()

    :rtype: :class:`UndoGroup<NatronEngine.UndoGroup>`

    Starts the undo group, and returns the UndoGroup itself (``with app.undoGroup(text) as group:``).

.. method:: UndoGroup.__exit__(excType, excValue, traceback)

    :rtype: :class:`bool`

    Ends the undo group, and returns *False*, so that an exception raised in the block goes on.
