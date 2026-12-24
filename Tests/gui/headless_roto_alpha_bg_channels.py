"""The R, G and B that a Roto node does not draw are 0 over an alpha-only Bg, not the Bg's alpha.

The channels that a node does not process (its unchecked R, G, B or A) are copied from its source image
(Image::copyUnProcessedChannels()). An alpha-only source has no colour channels, but its only channel, alpha, was
copied into red: a Roto that draws only A over an alpha-only Bg output the Bg's alpha in red. The reference host's
Roto has no colour channels there, which read as 0. Found by the reference-host conformance tests (Tests/nuke, case
"Roto/output alpha Bg alpha").

With the project setting "Natron 2.5 Alpha to Color" (on in the projects saved by Natron 2.5), the Bg's alpha is in red
again, and G and B are 0, as Natron 2.5 copied it, so that those projects render as they did (#2618).

Skipped when openfx-misc's Roto, Merge and Constant, or openfx-io's WriteOIIO, are not installed, or without OCIO.
"""
import os
import tempfile

import natronheadless

PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.ConstantPlugin",
           "fr.inria.openfx.WriteOIIO")
BG_ALPHA = .3
INSIDE = (50, 50)  # inside the shape
OUTSIDE = (5, 50)  # outside the shape, over the Bg


def render_roto(app, natron25):
    """The (RGB, alpha) pixels at INSIDE and OUTSIDE of a Roto that draws only A over an alpha-only Bg, in a project
    with "Natron 2.5 Alpha to Color" natron25 (set before the nodes are made: it decides the components of the Roto's
    output)."""
    setting = app.getProjectParam("natron25AlphaToColor")
    natronheadless.check(setting is not None, "no natron25AlphaToColor project setting")
    setting.set(natron25)
    bg = app.createNode("net.sf.openfx.ConstantPlugin")
    natronheadless.check(bg is not None, "createNode(Constant) failed")
    bg.getParam("extent").set("project")
    bg.getParam("outputComponents").set("Alpha")
    bg.getParam("color").set(0., 0., 0., BG_ALPHA)
    roto = app.createNode("fr.inria.built-in.Roto")
    natronheadless.check(roto is not None, "createNode(Roto) failed")
    roto.connectInput(0, bg)
    for channel, drawn in (("R", False), ("G", False), ("B", False), ("A", True)):
        roto.getParam("NatronOfxParamProcess" + channel).set(drawn)
    shape = roto.getRotoContext().createRectangle(20., 80., 60., 0.)  # top-left corner and size
    shape.getFeatherDistanceParam().set(0., 0.)
    pixels = {}
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        for components in ("RGB", "Alpha"):
            path = os.path.join(outdir, "roto_%s.pfm" % components)
            writer = app.createWriter(path)
            natronheadless.check(writer is not None, "createWriter(%s) failed" % path)
            writer.connectInput(0, roto)
            writer.getParam("outputComponents").set(components)
            writer.getParam("formatType").set("project")
            app.render(writer, 0, 0)
            natronheadless.check_rendered(path)
            pixels[components] = natronheadless.read_pfm_pixels(path, [INSIDE, OUTSIDE])
            writer.destroy()
    roto.destroy()
    bg.destroy()
    return pixels


def main(app):
    natronheadless.require_plugins(*PLUGINS)
    app.addFormat("rotoAlphaBg 100x100 1")
    app.getProjectParam("outputFormat").set("rotoAlphaBg")
    for natron25 in (False, True):
        pixels = render_roto(app, natron25)
        # the red that the Roto doesn't draw: the Bg's alpha with the setting, inside the shape too
        expected_rgb = (BG_ALPHA if natron25 else 0., 0., 0.)
        for (xy, alpha), rgb, a in zip(((INSIDE, 1.), (OUTSIDE, BG_ALPHA)), pixels["RGB"], pixels["Alpha"]):
            natronheadless.check(all(abs(v - e) < 1e-6 for v, e in zip(rgb, expected_rgb)),
                                 "Natron 2.5 Alpha to Color %s: RGB at %r is %r, expected %r"
                                 % (natron25, xy, rgb, expected_rgb))
            natronheadless.check(abs(a[0] - alpha) < 1e-6, "Natron 2.5 Alpha to Color %s: alpha at %r is %r, expected %r"
                                 % (natron25, xy, a[0], alpha))


natronheadless.run(main)
