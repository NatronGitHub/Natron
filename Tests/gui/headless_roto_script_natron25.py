"""A script written for Natron 2.5 sets the shape that it just made through the parameters of the Roto node, as in
Natron 2.5 (#3156, #2389).

Natron 2.5 selected each shape that Roto.createBezier() and the other create*() functions made, so that it followed
the parameters of the node until the selection changed: scripts set its Center or its Opacity on the node (as
natron-python-scripting's roundedSquare.py does, after Layer.addItem()), or an expression (as the scripts that 2.5's
PyPlug exporter wrote). Natron 2.6 doesn't select a shape that a script makes, so that the script can set the
shape's own parameters; with no shape selected, it does what 2.5's selection did: the node's parameters take the new
shape's values and keyframes and keep their expressions, which the shape gets, and what the script then sets on the
node goes to that shape, until the selection changes or the script returns. After createLayer() (2.5 selected the
layer) no shape follows the node, which keeps the expressions set then for the next shape. Natron 2.5.0 renders
these cases so, with one difference: a shape made before another keeps its copy of the node's expression, as a
deselected shape does in 2.6 (2.5.0 dropped it). Every case runs, and the failed checks are reported together.
Skipped without openfx-misc's Roto.
"""
import natronheadless
from natronheadless import check

failures = []


def expect(condition, message):
    """Records a failed check, so that a run reports all of them."""
    if not condition:
        failures.append(message)


def square(context, name, x):
    """A closed four-point shape named name, made as the scripts of Natron 2.5 made them."""
    shape = context.createBezier(x, 300., 1)
    check(shape is not None, "createBezier() failed")
    for px, py in ((x + 200., 300.), (x + 200., 500.), (x, 500.)):
        shape.addControlPoint(px, py)
    shape.setCurveFinished(True)
    shape.setScriptName(name)
    return shape


def expression(param):
    return param.getExpression(0)[0]


def rectangle(context, x):
    """A shape made as in the probes of Natron 2.5.0: Roto.createRectangle()."""
    shape = context.createRectangle(x, 0., 100., 0)
    check(shape is not None, "createRectangle() failed")
    return shape


def node_expression_after_add_item(app):
    """The node's expression after createBezier() and Layer.addItem()."""
    roto = app.createNode("fr.inria.built-in.Roto")
    context = roto.getRotoContext()
    s1 = square(context, "S1", 100.)
    context.getBaseLayer().addItem(s1)
    expect(roto.getParam("translate").setExpression("frame * 10", False, 0), "setExpression() refused the expression")
    translate = s1.getParam("translate")
    expect(expression(translate) == "frame * 10", "S1: Translate expression %r" % expression(translate))
    expect(translate.getValueAtTime(20, 0) == 200., "S1: Translate %g at frame 20" % translate.getValueAtTime(20, 0))


def values_of_rounded_square(app):
    """As natron-python-scripting's roundedSquare.py: the node's Center, one dimension at a time, and its Opacity."""
    roto2 = app.createNode("fr.inria.built-in.Roto")
    context2 = roto2.getRotoContext()
    s2 = square(context2, "S2", 100.)
    context2.getBaseLayer().addItem(s2)
    roto2.getParam("center").setValue(321., 0)
    roto2.getParam("center").setValue(123., 1)
    roto2.getParam("opacity").setValue(0.5)
    center = s2.getParam("center")
    expect((center.getValue(0), center.getValue(1)) == (321., 123.),
           "S2: Center %r" % ((center.getValue(0), center.getValue(1)),))
    expect(s2.getParam("opacity").getValue() == 0.5, "S2: Opacity %g" % s2.getParam("opacity").getValue())
    # copied, not linked: the shape keeps them once the node's parameters change with another shape selected
    other = square(context2, "Other", 600.)
    context2.selectItem(other)
    roto2.getParam("opacity").setValue(0.25)
    expect(s2.getParam("opacity").getValue() == 0.5,
           "S2 after a selection: Opacity %g" % s2.getParam("opacity").getValue())
    expect(other.getParam("opacity").getValue() == 0.25,
           "the selected shape: Opacity %g" % other.getParam("opacity").getValue())
    context2.clearSelection()
    roto2.getParam("opacity").setValue(0.75)
    expect(other.getParam("opacity").getValue() == 0.25,
           "the deselected shape: Opacity %g" % other.getParam("opacity").getValue())


def expression_after_create_layer(app):
    """A layer made after the last shape: Natron 2.5 selected the layer, the shape followed nothing, and the node kept
    the expression set then, which the next shape got."""
    roto3 = app.createNode("fr.inria.built-in.Roto")
    context3 = roto3.getRotoContext()
    s3 = square(context3, "S3", 100.)
    context3.createLayer()
    expect(roto3.getParam("translate").setExpression("frame * 10", False, 0),
           "after createLayer(): setExpression() refused the expression")
    roto3.getParam("opacity").setValue(0.5)
    expect(expression(s3.getParam("translate")) == "",
           "S3: Translate expression %r" % expression(s3.getParam("translate")))
    expect(s3.getParam("opacity").getValue() == 1., "S3: Opacity %g" % s3.getParam("opacity").getValue())
    s4 = square(context3, "S4", 400.)
    translate4 = s4.getParam("translate")
    expect(translate4.getValueAtTime(20, 0) == 200., "S4: Translate %g at frame 20" % translate4.getValueAtTime(20, 0))
    expect(s4.getParam("opacity").getValue() == 1.,
           "S4: Opacity %g (the node took S4's)" % s4.getParam("opacity").getValue())


def keyframes_for_two_shapes(app):
    """Keyframes set on the node for one shape, then for the next: the next has its own only."""
    roto6 = app.createNode("fr.inria.built-in.Roto")
    context6 = roto6.getRotoContext()
    k1 = rectangle(context6, 0.)
    opacity6 = roto6.getParam("opacity")
    opacity6.setValueAtTime(0.2, 0, 0)
    opacity6.setValueAtTime(0.4, 10, 0)
    k2 = rectangle(context6, 200.)
    opacity6.setValueAtTime(0.9, 20, 0)
    p1, p2 = k1.getOpacityParam(), k2.getOpacityParam()
    expect(p1.getNumKeys(0) == 2 and (p1.getValueAtTime(0, 0), p1.getValueAtTime(10, 0)) == (0.2, 0.4),
           "R6 first shape: %d keys, %g at 0, %g at 10"
           % (p1.getNumKeys(0), p1.getValueAtTime(0, 0), p1.getValueAtTime(10, 0)))
    expect(p2.getNumKeys(0) == 1 and [p2.getValueAtTime(t, 0) for t in (0, 10, 20)] == [0.9] * 3,
           "R6 second shape: %d keys, %r at 0, 10, 20"
           % (p2.getNumKeys(0), [p2.getValueAtTime(t, 0) for t in (0, 10, 20)]))
    # then an expression for the second shape, which the third gets, under the value set on the node for the third
    feather6 = roto6.getParam("feather")
    feather6.setExpression("frame * 10", False, 0)
    k3 = rectangle(context6, 400.)
    feather6.setValue(5., 0)
    expect(k3.getFeatherDistanceParam().getValueAtTime(20, 0) == 200.,
           "R6 third shape: Feather %g at frame 20" % k3.getFeatherDistanceParam().getValueAtTime(20, 0))
    # (2.5.0: 1.5, the default; 2.6 keeps the copy, as for a deselected shape)
    expect(k2.getFeatherDistanceParam().getValueAtTime(20, 0) == 200.,
           "R6 second shape: Feather %g at frame 20" % k2.getFeatherDistanceParam().getValueAtTime(20, 0))


def expression_for_two_shapes(app):
    """The node's expression set for one shape renders on the next, and the node shows the next shape's values."""
    roto7 = app.createNode("fr.inria.built-in.Roto")
    context7 = roto7.getRotoContext()
    e1 = rectangle(context7, 0.)
    feather7 = roto7.getParam("feather")
    feather7.setExpression("frame * 10", False, 0)
    # the node's parameter reads the value of its expression, as in Natron 2.5
    expect(feather7.getValueAtTime(20, 0) == 200., "R7 node: Feather %g at frame 20" % feather7.getValueAtTime(20, 0))
    opacity7 = roto7.getParam("opacity")
    opacity7.setValue(0.3, 0)
    e2 = rectangle(context7, 200.)
    expect(e2.getFeatherDistanceParam().getValueAtTime(20, 0) == 200.,
           "R7 second shape: Feather %g at frame 20" % e2.getFeatherDistanceParam().getValueAtTime(20, 0))
    expect(e2.getOpacityParam().getValue(0) == 1., "R7 second shape: Opacity %g" % e2.getOpacityParam().getValue(0))
    expect(opacity7.getValue(0) == 1., "R7 node: Opacity %g (the second shape's)" % opacity7.getValue(0))
    expect(feather7.getValueAtTime(20, 0) == 200.,
           "R7 node, second shape: Feather %g at frame 20" % feather7.getValueAtTime(20, 0))
    expect(e1.getOpacityParam().getValue(0) == 0.3, "R7 first shape: Opacity %g" % e1.getOpacityParam().getValue(0))
    # (2.5.0: 1.5, the default; 2.6 keeps the copy, as for a deselected shape)
    expect(e1.getFeatherDistanceParam().getValueAtTime(20, 0) == 200.,
           "R7 first shape: Feather %g at frame 20" % e1.getFeatherDistanceParam().getValueAtTime(20, 0))


def main(app):
    natronheadless.require_plugins("net.sf.openfx.RotoPlugin")
    for case in (node_expression_after_add_item, values_of_rounded_square, expression_after_create_layer,
                 keyframes_for_two_shapes, expression_for_two_shapes):
        try:
            case(app)
        except Exception as e:  # a case that can't run (an API that it lacks) fails alone
            failures.append("%s: %s: %s" % (case.__name__, type(e).__name__, e))
    check(not failures, "%d failed checks:\n%s" % (len(failures), "\n".join(failures)))


natronheadless.run(main)
