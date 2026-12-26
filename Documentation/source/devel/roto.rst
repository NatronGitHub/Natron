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

Animating shapes
----------------

Edit the shapes on the main thread: in the Script Editor, in a script given to NatronRenderer, or before and between
the calls to :func:`App.render()<NatronEngine.App.render>`. In a :ref:`render callback<renderCallbacks>`
(*beforeFrameRender*, *afterFrameRender*...) or a Python thread, the functions that edit them raise
:class:`RuntimeError` (see :ref:`this list<roto.mainThread>`), since the renders use the shapes on other threads. To
change a shape during a render, animate it before the render, with keyframes on its points.

The functions that move the points take a *time*. With **Enable Auto-Keying** on (the default; it is a button above the
Viewer, see :doc:`/guide/compositing-rotopaint`, saved with the node), they set a keyframe of the shape at that time if
there is none. With it off, they only change an existing keyframe, and do nothing at a frame without one unless
Ripple Edit is on. With **Enable Ripple Edit** on (it is off by default), they also change the other keyframes, even
at a frame without one: :func:`movePointByIndex()<NatronEngine.BezierCurve.movePointByIndex>` moves the point by the
same amount at all the other keyframes, and :func:`setPointAtIndex()<NatronEngine.BezierCurve.setPointAtIndex>` and
:func:`setFeatherPointAtIndex()<NatronEngine.BezierCurve.setFeatherPointAtIndex>` give it the same position at all of
them. Python can't read or change these buttons; a new Roto node, as in the examples below, has the defaults.

For example, this makes a square grow into a tall bar::

    import NatronEngine

    roto = app.createNode("fr.inria.built-in.Roto").getRotoContext()

    # A square with its top-left corner at (100,150), and a keyframe at frame 1.
    # Its points are, in order: top-left, top-right, bottom-right and bottom-left.
    bar = roto.createRectangle(100, 150, 50, 1)

    # At frame 25, the two points at the top are 200 pixels higher
    for index in (0, 1):
        bar.movePointByIndex(index, 25, 0, 200)

    # Grow at a constant speed: the keyframes are smooth by default
    linear = NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeLinear
    for time in bar.getKeyframes():
        bar.setKeyframeInterpolation(time, linear)

:func:`movePointByIndex(index,time,dx,dy)<NatronEngine.BezierCurve.movePointByIndex>` moves a point from its position at
*time*, and, with **Enable Feather-Link** on (the default), its feather point with it. Its *dx* and *dy* are
applied after the shape's transform (below), on the drawn shape. To give the positions themselves, e.g. if a function
computes them for each frame, use
:func:`setPointAtIndex(index,time,x,y,lx,ly,rx,ry)<NatronEngine.BezierCurve.setPointAtIndex>`, which takes the
position before the shape's transform. It doesn't move the feather point, so set that one too with
:func:`setFeatherPointAtIndex(index,time,x,y,lx,ly,rx,ry)<NatronEngine.BezierCurve.setFeatherPointAtIndex>`::

    import math

    # The top of the bar goes up and down between frames 26 and 50
    for time in range(26, 51):
        y = 350 + 50 * math.sin(2 * math.pi * (time - 25) / 25)
        for index, x in ((0, 100), (1, 150)):
            # the tangents are on the point, for a sharp corner
            bar.setPointAtIndex(index, time, x, y, x, y, x, y)
            bar.setFeatherPointAtIndex(index, time, x, y, x, y, x, y)

To move, rotate or scale a whole shape, animate the parameters of its transform instead (``translate``, ``rotate``,
``scale`` and ``center``)::

    translate = bar.getParam("translate")
    translate.setValueAtTime(0, 1, 0)
    translate.setValueAtTime(300, 50, 0)
