.. _rotoscopy:

Using the rotoscoping functionalities
=====================================

All rotoscoping functionalities are gathered in the :ref:`Roto<Roto>` class.
The Roto and RotoPaint nodes have a :ref:`Roto<Roto>` object.
The :ref:`Roto<Roto>` object is :ref:`auto-declared<autoVar>` by Natron and can be accessed
as an attribute of the node::

    app.Roto1.roto
    app.RotoPaint1.roto

The items in the :ref:`Roto<Roto>` object belong to 3 classes:

* :ref:`BezierCurve<BezierCurve>`: a single shape, may it be an ellipse, a rectangle or a Bezier.
* :ref:`StrokeItem<StrokeItem>`: a paint stroke of a RotoPaint node (see :func:`createStroke(type)<NatronEngine.Roto.createStroke>`).
* :ref:`Layer<Layer>`: a container for the other items and layers.

:ref:`Beziers<BezierCurve>` and :ref:`layers<Layer>` can be accessed via their script-name directly::

    app.Roto1.roto.Layer1.Bezier1

The *script-name* of the roto items can be found in the :ref:`settings panel<rotoScriptName>` of the Roto node.


Moving items within layers
---------------------------

In Natron, all the items in a layer are rendered from top to bottom, meaning the bottom-most items will always
appear on top of the others.

You can re-organize the tree using the functions available in the :ref:`Layer<Layer>` class.

.. warning::

    Removing an item from a layer or inserting it in a layer will change the auto-declared variable, e.g.::

        fromLayer = app.Roto1.roto.Layer1
        toLayer = app.Roto1.roto.Layer2
        item = app.Roto1.roto.Layer1.Bezier1
        toLayer.addItem(item)

        # Now item is referenced from app.Roto1.roto.Layer2.Bezier1

Creating layers
----------------

To create a new :ref:`Layer<Layer>`, use the :func:`createLayer()<NatronEngine.Roto.createLayer>` function made available by the :ref:`Roto<Roto>` class.

Creating shapes
----------------

To create a new :ref:`BezierCurve<BezierCurve>`, use one of the following functions made available by the :ref:`Roto<Roto>` class:

* :func:`createBezier(x,y,time)<NatronEngine.Roto.createBezier>`
* :func:`createOpenBezier(x,y,time)<NatronEngine.Roto.createOpenBezier>`, for a curve painted with a brush, which is never closed
* :func:`createEllipse(x,y,diameter,fromCenter,time)<NatronEngine.Roto.createEllipse>`
* :func:`createRectangle(x,y,size,time)<NatronEngine.Roto.createRectangle>`

Once created, the Bezier will have at least 1 control point (4 for ellipses and rectangles) and one keyframe
at the time specified in parameter.

A Bezier initially is in an *opened* state, meaning it doesn't produce a shape yet (unless it is a rectangle or ellipse).
At this stage you can then add control points using the :func:`addControlPoint(x,y)<NatronEngine.BezierCurve.addControlPoint>`
function.
Once you're done adding control points, call the function :func:`setCurveFinished(finished)<NatronEngine.BezierCurve.setCurveFinished>`
to close the shape by connecting the last control point with the first.
An open Bezier, made by :func:`createOpenBezier(x,y,time)<NatronEngine.Roto.createOpenBezier>`, is never closed: it is rendered as soon as it has points.

Once finished, you can refine the Bezier curve by adding control points with the :func:`addControlPointOnSegment(index,t)<NatronEngine.BezierCurve.addControlPointOnSegment>` function.
You can then move and remove control points of the Bezier.

A Bezier curve has several properties that the API allows you to modify:

    * opacity
    * color
    * feather distance
    * feather fall-off
    * enable state
    * overlay color
    * compositing operator

Most of them are available via a :ref:`parameter<Param>`, e.g.::

    colorParam = bezier.getColorParam()
    bezierColor = colorParam.get(time)
