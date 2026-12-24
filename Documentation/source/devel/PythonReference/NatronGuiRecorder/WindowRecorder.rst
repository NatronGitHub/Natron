.. currentmodule:: NatronGuiRecorder
.. _WindowRecorder:

WindowRecorder
**************

.. versionadded:: 2.6

Synopsis
--------

Records the content of a window: a pane, or a splitter. :meth:`ProjectGuiRecorder.mainWindow()<NatronGuiRecorder.ProjectGuiRecorder.mainWindow>`
and :meth:`ProjectGuiRecorder.floatingWindow()<NatronGuiRecorder.ProjectGuiRecorder.floatingWindow>` return it.

Functions
^^^^^^^^^

- def :meth:`pane<NatronGuiRecorder.WindowRecorder.pane>` (name,tabs[, currentIndex=0[, anchor=False]])
- def :meth:`splitter<NatronGuiRecorder.WindowRecorder.splitter>` (orientation,sizes)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: NatronGuiRecorder.WindowRecorder.pane(name, tabs[, currentIndex=0[, anchor=False]])

    :param name: :class:`str`
    :param tabs: :class:`list` of :class:`str`
    :param currentIndex: :class:`int`
    :param anchor: :class:`bool`

    Records that the window holds the pane *name* (its script name, see
    :meth:`PyTabWidget.getScriptName()<NatronGui.PyTabWidget.getScriptName>`), with the tabs *tabs* (the
    script names of the panels: ``nodeGraph``, ``curveEditor``, ``dopeSheetEditor``, ``properties``,
    ``scriptEditor``, the script names of the Viewers, of the histograms and of the Python panels), of
    which the one at *currentIndex* is shown. The *anchor* pane is the one where the new Viewers go. Raises
    :class:`ValueError` if the window already holds a pane or a splitter, or if *currentIndex* is not the
    index of a tab.

.. method:: NatronGuiRecorder.WindowRecorder.splitter(orientation, sizes)

    :param orientation: :class:`NatronEngine.Natron.OrientationEnum`
    :param sizes: :class:`list` of :class:`int`
    :rtype: :doc:`SplitterRecorder`

    Records that the window holds a splitter: its two sides are side by side with
    *eOrientationHorizontal*, one above the other with *eOrientationVertical*, and *sizes* are their sizes in
    pixels, the left or the top one first. Their content is recorded with the returned
    :doc:`SplitterRecorder`. Raises :class:`ValueError` unless *sizes* has two positive sizes.
