"""Shapes and paint strokes made with Python render with the parameters the script gives them.

- Roto.createBezier() and the other create*() functions don't select the new item: the parameters of a selected item
  follow the panel of the node, so what the script set (a stroke's colour and lifetime, a shape's operator) was not
  rendered while the item stayed selected: a stroke made by a script was not drawn at all (issue #2389).
- A compositing operator set from Python is the one the node uses, also when all the items share one Merge node
  (RotoContext::refreshRotoPaintTree(), issue #2390).
- "Pressure alters opacity" makes a hard brush (hardness 1) lighter where the pressure is low, as it does a soft
  one (issue #2391).
- Roto.createStroke() makes a Sharpen stroke, with its Brush effect (the size of the blur of its unsharp mask, #1909);
  before RotoPaint could render one, it raised NotImplementedError instead of aborting (issue #2392).

Skipped when openfx-misc's Roto, Merge, Constant and SharpenCImg, or openfx-io's WriteOIIO, are not installed, or
without OCIO.
"""
import os
import tempfile

import NatronEngine
import natronheadless
from natronheadless import check

PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.ConstantPlugin",
           "net.sf.cimg.CImgSharpen", "fr.inria.openfx.WriteOIIO")
STROKE = NatronEngine.Natron.RotoStrokeType
BG = (0.1, 0.2, 0.3)
FRAME = 1


def rotopaint(app, plugin_id):
    """A Roto or RotoPaint node drawing R, G, B and A over a constant background."""
    node = app.createNode(plugin_id)
    check(node is not None, "createNode(%s) failed" % plugin_id)
    for c in "RGBA":
        node.getParam("NatronOfxParamProcess" + c).set(True)
    bg = app.createNode("net.sf.openfx.ConstantPlugin")
    bg.getParam("color").set(BG[0], BG[1], BG[2], 1.)
    node.connectInput(0, bg)
    return node


def pixel(app, node, outdir, name, xy):
    """The RGB of the render of node at xy."""
    path = os.path.join(outdir, name + ".pfm")
    writer = app.createWriter(path)
    check(writer is not None, "createWriter(%s) failed" % path)
    writer.connectInput(0, node)
    writer.getParam("outputComponents").set("RGB")
    writer.getParam("formatType").set("project")
    app.render(writer, FRAME, FRAME)
    natronheadless.check_rendered(path)
    return natronheadless.read_pfm_pixels(path, [xy])[0]


def set_option(param, option):
    """Sets a choice parameter of a shape or stroke to option."""
    options = list(param.getOptions())
    check(option in options, "no option %s in %s" % (option, options))
    param.set(options.index(option))


def check_stroke_parameters(app, outdir):
    """A new stroke is not selected, and is drawn with the colour and lifetime that the script gave it."""
    node = rotopaint(app, "fr.inria.built-in.RotoPaint")
    roto = node.getRotoContext()
    stroke = roto.createStroke(STROKE.eRotoStrokeTypeSolid)
    check(stroke.addStroke([(100. + 10 * i, 100., 1., 0.01 * i) for i in range(11)]), "addStroke failed")
    check(not roto.getSelectedItems(), "createStroke() selected the stroke")
    set_option(stroke.getParam("lifeTime"), "All")
    stroke.getParam("color").set(1., 0.5, 0.25, 1.)
    stroke.getParam("brushSize").set(20.)
    stroke.getParam("brushHardness").set(1.)
    got = pixel(app, node, outdir, "stroke", (150, 100))
    check(natronheadless.near(got, (1., 0.5, 0.25)),
          "the stroke is %r, expected (1, 0.5, 0.25) (background %r)" % (got, BG))
    bezier = roto.createBezier(10., 10., FRAME)
    check(not roto.getSelectedItems(), "createBezier() selected the shape")
    bezier.setCurveFinished(True)
    roto.createEllipse(500., 500., 100., True, FRAME)
    check(not roto.getSelectedItems(), "createEllipse() selected the shape")
    roto.createRectangle(600., 600., 50., FRAME)
    check(not roto.getSelectedItems(), "createRectangle() selected the shape")


def check_operator(app, outdir):
    """A shape whose operator is set to plus from Python is added to the background."""
    node = rotopaint(app, "fr.inria.built-in.Roto")
    rect = node.getRotoContext().createRectangle(100., 300., 200., FRAME)  # top-left corner and size
    rect.setFeatherDistance(0., FRAME)
    rect.setColor(FRAME, 0.5, 0.25, 0.125)
    set_option(rect.getCompositingOperatorParam(), "plus")
    got = pixel(app, node, outdir, "plus", (200, 200))
    want = (BG[0] + 0.5, BG[1] + 0.25, BG[2] + 0.125)
    check(natronheadless.near(got, want), "plus gave %r, expected %r" % (got, want))


def check_pressure_opacity(app, outdir):
    """A hard brush at pressure 0.25, with pressure altering the opacity and no build-up, has opacity 0.25."""
    node = rotopaint(app, "fr.inria.built-in.RotoPaint")
    stroke = node.getRotoContext().createStroke(STROKE.eRotoStrokeTypeSolid)
    check(stroke.addStroke([(100. + 10 * i, 100., 0.25, 0.01 * i) for i in range(11)]), "addStroke failed")
    set_option(stroke.getParam("lifeTime"), "All")
    stroke.getParam("color").set(1., 1., 1., 1.)
    stroke.getParam("brushSize").set(20.)
    stroke.getParam("brushHardness").set(1.)
    stroke.getParam("pressureOpacity").set(True)
    stroke.getParam("buildUp").set(False)  # the dabs don't add up: the stroke has the opacity of one dab
    got = pixel(app, node, outdir, "pressure", (150, 100))
    want = tuple(0.25 + 0.75 * b for b in BG)
    # a new stroke has the brush of the reference host, in floating point: the tolerance is only slack
    check(natronheadless.near(got, want, 2. / 255), "pressure 0.25 gave %r, expected %r" % (got, want))


def check_sharpen(app):
    """createStroke(Sharpen) makes a Sharpen stroke, with a Brush effect."""
    roto = app.createNode("fr.inria.built-in.RotoPaint").getRotoContext()
    stroke = roto.createStroke(STROKE.eRotoStrokeTypeSharpen)
    check(stroke is not None, "createStroke(Sharpen) made no stroke")
    check(stroke.getParam("brushEffect") is not None, "the Sharpen stroke has no Brush effect")


def main(app):
    """Checks each behaviour of the module docstring."""
    natronheadless.require_plugins(*PLUGINS)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        check_stroke_parameters(app, outdir)
        check_operator(app, outdir)
        check_pressure_opacity(app, outdir)
    check_sharpen(app)


natronheadless.run(main)
