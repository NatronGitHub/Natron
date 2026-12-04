"""A Roto that draws only A and has no colour input outputs an alpha-only image, as in the reference host.

With R, G and B unchecked and no Bg, or an alpha-only Bg, the Roto has no colour to output: its output is
alpha-only, and merged over a plate it gives a black matte, (0, 0, 0, 1) inside the shape. With an RGBA Bg it
outputs RGBA (the Bg's colour passes through), and a Roto drawing R, G, B and A outputs a white shape.

Skipped when openfx-misc's Roto, Merge and Constant, or openfx-io's WriteOIIO, are not installed, or without OCIO.
"""
import os
import tempfile

import natronheadless

PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.ConstantPlugin",
           "fr.inria.openfx.WriteOIIO")
PLATE = (.2, .4, .6, 1.)
INSIDE = (50, 50)  # inside the shape


def output_components(node):
    """The number of components of the colour plane of the output of node."""
    for layer in node.getAvailableLayers(-1):
        if layer.getLayerName() == "Color":
            return layer.getNumComponents()
    raise AssertionError("%s has no colour plane" % node.getScriptName())


def pixel(app, node, outdir, name):
    """The RGBA pixel of node inside the shape."""
    rgba = []
    for components in ("RGB", "Alpha"):
        path = os.path.join(outdir, "%s_%s.pfm" % (name, components))
        writer = app.createWriter(path)
        natronheadless.check(writer is not None, "createWriter(%s) failed" % path)
        writer.connectInput(0, node)
        writer.getParam("outputComponents").set(components)
        writer.getParam("formatType").set("project")
        app.render(writer, 0, 0)
        natronheadless.check_rendered(path)
        rgba.extend(natronheadless.read_pfm_pixels(path, [INSIDE])[0])
    return tuple(rgba)


def main(app):
    natronheadless.require_plugins(*PLUGINS)
    app.addFormat("rotoAlphaOnly 100x100 1")
    app.getProjectParam("outputFormat").set("rotoAlphaOnly")
    plate = app.createNode("net.sf.openfx.ConstantPlugin")
    natronheadless.check(plate is not None, "createNode(Constant) failed")
    plate.getParam("extent").set("project")
    plate.getParam("color").set(*PLATE)
    cases = (  # (Bg, R G B drawn, components, pixel inside, Roto over the plate inside)
        ("none", False, 1, (0., 0., 0., 1.), (0., 0., 0., 1.)),
        ("alpha", False, 1, (0., 0., 0., 1.), (0., 0., 0., 1.)),
        ("rgba", False, 4, (.1, .2, .3, 1.), (.1, .2, .3, 1.)),
        ("none", True, 4, (1., 1., 1., 1.), (1., 1., 1., 1.)),
        ("alpha", True, 4, (1., 1., 1., 1.), (1., 1., 1., 1.)),
    )
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        for i, (bg_kind, colour, n_comps, inside, merged) in enumerate(cases):
            what = "Roto with %s Bg, %s" % (bg_kind, "R G B A drawn" if colour else "only A drawn")
            roto = app.createNode("fr.inria.built-in.Roto")
            natronheadless.check(roto is not None, "createNode(Roto) failed")
            if bg_kind != "none":
                bg = app.createNode("net.sf.openfx.ConstantPlugin")
                bg.getParam("extent").set("project")
                if bg_kind == "alpha":
                    bg.getParam("outputComponents").set("Alpha")
                    bg.getParam("color").set(0., 0., 0., .3)
                else:
                    bg.getParam("color").set(.1, .2, .3, .5)
                roto.connectInput(0, bg)
            for channel, drawn in (("R", colour), ("G", colour), ("B", colour), ("A", True)):
                roto.getParam("NatronOfxParamProcess" + channel).set(drawn)
            shape = roto.getRotoContext().createRectangle(20., 80., 60., 0.)  # top-left corner and size
            shape.getFeatherDistanceParam().set(0., 0.)
            merge = app.createNode("net.sf.openfx.MergePlugin")
            merge.connectInput(0, plate)  # B
            merge.connectInput(1, roto)  # A
            got = output_components(roto)
            natronheadless.check(got == n_comps, "%s: %d output components, expected %d" % (what, got, n_comps))
            for node, expected, tag in ((roto, inside, "inside the shape"), (merge, merged, "over the plate")):
                got = pixel(app, node, outdir, "case%d_%s" % (i, node.getScriptName()))
                natronheadless.check(all(abs(g - e) < 1e-5 for g, e in zip(got, expected)),
                                     "%s, %s: %r, expected %r" % (what, tag, got, expected))


natronheadless.run(main)
