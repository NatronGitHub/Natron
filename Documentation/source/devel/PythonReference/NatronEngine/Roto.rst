.. currentmodule:: NatronEngine
.. _Roto:

Roto
****


Synopsis
--------

This class encapsulates all things related to the Roto and RotoPaint nodes.
See detailed :ref:`description<roto.details>` below.

Functions
^^^^^^^^^

- def :meth:`clearSelection<NatronEngine.Roto.clearSelection>` ()
- def :meth:`createBezier<NatronEngine.Roto.createBezier>` (x, y, time)
- def :meth:`createEllipse<NatronEngine.Roto.createEllipse>` (x, y, diameter, fromCenter, time)
- def :meth:`createLayer<NatronEngine.Roto.createLayer>` ()
- def :meth:`createOpenBezier<NatronEngine.Roto.createOpenBezier>` (x, y, time)
- def :meth:`createRectangle<NatronEngine.Roto.createRectangle>` (x, y, size, time)
- def :meth:`createStroke<NatronEngine.Roto.createStroke>` (type)
- def :meth:`deselectItem<NatronEngine.Roto.deselectItem>` (item)
- def :meth:`getBaseLayer<NatronEngine.Roto.getBaseLayer>` ()
- def :meth:`getItemByName<NatronEngine.Roto.getItemByName>` (name)
- def :meth:`getSelectedItems<NatronEngine.Roto.getSelectedItems>` ()
- def :meth:`selectItem<NatronEngine.Roto.selectItem>` (item)

.. _roto.details:

Detailed Description
--------------------

The Roto class is used by the Roto and RotoPaint nodes.
Its purpose is to manage all layers, shapes and paint strokes.
You can create new shapes with the :func:`createBezier(x,y,time)<NatronEngine.Roto.createBezier>`,
:func:`createEllipse(x,y,diameter,fromCenter,time)<NatronEngine.Roto.createEllipse>` and
:func:`createRectangle(x,y,size,time)<NatronEngine.Roto.createRectangle>` functions.
They return None, and print why, if the shape cannot be created, e.g. if a plug-in that renders
it is not installed. A Roto or RotoPaint node needs the Roto, Merge and Constant plug-ins of openfx-misc:
without them, :meth:`createNode()<NatronEngine.App.createNode>` returns None.

To create a new :doc:`Layer` you can use the :func:`createLayer()<NatronEngine.Roto.createLayer>` function.

As for other :ref:`auto-declared<autoVar>` variables, all shapes in the Roto objects can be
accessed by their script-name, e.g.::

    Roto1.roto.Layer1.Bezier1

.. _roto.mainThread:

The functions that edit the items must be called from the main thread, since the renders use the items on other threads:
in a render callback (*beforeFrameRender*, *afterFrameRender*...) or a Python thread, they raise :class:`RuntimeError`
("... must be called from the main thread"). They are:

- in this class, the *create...()* functions;
- in :doc:`ItemBase`, *setLabel()*, *setLocked()*, *setScriptName()* and *setVisible()*;
- in :doc:`Layer`, *addItem()*, *insertItem()* and *removeItem()*;
- in :doc:`StrokeItem`, *addStroke()*;
- in :doc:`BezierCurve`, *addControlPoint()*, *addControlPointOnSegment()*, *removeControlPointByIndex()*,
  *setCurveFinished()*, *movePointByIndex()*, *moveFeatherByIndex()*, *moveLeftBezierPoint()*,
  *moveRightBezierPoint()*, *setPointAtIndex()*, *setFeatherPointAtIndex()*, *setPointBroken()*,
  *setFeatherPointBroken()*, *setKeyframeInterpolation()* and *setOverlayColor()*.

These work on any thread:

- looking up and reading the items, e.g. with :func:`getItemByName()<NatronEngine.Roto.getItemByName>`,
  :func:`getBaseLayer()<NatronEngine.Roto.getBaseLayer>` and
  :func:`getSelectedItems()<NatronEngine.Roto.getSelectedItems>`;
- in :doc:`BezierCurve`, the functions that set the value of a parameter: *setActivated()*, *setColor()*,
  *setCompositingOperator()*, *setFeatherDistance()*, *setFeatherFallOff()* and *setOpacity()*;
- setting the values of the parameters of an item, e.g. that of
  :func:`getOpacityParam()<NatronEngine.BezierCurve.getOpacityParam>`, with *set()* or *setValueAtTime()*.

Instead of editing a shape in a render callback, animate it before the render, with keyframes on its points (the *time*
of :func:`setPointAtIndex()<NatronEngine.BezierCurve.setPointAtIndex>` or
:func:`movePointByIndex()<NatronEngine.BezierCurve.movePointByIndex>`) or on its parameters, or edit it on the main
thread, before or between the calls to :func:`App.render()<NatronEngine.App.render>`.

.. versionchanged:: 2.6
   The functions of the first list raise :class:`RuntimeError` off the main thread. Before, they edited the items on
   the calling thread, under the renders.

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^



.. method:: Roto.createBezier(x, y, time)


    :param x: :class:`float`
    :param y: :class:`float`
    :param time: :class:`int`
    :rtype: :class:`BezierCurve<NatronEngine.BezierCurve>`

Creates a new :doc:`BezierCurve` with one control point at position (x,y) and a keyframe
at the given *time*. The new shape is not selected (the parameters of a selected item follow the
ones of the Roto node), so its own parameters can be set, and the selection doesn't change (as for
:meth:`createEllipse<NatronEngine.Roto.createEllipse>`,
:meth:`createRectangle<NatronEngine.Roto.createRectangle>` and
:meth:`createStroke<NatronEngine.Roto.createStroke>`).
While no item is selected, a script written for Natron 2.5 still works as it did, because the new shape or
stroke is treated as Natron 2.5 treated the shape it selected. The parameters of the Roto node take the new
item's values and animation and keep their expressions, which the item gets. The values, animation and
expressions that the script then sets on the parameters of the Roto node go to that item, and a parameter of the
node with such an expression reads the item's value, as in Natron 2.5. This lasts until the selection changes, until
the properties panel edits the node, or until the script returns: the outermost script, also when it runs an event
loop meanwhile (:meth:`loadProject<NatronEngine.App.loadProject>`, :meth:`waitForRenders<NatronEngine.App.waitForRenders>`,
a render with a progress bar). After :meth:`createLayer<NatronEngine.Roto.createLayer>` (Natron 2.5 selected the new
layer), no item follows the node: the expressions that the script then sets on the node go to the next shape or
stroke that it makes. If the script makes none, these expressions are not kept, and the error log says so: Natron
2.5 saved them on the node, which no shape followed. Unlike in Natron 2.5, an item keeps the expressions it got once
the script makes another one, as a deselected item does.
The scripts of the files that Natron 2.6 or later writes (a Python project, a PyPlug that it exported) set the
items' own parameters, and don't do that. This includes a ``createInstanceExt()`` function written by hand in a
PyPlug file that Natron 2.6 or later exported: the file's exporter version makes it a script of Natron 2.6.

.. versionchanged:: 2.6
   The new shape is not selected.




.. method:: Roto.createOpenBezier(x, y, time)


    :param x: :class:`float`
    :param y: :class:`float`
    :param time: :class:`int`
    :rtype: :class:`BezierCurve<NatronEngine.BezierCurve>`

Same as :meth:`createBezier<NatronEngine.Roto.createBezier>`, but the new Bezier is open, as those of the
**Pencil Tool** of the Roto and RotoPaint nodes: it is painted along its curve with its brush (e.g. its *brushSize*
parameter), and it is never closed nor filled. It is rendered as soon as it has points: it doesn't need
:func:`setCurveFinished()<NatronEngine.BezierCurve.setCurveFinished>`, which doesn't close it.

.. versionadded:: 2.6




.. method:: Roto.createEllipse(x, y, diameter, fromCenter, time)


    :param x: :class:`float`
    :param y: :class:`float`
    :param diameter: :class:`float`
    :param fromCenter: :class:`bool`
    :param time: :class:`int`
    :rtype: :class:`BezierCurve<NatronEngine.BezierCurve>`

Creates a new ellipse. This is a convenience function that uses :func:`createBezier(x,y,time)<NatronEngine.Roto.createBezier>`
to create a new :doc:`BezierCurve` and then adds 3 other control points to the Bezier so that it forms an
ellipse of the given *diameter*. A new keyframe will be set at the given *time*.
If *fromCenter* is true, then (x,y) is understood to be the coordinates of the center of the ellipse,
otherwise (x,y) is understood to be the position of the top-left point of the smallest enclosing
rectangle of the ellipse.




.. method:: Roto.createLayer()


    :rtype: :class:`Layer<NatronEngine.Layer>`

Creates a new layer, and selects it: the next shapes and strokes are created at its top.




.. method:: Roto.createRectangle(x, y, size, time)


    :param x: :class:`float`
    :param y: :class:`float`
    :param size: :class:`float`
    :param time: :class:`int`
    :rtype: :class:`BezierCurve<NatronEngine.BezierCurve>`


Creates a new rectangle. This is a convenience function that uses :func:`createBezier(x,y,time)<NatronEngine.Roto.createBezier>`
to create a new :doc:`BezierCurve` and then adds 3 other control points to the Bezier so that it forms a
square of the given *size* on each of its sides, whose top-left corner is (*x*, *y*): it spans *x* to
*x* + *size* and *y* - *size* to *y*. A new keyframe will be set at the given *time*.



.. method:: Roto.createStroke(type)


    :param type: :attr:`NatronEngine.Natron.RotoStrokeType`
    :rtype: :class:`StrokeItem<NatronEngine.StrokeItem>`

Creates a new paint stroke of a RotoPaint node, with the brush *type* (e.g.
``NatronEngine.Natron.RotoStrokeType.eRotoStrokeTypeSolid``), at the top of the selected layer (or
of the base layer). It has no line yet: add them with
:meth:`StrokeItem.addStroke()<NatronEngine.StrokeItem.addStroke>`. As for
:meth:`createBezier<NatronEngine.Roto.createBezier>`, the new stroke is not selected, and it returns
None, and prints why, if a plug-in that renders the stroke is not installed. A new Clone stroke clones the
foreground (its ``sourceType`` is ``foreground``), and a new Reveal stroke reveals ``background 2`` (**Bg2**), as
the Clone and Reveal tools do. E.g.::

    stroke = app1.RotoPaint1.getRotoContext().createStroke(NatronEngine.Natron.RotoStrokeType.eRotoStrokeTypeSolid)
    stroke.addStroke([(100, 100, 1, 0), (150, 120, 0.8, 0.05), (200, 160, 0.5, 0.1)])
    stroke.getParam("brushSize").setValue(10)

.. versionadded:: 2.6



.. method:: Roto.getBaseLayer()


    :rtype: :class:`Layer<NatronEngine.Layer>`

Convenience function to access to the base :doc:`Layer`. Note that all shapes should belong
to a :doc:`Layer`, the base layer being the top-level parent of all the hierarchy.




.. method:: Roto.getItemByName(name)


    :param name: :class:`str`
    :rtype: :class:`ItemBase<NatronEngine.ItemBase>`

Returns an item (a :doc:`Layer`, a :doc:`BezierCurve` or a :doc:`StrokeItem`) by its *script-name*. See :ref:`this section<autoVar>` for the details of what is the
*script-name* of an item. E.g::

    app1.Roto1.roto.Layer1.Bezier1 = app1.Roto1.roto.getItemByName("Bezier1")




.. method:: Roto.getSelectedItems()


    :rtype: :class:`sequence`

Returns the items (:doc:`layers<Layer>`, :doc:`Beziers<BezierCurve>` and :doc:`strokes<StrokeItem>`) that are
selected in the Roto panel or in the viewer. E.g::

    for item in app1.Roto1.getRotoContext().getSelectedItems():
        print(item.getScriptName())

.. versionadded:: 2.6




.. method:: Roto.selectItem(item)


    :param item: :class:`ItemBase<NatronEngine.ItemBase>`

Selects *item* (a :doc:`layer<Layer>`, a :doc:`Bezier<BezierCurve>` or a :doc:`stroke<StrokeItem>`), as a click
in the list of the Roto panel does, and keeps the items that are already selected. The parameters of the Roto node
show those of the first selected item, and a selected item's parameters follow them: an item selected next that
has other values keeps them until the node's parameter is changed. A layer is selected alone, without its shapes and
strokes, as :func:`createLayer()<NatronEngine.Roto.createLayer>` leaves a new layer and as a project saves it: select
its items with this function too.
*item* must be an item of this node (ValueError otherwise); None does nothing. Like :func:`deselectItem()
<NatronEngine.Roto.deselectItem>` and :func:`clearSelection()<NatronEngine.Roto.clearSelection>`, it must be called
from the main thread (RuntimeError otherwise). E.g.::

    roto = app1.Roto1.getRotoContext()
    roto.clearSelection()
    roto.selectItem(roto.getItemByName("Bezier1"))

A project saved as Python keeps the selection with this function, as a .ntp project does.

.. versionadded:: 2.6




.. method:: Roto.deselectItem(item)


    :param item: :class:`ItemBase<NatronEngine.ItemBase>`

Deselects *item*, which keeps the values of its parameters. *item* must be an item of this node (ValueError
otherwise); None, or an item that is not selected, does nothing.

.. versionadded:: 2.6




.. method:: Roto.clearSelection()


Deselects all the items of the node, which keep the values of their parameters.

.. versionadded:: 2.6






