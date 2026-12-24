.. currentmodule:: NatronGuiRecorder
.. _SplitterRecorder:

SplitterRecorder
****************

.. versionadded:: 2.6

Synopsis
--------

Records the content of the two sides of a splitter, the left or the top one first:
:meth:`WindowRecorder.splitter()<NatronGuiRecorder.WindowRecorder.splitter>` returns it.

Functions
^^^^^^^^^

- def :meth:`pane<NatronGuiRecorder.SplitterRecorder.pane>` (name,tabs[, currentIndex=0[, anchor=False]])
- def :meth:`splitter<NatronGuiRecorder.SplitterRecorder.splitter>` (orientation,sizes)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: NatronGuiRecorder.SplitterRecorder.pane(name, tabs[, currentIndex=0[, anchor=False]])

    Records that the next side holds a pane (see :meth:`WindowRecorder.pane()<NatronGuiRecorder.WindowRecorder.pane>`).
    Raises :class:`ValueError` if both sides are recorded already.

.. method:: NatronGuiRecorder.SplitterRecorder.splitter(orientation, sizes)

    :rtype: :doc:`SplitterRecorder`

    Records that the next side holds a splitter (see :meth:`WindowRecorder.splitter()<NatronGuiRecorder.WindowRecorder.splitter>`).
    Raises :class:`ValueError` if both sides are recorded already.
