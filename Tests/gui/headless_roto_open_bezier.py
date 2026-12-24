"""Roto.createOpenBezier() makes an open Bezier, and Python projects keep it open (#2411, #2719).

An open Bezier is painted along its curve with the brush, neither closed nor filled. Python could only make closed
shapes, and a Python project or PyPlug wrote an open Bezier as a closed one that is not finished, which renders nothing.

A RotoPaint and a Roto, which both have the Pencil tool, have a V-shaped open Bezier: the render has its two lines, but
neither the line that would close it, nor its inside. It is the same after the project is saved as text (.ntp), then as
Python (.py), loaded each time.

Skipped when the plug-ins of a RotoPaint, or openfx-io's WriteOIIO, are not installed, or without OCIO.
"""
import os
import tempfile

import NatronEngine

import natronheadless

PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.ConstantPlugin",
           "net.sf.openfx.timeOffset", "net.sf.openfx.FrameHold", "net.sf.openfx.TransformPlugin",
           "fr.inria.openfx.WriteOIIO")
NODES = (("Paint", "fr.inria.built-in.RotoPaint"), ("Shapes", "fr.inria.built-in.Roto"))
FORMATS = NatronEngine.Natron.ProjectFileFormatEnum
# (10, 80) - (50, 20) - (90, 80): the middle of each line, of the closing line, and of the inside
ON_CURVE = [(30, 50), (70, 50)]
OFF_CURVE = [(50, 80), (50, 60)]


def check_render(app, outdir, node_name, what):
    path = os.path.join(outdir, "open.pfm")
    if os.path.exists(path):
        os.remove(path)
    writer = app.createWriter(path)
    natronheadless.check(writer is not None, "createWriter() failed")
    writer.connectInput(0, app.getNode(node_name))
    writer.getParam("outputComponents").set("RGB")
    writer.getParam("formatType").set("project")
    app.render(writer, 1, 1)
    natronheadless.check_rendered(path)
    pixels = natronheadless.read_pfm_pixels(path, ON_CURVE + OFF_CURVE)
    writer.destroy()
    print("%s: %r" % (what, pixels))
    for point, pixel in zip(ON_CURVE, pixels):
        natronheadless.check(pixel[0] > .5, "%s: nothing painted at %r: %r" % (what, point, pixel))
    for point, pixel in zip(OFF_CURVE, pixels[len(ON_CURVE):]):
        natronheadless.check(pixel[0] < 1e-5, "%s: painted at %r: %r" % (what, point, pixel))


def check_shapes(app, node_name, what):
    context = app.getNode(node_name).getRotoContext()
    for name, is_open in (("Open", True), ("Closed", False)):
        shape = context.getItemByName(name)
        natronheadless.check(shape is not None, "%s: no shape %s" % (what, name))
        natronheadless.check(shape.isOpenBezier() == is_open,
                             "%s: %s.isOpenBezier() is %r" % (what, name, shape.isOpenBezier()))
        natronheadless.check(shape.isCurveFinished() != is_open,
                             "%s: %s.isCurveFinished() is %r" % (what, name, shape.isCurveFinished()))
        natronheadless.check(shape.getNumControlPoints() == 3,
                             "%s: %s has %d points" % (what, name, shape.getNumControlPoints()))


def check_nodes(app, outdir, what):
    for node_name, _ in NODES:
        check_shapes(app, node_name, "%s, %s" % (node_name, what))
        check_render(app, outdir, node_name, "%s, %s" % (node_name, what))


def make_node(app, node_name, plugin):
    node = app.createNode(plugin)
    natronheadless.check(node is not None, "createNode(%s) failed" % plugin)
    node.setScriptName(node_name)
    for channel in "RGB":  # a Roto draws only the alpha by default
        node.getParam("NatronOfxParamProcess" + channel).set(True)
    context = node.getRotoContext()
    shape = context.createOpenBezier(10., 80., 1)
    natronheadless.check(shape is not None, "createOpenBezier() failed")
    shape.setScriptName("Open")
    shape.addControlPoint(50., 20.)
    shape.addControlPoint(90., 80.)
    shape.getParam("brushSize").setValue(8.)
    shape.setCurveFinished(True)  # doesn't close it: an open Bezier stays open
    closed = context.createBezier(1., 1., 1)  # in a corner, away from the pixels that are read
    closed.setScriptName("Closed")
    closed.addControlPoint(5., 1.)
    closed.addControlPoint(3., 5.)
    closed.setCurveFinished(True)


def main(app):
    natronheadless.require_plugins(*PLUGINS)
    app.addFormat("openBezier 100x100 1")
    app.getProjectParam("outputFormat").set("openBezier")
    for node_name, plugin in NODES:
        make_node(app, node_name, plugin)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        check_nodes(app, outdir, "new")
        for name, file_format in (("a.ntp", FORMATS.eProjectFileFormatText), ("b.py", FORMATS.eProjectFileFormatPython)):
            path = os.path.join(outdir, name)
            natronheadless.check(app.saveProjectCopy(path, file_format), "could not save " + name)
            app = app.loadProject(path)
            natronheadless.check(app is not None, "could not load " + name)
            check_nodes(app, outdir, name)


natronheadless.run(main)
