"""A value set from Python on a parameter of a selected Roto shape is the shape's value, and it renders.

While a shape is selected (a new shape is), its parameters follow the Roto node's parameters of the same name, which
the GUI edits. A value set on the shape's parameter itself, such as shape.getColorParam().set(r, g, b, a), was hidden
by the node's: it read back unchanged and the shape rendered with its old colour and opacity. Values set at a frame
(keyframes) already reached the node's parameters.

Skipped when openfx-misc's Roto and Merge, or openfx-io's WriteOIIO, are not installed, or without OCIO.
"""
import os
import tempfile

import natronheadless

PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "fr.inria.openfx.WriteOIIO")
COLOR = (.1, .2, .3)
OPACITY = .5
INSIDE = (50, 50)  # inside the first shape
OTHER = (90, 90)  # inside the second shape


def render(app, node, outdir, points):
    """The RGBA pixels of node at points."""
    pixels = [[] for _ in points]
    for components in ("RGB", "Alpha"):
        path = os.path.join(outdir, "selected_%s.pfm" % components)
        if os.path.exists(path):
            os.remove(path)
        writer = app.createWriter(path)
        natronheadless.check(writer is not None, "createWriter(%s) failed" % path)
        writer.connectInput(0, node)
        writer.getParam("outputComponents").set(components)
        writer.getParam("formatType").set("project")
        app.render(writer, 0, 0)
        natronheadless.check_rendered(path)
        for pixel, value in zip(pixels, natronheadless.read_pfm_pixels(path, points)):
            pixel.extend(value)
        writer.destroy()
    return [tuple(p) for p in pixels]


def rgb(param):
    """The red, green and blue of a ColorParam."""
    value = param.get()
    return (value[0], value[1], value[2])


def check_close(what, got, expected):
    natronheadless.check(all(abs(g - e) < 1e-5 for g, e in zip(got, expected)),
                         "%s is %r, expected %r" % (what, tuple(got), tuple(expected)))


def make_roto(app):
    """A Roto node drawing R, G, B and A, with a selected rectangle whose colour and opacity are set."""
    roto = app.createNode("fr.inria.built-in.Roto")
    natronheadless.check(roto is not None, "createNode(Roto) failed")
    for channel in "RGBA":
        roto.getParam("NatronOfxParamProcess" + channel).set(True)
    shape = roto.getRotoContext().createRectangle(20., 80., 60., 0.)  # top-left corner and size; selected
    shape.getFeatherDistanceParam().set(0., 0.)
    shape.getColorParam().set(COLOR[0], COLOR[1], COLOR[2], 1.)
    shape.getOpacityParam().set(OPACITY)
    check_close("the colour read back", rgb(shape.getColorParam()), COLOR)
    check_close("the opacity read back", (shape.getOpacityParam().get(),), (OPACITY,))
    return roto, shape


def main(app):
    natronheadless.require_plugins(*PLUGINS)
    app.addFormat("rotoSelected 100x100 1")
    app.getProjectParam("outputFormat").set("rotoSelected")
    expected = tuple(c * OPACITY for c in COLOR) + (OPACITY,)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        # rendered while the shape is selected
        roto, _ = make_roto(app)
        check_close("the selected shape", render(app, roto, outdir, [INSIDE])[0], expected)
        # another shape is selected instead: the first one keeps its values, the new one is white
        roto, shape = make_roto(app)
        other = roto.getRotoContext().createRectangle(85., 95., 10., 0.)
        other.getFeatherDistanceParam().set(0., 0.)
        check_close("the colour of the first shape", rgb(shape.getColorParam()), COLOR)
        inside, in_other = render(app, roto, outdir, [INSIDE, OTHER])
        check_close("the first shape after another one was created", inside, expected)
        check_close("the second shape", in_other, (1., 1., 1., 1.))


natronheadless.run(main)
