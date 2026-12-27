.. currentmodule:: NatronEngine
.. _ItemBase:

ItemBase
********


**Inherited by:** :doc:`BezierCurve`, :doc:`Layer`, :doc:`StrokeItem`

Synopsis
--------

This is an abstract class that serves as a base class for :doc:`Layer`, :doc:`BezierCurve` and :doc:`StrokeItem`.
See :ref:`detailed<itemBase.details>` description...

Functions
^^^^^^^^^

- def :meth:`getLabel<NatronEngine.ItemBase.getLabel>` ()
- def :meth:`getLocked<NatronEngine.ItemBase.getLocked>` ()
- def :meth:`getLockedRecursive<NatronEngine.ItemBase.getLockedRecursive>` ()
- def :meth:`getParentLayer<NatronEngine.ItemBase.getParentLayer>` ()
- def :meth:`getParam<NatronEngine.ItemBase.getParam>` (name)
- def :meth:`getScriptName<NatronEngine.ItemBase.getScriptName>` ()
- def :meth:`getVisible<NatronEngine.ItemBase.getVisible>` ()
- def :meth:`setLabel<NatronEngine.ItemBase.setLabel>` (name)
- def :meth:`setLocked<NatronEngine.ItemBase.setLocked>` (locked)
- def :meth:`setScriptName<NatronEngine.ItemBase.setScriptName>` (name)
- def :meth:`setVisible<NatronEngine.ItemBase.setVisible>` (activated)

.. _itemBase.details:

Detailed Description
--------------------

This class gathers all common functions to both :doc:`layers<Layer>` and :doc:`beziers<BezierCurve>`.
An item has both a *script-name* and *label*. The *script-name* uniquely identifies an item
within a roto node, while several items can have the same *label*.
The parameters of a shape or a paint stroke, which :meth:`getParam()<NatronEngine.ItemBase.getParam>` returns, take
expressions, which read the item as **thisItem** (see :ref:`the expressions of Roto shapes<rotoItemExpressions>`).

The functions that edit the items raise :class:`RuntimeError` off the main thread: see :ref:`here<roto.mainThread>`.

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^


.. method:: ItemBase.getLabel()


    :rtype: :class:`str`

Returns the label of the item, has visible in the table of the settings panel.




.. method:: ItemBase.getLocked()


    :rtype: :class:`bool`

Returns whether this item is locked or not. When locked the item is no longer editable by
the user.




.. method:: ItemBase.getLockedRecursive()


    :rtype: :class:`bool`

Returns whether this item is locked or not. Unlike :func:`getLocked()<NatronEngine.ItemBase.getLocked>`
this function looks parent layers recursively to find out if the item should be locked.




.. method:: ItemBase.getParentLayer()


    :rtype: :class:`Layer<NatronEngine.Layer>`

Returns the parent :doc:`layer<Layer>` of the item. All items must have a parent layer,
except the base layer.

.. method:: ItemBase.getParam(name)


    :param name: :class:`str`
    :rtype: :class:`Param<NatronEngine.Param>`


Returns a :doc:`parameter<Param>` by its script-name or None if
no such parameter exists.



.. method:: ItemBase.getScriptName()


    :rtype: :class:`str`

Returns the *script-name* of the item. The script-name is unique for each items in a roto
node.




.. method:: ItemBase.getVisible()


    :rtype: :class:`bool`

Returns whether the item is visible or not. On the user interface, this corresponds to the
small *eye*. When hidden, an item will no longer have its overlay painted on the viewer,
but it will still render in the image.




.. method:: ItemBase.setLabel(name)


    :param name: :class:`str`

Set the item's label.




.. method:: ItemBase.setLocked(locked)


    :param locked: :class:`bool`

Set whether the item should be locked or not. See :func:`getLocked()<NatronEngine.ItemBase.getLocked>`.




.. method:: ItemBase.setScriptName(name)


    :param name: :class:`str`
    :rtype: :class:`bool`

Set the script-name of the item. You should never call it yourself as Natron chooses 
automatically a unique script-name for each item. However this function is made available
for internal technicalities, but be aware that changing the script-name of an item
can potentially break other scripts relying on it.




.. method:: ItemBase.setVisible(activated)


    :param activated: :class:`bool`

Set whether the item should be visible in the Viewer. See :func:`getVisible()<NatronEngine.ItemBase.getVisible>`.





