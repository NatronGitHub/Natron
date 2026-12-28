.. currentmodule:: NatronGui
.. _pyTabWidget:

PyTabWidget
************


Synopsis
-------------

A PyTabWidget is one of the GUI pane onto which the user can dock tabs such as the
NodeGraph, CurveEditor...
See :ref:`detailed<pyTabWidget.details>` description...

Functions
^^^^^^^^^

- def :meth:`appendTab<NatronGui.PyTabWidget.appendTab>` (tab)
- def :meth:`closeCurrentTab<NatronGui.PyTabWidget.closeCurrentTab>` ()
- def :meth:`closeTab<NatronGui.PyTabWidget.closeTab>` (index)
- def :meth:`closePane<NatronGui.PyTabWidget.closePane>` ()
- def :meth:`count<NatronGui.PyTabWidget.count>` ()
- def :meth:`currentWidget<NatronGui.PyTabWidget.currentWidget>` ()
- def :meth:`floatCurrentTab<NatronGui.PyTabWidget.floatCurrentTab>` ()
- def :meth:`floatPane<NatronGui.PyTabWidget.floatPane>` ()
- def :meth:`getCurrentIndex<NatronGui.PyTabWidget.getCurrentIndex>` ()
- def :meth:`getScriptName<NatronGui.PyTabWidget.getScriptName>` ()
- def :meth:`getTabLabel<NatronGui.PyTabWidget.getTabLabel>` (index)
- def :meth:`insertTab<NatronGui.PyTabWidget.insertTab>` (index,tab)
- def :meth:`removeTab<NatronGui.PyTabWidget.removeTab>` (tab)
- def :meth:`removeTab<NatronGui.PyTabWidget.removeTab>` (index)
- def :meth:`setCurrentIndex<NatronGui.PyTabWidget.setCurrentIndex>` (index)
- def :meth:`setNextTabCurrent<NatronGui.PyTabWidget.setNextTabCurrent>` ()
- def :meth:`splitHorizontally<NatronGui.PyTabWidget.splitHorizontally>` ()
- def :meth:`splitVertically<NatronGui.PyTabWidget.splitVertically>` ()
- def :meth:`getSplitterOrientation<NatronGui.PyTabWidget.getSplitterOrientation>` ()
- def :meth:`getSplitterSizes<NatronGui.PyTabWidget.getSplitterSizes>` ()
- def :meth:`setSplitterSizes<NatronGui.PyTabWidget.setSplitterSizes>` (sizes)
- def :meth:`isFloating<NatronGui.PyTabWidget.isFloating>` ()
- def :meth:`getWindowGeometry<NatronGui.PyTabWidget.getWindowGeometry>` ()
- def :meth:`setWindowGeometry<NatronGui.PyTabWidget.setWindowGeometry>` (x,y,width,height)

.. _pyTabWidget.details:

Detailed Description
---------------------------

The :doc:`PyTabWidget` class is used to represent panes visible in the user interface:

.. figure:: ../../tabwidgets.png
    :width: 500px
    :align: center

On the screenshot above, each :doc:`PyTabWidget` is surrounded by a red box.

You cannot construct tab widgets on your own, you must call one of the
:func:`splitVertically()<NatronGui.PyTabWidget.splitVertically>` or
:func:`splitHorizontally()<NatronGui.PyTabWidget.splitHorizontally>` functions to make a new
one based on another existing ones.

By default the GUI of Natron cannot have less than 1 tab widget active, hence you can always
split it to make new panes.

To retrieve an existing :doc:`PyTabWidget` you can call the :func:`getTabWidget(scriptName)<NatronGui.GuiApp.getTabWidget>`
function of :doc:`GuiApp`::

    pane1 = app.getTabWidget("Pane1")

Note that the script-name of a pane can be seen on the graphical user interface by hovering
the mouse over the "Manage layout" button (in the top left hand corner of a pane).

.. figure:: ../../paneScriptName.png
    :width: 300px
    :align: center


Managing tabs
^^^^^^^^^^^^^^

To insert tabs in the TabWidget you can call either :func:`appendTab(tab)<NatronGui.PyTabWidget.appendTab>`
or :func:`insertTab(index,tab)<NatronGui.PyTabWidget.insertTab>`.

A tab that is in another pane is first removed from it, as with
:func:`moveTab(tab,pane)<NatronGui.GuiApp.moveTab>`; a tab that is already in this pane stays where it is.

To remove a tab, use the function :func:`removeTab(tab)<NatronGui.PyTabWidget.removeTab>` on the parent :doc:`PyTabWidget`

For convenience to move tabs around, there is a  :func:`moveTab(tab,pane)<NatronGui.GuiApp.moveTab>`
function in :doc:`GuiApp`.

The function :func:`closeTab(index)<NatronGui.PyTabWidget.closeTab>` can be used to close permanently
a tab, effectively destroying it.

To change the current tab, you can use one of the following functions:

    * :func:`setCurrentIndex(index)<NatronGui.PyTabWidget.setCurrentIndex>`
    * :func:`setNextTabCurrent()<NatronGui.PyTabWidget.setNextTabCurrent>`

To float the current tab into a new floating window, use the :func:`floatCurrentTab()<NatronGui.PyTabWidget.floatCurrentTab>` function.

Managing the pane
^^^^^^^^^^^^^^^^^^^

To close the pane permanently, use the :func:`closePane()<NatronGui.PyTabWidget.closePane>` function.
To float the pane into a new floating window with all its tabs, use the :func:`floatPane()<NatronGui.PyTabWidget.floatPane>` function.

A pane may only be used from the main thread: its functions that change the layout (adding, inserting,
removing and closing tabs, :func:`setCurrentIndex()<NatronGui.PyTabWidget.setCurrentIndex>` and
:func:`setNextTabCurrent()<NatronGui.PyTabWidget.setNextTabCurrent>`, splitting,
floating and closing the pane, :func:`setSplitterSizes()<NatronGui.PyTabWidget.setSplitterSizes>` and
:func:`setWindowGeometry()<NatronGui.PyTabWidget.setWindowGeometry>`) raise :class:`RuntimeError` when not called
from the main thread. The getters don't check the thread: call them from the main thread too.


Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: PyTabWidget.appendTab(tab)

    :param tab: `QWidget <https://doc.qt.io/qtforpython-6/PySide6/QtWidgets/QWidget.html>`_

Appends a new tab to the tab widget and makes it current. A *tab* of another pane is removed from it first.
Returns False if *tab* is already in this pane, which then does not change.



.. method:: PyTabWidget.closeCurrentTab()

Closes the current tab, effectively destroying it.


.. method:: PyTabWidget.closeTab(index)

Closes the tab at the given *index*, effectively destroying it.


.. method:: PyTabWidget.closePane()

Closes this pane, effectively destroying it. Note that all tabs will not be destroyed but instead
moved to another existing pane. The pane loses its script name: the *app.<name>* attribute goes away,
and a new pane may take the name. Don't use this object any more: the pane is deleted when Natron next
processes its events, and from then on any function of this object (and of the other
:doc:`PyTabWidget` objects of this pane) raises :class:`RuntimeError`.

.. versionchanged:: 2.6
   The functions raise :class:`RuntimeError` once the pane is closed. Up to Natron 2.5, they used the
   deleted pane, which could crash Natron.

.. warning::

    If this pane is the last one on the GUI, this function does nothing.


.. method:: PyTabWidget.count()

    :rtype: :class:`int`

Returns the number of tabs in this pane.



.. method:: PyTabWidget.currentWidget()

    :rtype: `QWidget <https://doc.qt.io/qtforpython-6/PySide6/QtWidgets/QWidget.html>`_

Returns the current active tab.


.. method:: PyTabWidget.floatCurrentTab()

Make a new floating window with a single pane and moves the current tab of this pane to
the new pane of the floating window.



.. method:: PyTabWidget.floatPane()

Make a new floating window and moves this pane to the new window (including all tabs).


.. method:: PyTabWidget.getCurrentIndex()

    :rtype: :class:`int`

Returns the index of the current tab. This is 0-based (starting from the left).


.. method:: PyTabWidget.getScriptName()

    :rtype: :class:`str`

Returns the script-name of the pane, as used by the :func:`getTabWidget(scriptName)<NatronGui.GuiApp.getTabWidget>` function.



.. method:: PyTabWidget.getTabLabel(index)

    :param index: :class:`int`
    :rtype: :class:`str`

Returns the name of the tab at the given *index* if it exists or an empty string otherwise.


.. method:: PyTabWidget.insertTab(index,tab)

    :param tab: `QWidget <https://doc.qt.io/qtforpython-6/PySide6/QtWidgets/QWidget.html>`_
    :param index: :class:`int`

Inserts the given *tab* at the given *index* in this tab-widget. A *tab* of another pane is removed from it
first; a *tab* already in this pane stays where it is.


.. method:: PyTabWidget.removeTab(tab)

    :param tab: `QWidget <https://doc.qt.io/qtforpython-6/PySide6/QtWidgets/QWidget.html>`_

Removes the given *tab* from this pane if it is found. Note that this function
does not destroy the *tab*, unlike :func:`closeTab(index)<NatronGui.PyTabWidget.closeTab>`.

This is used internally by :func:`moveTab(tab,pane)<NatronGui.GuiApp.moveTab>`.

.. method:: PyTabWidget.removeTab(index)
    :noindex:

    :param index: :class:`int`

Similar to :func:`removeTab(tab)<NatronGui.PyTabWidget.removeTab>` but the *index* of a tab
is given instead. The tab may be destroyed if this object has the only reference to the tab.


.. method:: PyTabWidget.setCurrentIndex(index)

    :param index: :class:`int`

Makes the tab at the given *index* (0-based) the current one (if the index is valid).


.. method:: PyTabWidget.setNextTabCurrent()

Set the tab at :func:`getCurrentIndex()<NatronGui.PyTabWidget.getCurrentIndex>` + 1 the current one.
This functions cycles back to the first tab once the last tab is reached.



.. method:: PyTabWidget.splitHorizontally()

    :rtype: :class:`PyTabWidget<NatronGui.PyTabWidget>`

Splits this pane into 2 horizontally-separated panes. The new pane will be returned.


.. method:: PyTabWidget.splitVertically()

    :rtype: :class:`PyTabWidget<NatronGui.PyTabWidget>`

Splits this pane into 2 vertically-separated panes. The new pane will be returned.

.. method:: PyTabWidget.getSplitterOrientation()

    :rtype: :class:`NatronEngine.Natron.OrientationEnum`

    Returns the orientation of the splitter that holds this pane and the pane beside it:
    *eOrientationHorizontal* when they are side by side (after
    :meth:`splitHorizontally()<NatronGui.PyTabWidget.splitHorizontally>`), *eOrientationVertical* when one is
    above the other. Raises :class:`RuntimeError` if the pane fills its window (it is not in a splitter).

    .. versionadded:: 2.6

.. method:: PyTabWidget.getSplitterSizes()

    :rtype: :class:`list` of :class:`int`

    Returns the sizes, in pixels, of the two sides of the splitter that holds this pane (the left side
    or the top one first). Raises :class:`RuntimeError` if the pane fills its window (it is not in a
    splitter).

    .. versionadded:: 2.6

.. method:: PyTabWidget.setSplitterSizes(sizes)

    :param sizes: :class:`list` of :class:`int`

    Sets the sizes of the two sides of the splitter that holds this pane (see
    :meth:`getSplitterSizes()<NatronGui.PyTabWidget.getSplitterSizes>`): the splitter shares its size in
    their ratio. Raises :class:`ValueError` unless *sizes* has two positive sizes, and :class:`RuntimeError`
    if the pane fills its window.

    .. versionadded:: 2.6

.. method:: PyTabWidget.isFloating()

    :rtype: :class:`bool`

    Returns whether this pane is in a floating window (see :meth:`floatPane()<NatronGui.PyTabWidget.floatPane>`).

    .. versionadded:: 2.6

.. method:: PyTabWidget.getWindowGeometry()

    :rtype: :class:`list` of :class:`int`

    Returns the position and the size of the window of this pane, the main window or a floating
    window, as ``[x, y, width, height]``.

    .. versionadded:: 2.6

.. method:: PyTabWidget.setWindowGeometry(x, y, width, height)

    :param x: :class:`int`
    :param y: :class:`int`
    :param width: :class:`int`
    :param height: :class:`int`

    Moves and resizes the window of this pane (see :meth:`getWindowGeometry()<NatronGui.PyTabWidget.getWindowGeometry>`).
    Raises :class:`ValueError` if the size is not positive.

    .. versionadded:: 2.6
