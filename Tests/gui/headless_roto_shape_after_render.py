"""A change of the shapes of a Roto node made from Python after a render is in the next render.

The hash of a Roto node, which keys its cached images, did not depend on its shapes: the viewer and the properties
panel make it change after each edit (RotoContext::evaluateChange()), but a shape created, removed or changed from
Python after a render was missing from the next render, which was the cached image of the previous one.

Skipped when openfx-misc's Roto and Merge, or openfx-io's WriteOIIO, are not installed, or without OCIO.
"""
import os
import tempfile

import natronheadless

PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "fr.inria.openfx.WriteOIIO")
FIRST = (50, 50)  # inside the first shape
SECOND = (90, 90)  # inside the second shape
WHITE = (1., 1., 1., 1.)
NOTHING = (0., 0., 0., 0.)


def render(app, node, outdir):
    """The RGBA pixels of node inside the two shapes."""
    pixels = [[], []]
    for components in ("RGB", "Alpha"):
        path = os.path.join(outdir, "after_render_%s.pfm" % components)
        if os.path.exists(path):
            os.remove(path)
        writer = app.createWriter(path)
        natronheadless.check(writer is not None, "createWriter(%s) failed" % path)
        writer.connectInput(0, node)
        writer.getParam("outputComponents").set(components)
        writer.getParam("formatType").set("project")
        app.render(writer, 0, 0)
        natronheadless.check_rendered(path)
        for pixel, value in zip(pixels, natronheadless.read_pfm_pixels(path, [FIRST, SECOND])):
            pixel.extend(value)
        writer.destroy()
    return [tuple(p) for p in pixels]


def check_render(app, node, outdir, what, expected):
    for where, got, exp in zip(("first", "second"), render(app, node, outdir), expected):
        natronheadless.check(all(abs(g - e) < 1e-5 for g, e in zip(got, exp)),
                             "%s: inside the %s shape %r, expected %r" % (what, where, got, exp))


def main(app):
    natronheadless.require_plugins(*PLUGINS)
    app.addFormat("rotoAfterRender 100x100 1")
    app.getProjectParam("outputFormat").set("rotoAfterRender")
    roto = app.createNode("fr.inria.built-in.Roto")
    natronheadless.check(roto is not None, "createNode(Roto) failed")
    for channel in "RGBA":
        roto.getParam("NatronOfxParamProcess" + channel).set(True)
    context = roto.getRotoContext()
    first = context.createRectangle(20., 80., 60., 0.)  # top-left corner and size
    first.getFeatherDistanceParam().set(0., 0.)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        check_render(app, roto, outdir, "one shape", (WHITE, NOTHING))
        second = context.createRectangle(85., 95., 10., 0.)
        second.getFeatherDistanceParam().set(0., 0.)
        check_render(app, roto, outdir, "a shape created after the render", (WHITE, WHITE))
        first.getOpacityParam().set(.5)  # the first shape is not selected
        check_render(app, roto, outdir, "the opacity of the first shape changed", ((.5, .5, .5, .5), WHITE))
        context.getBaseLayer().removeItem(second)
        check_render(app, roto, outdir, "the second shape removed", ((.5, .5, .5, .5), NOTHING))


natronheadless.run(main)
