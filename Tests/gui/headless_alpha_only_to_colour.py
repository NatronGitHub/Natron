"""An alpha-only image given to a colour input has no colour: R, G and B are 0, not its alpha.

When a node asks for RGB or RGBA from an alpha-only input (Merge asks for RGBA on A and B), the host converts the
image (Image::convertToFormat()). The alpha was copied into R, G and B, so an alpha-only A merged over a plate gave
a white matte, and a Roto drawing RGBA over an alpha-only Bg put the Bg's alpha in R, G and B outside its shape. As
in the reference host, an alpha-only image now has black colour channels: the matte is black and the Roto's colour
is 0 outside the shape.

Skipped when openfx-misc's Roto, Merge and Constant, or openfx-io's WriteOIIO, are not installed, or without OCIO.
"""
import os
import tempfile

import natronheadless

PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.ConstantPlugin",
           "fr.inria.openfx.WriteOIIO")
ALPHA = .7
PLATE = (.2, .4, .6, 1.)
INSIDE = (50, 50)  # inside the Roto shape
OUTSIDE = (5, 50)  # outside the Roto shape


def constant(app, color, alpha_only=False):
    node = app.createNode("net.sf.openfx.ConstantPlugin")
    natronheadless.check(node is not None, "createNode(Constant) failed")
    node.getParam("extent").set("project")
    if alpha_only:
        node.getParam("outputComponents").set("Alpha")
    node.getParam("color").set(*color)
    return node


def render(app, node, outdir, name, points):
    """Returns {"RGB": [...], "Alpha": [...]}: the pixels of node at points."""
    pixels = {}
    for components in ("RGB", "Alpha"):
        path = os.path.join(outdir, "%s_%s.pfm" % (name, components))
        writer = app.createWriter(path)
        natronheadless.check(writer is not None, "createWriter(%s) failed" % path)
        writer.connectInput(0, node)
        writer.getParam("outputComponents").set(components)
        writer.getParam("formatType").set("project")
        app.render(writer, 0, 0)
        natronheadless.check_rendered(path)
        pixels[components] = natronheadless.read_pfm_pixels(path, points)
    return pixels


def check_pixel(what, rgb, alpha, expected):
    got = tuple(rgb) + tuple(alpha)
    natronheadless.check(all(abs(g - e) < 1e-5 for g, e in zip(got, expected)),
                         "%s is %r, expected %r" % (what, got, expected))


def main(app):
    natronheadless.require_plugins(*PLUGINS)
    app.addFormat("alphaToColour 100x100 1")
    app.getProjectParam("outputFormat").set("alphaToColour")

    # an alpha-only A over a plate: a black matte, A's alpha over B
    merge = app.createNode("net.sf.openfx.MergePlugin")
    natronheadless.check(merge is not None, "createNode(Merge) failed")
    merge.connectInput(0, constant(app, PLATE))  # B
    merge.connectInput(1, constant(app, (0., 0., 0., ALPHA), alpha_only=True))  # A

    # a Roto drawing R, G, B and A over an alpha-only Bg
    roto = app.createNode("fr.inria.built-in.Roto")
    natronheadless.check(roto is not None, "createNode(Roto) failed")
    roto.connectInput(0, constant(app, (0., 0., 0., .3), alpha_only=True))
    for channel in "RGBA":
        roto.getParam("NatronOfxParamProcess" + channel).set(True)
    shape = roto.getRotoContext().createRectangle(20., 80., 60., 0.)  # top-left corner and size
    shape.getFeatherDistanceParam().set(0., 0.)

    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        m = render(app, merge, outdir, "merge", [INSIDE])
        r = render(app, roto, outdir, "roto", [INSIDE, OUTSIDE])
    check_pixel("alpha-only A over the plate", m["RGB"][0], m["Alpha"][0],
                tuple(c * (1. - ALPHA) for c in PLATE[:3]) + (1.,))
    check_pixel("Roto RGBA inside the shape", r["RGB"][0], r["Alpha"][0], (1., 1., 1., 1.))
    check_pixel("Roto RGBA over the alpha-only Bg", r["RGB"][1], r["Alpha"][1], (0., 0., 0., .3))


natronheadless.run(main)
