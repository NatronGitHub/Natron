"""The R, G and B that a Roto node does not draw are 0 over an alpha-only Bg, not the Bg's alpha.

The channels that a node does not process (its unchecked R, G, B or A) are copied from its source image
(Image::copyUnProcessedChannels()). An alpha-only source has no colour channels, but its only channel, alpha, was
copied into red: a Roto that draws only A over an alpha-only Bg output the Bg's alpha in red. The reference host's
Roto has no colour channels there, which read as 0. Found by the reference-host conformance tests (Tests/nuke, case
"Roto/output alpha Bg alpha").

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


def main(app):
    natronheadless.require_plugins(*PLUGINS)
    app.addFormat("rotoAlphaBg 100x100 1")
    app.getProjectParam("outputFormat").set("rotoAlphaBg")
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
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        pixels = {}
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
    for (xy, alpha), rgb, a in zip(((INSIDE, 1.), (OUTSIDE, BG_ALPHA)), pixels["RGB"], pixels["Alpha"]):
        natronheadless.check(all(abs(v) < 1e-6 for v in rgb), "RGB at %r is %r, expected 0" % (xy, rgb))
        natronheadless.check(abs(a[0] - alpha) < 1e-6, "alpha at %r is %r, expected %r" % (xy, a[0], alpha))


natronheadless.run(main)
