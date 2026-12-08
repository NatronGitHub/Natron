# -*- coding: utf-8 -*-
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

"""Headless test: two layers asked in one render come out of a node as they went in (#2574).

Skipped without Constant, Shuffle, Blur and Reformat of openfx-misc and the EXR and PFM writers of
openfx-io (set OFX_PLUGIN_PATH), or without an OpenColorIO configuration for the writers (set OCIO).

    Constant (0.2, 0.4, 0.6, 1) -> Shuffle that writes the green to a project layer
        -> Write of an EXR file with all its layers
    Read of that file -> a node that changes nothing -> Write of an EXR file with all its layers

A Write that writes all the layers asks its input for them in one render. Two kinds of nodes mixed
them up:

- a node that is an identity and has a layer selector (a Blur of size 0, which processes the color
  plane and lets the other layers through): the images of its input were converted in the order
  of the planes in a sorted map, against the list of the planes asked, and the planes that pass
  through were converted too. The color was written with the layer in its alpha and nothing else,
  the layer with the alpha of the color.
- a node that processes all the layers (Reformat): for each layer that it rendered, it fetched
  from its input the first of the layers asked. Every layer of the file was the color.

The file is read back: its color and its layer are those of the source.

A third pass uses the Blur with testLayer as its Source layer (Output on the color): the color is
the layer converted, and the image was stored under the layer instead of the color, over the layer
that passes through. The file is read back: its layer is the source layer, and the alpha of its
color is the layer. The RGB of the color is not checked: how a one-channel layer that is not alpha
becomes RGBA is being changed (#2554), and that change will also change the alpha checked here.
Without the fix, this pass does not write a wrong file: the render of its Write hangs, and the test
fails on its ctest timeout.
"""

import os
import tempfile

import NatronEngine

import natronheadless

COLOUR = "uk.co.thefoundry.OfxImagePlaneColour"
NEEDED = ("net.sf.openfx.ConstantPlugin", "net.sf.openfx.ShufflePlugin", "net.sf.cimg.CImgBlur",
          "net.sf.openfx.Reformat", "fr.inria.openfx.WritePFM", "fr.inria.openfx.WriteOIIO",
          "fr.inria.openfx.ReadOIIO")
SIZE = 64


def render_pixel(app, node, path):
    """The pixel in the middle of node, through a PFM file."""
    write = app.createNode("fr.inria.built-in.Write")
    natronheadless.check(write is not None, "no Write node")
    natronheadless.check(write.connectInput(0, node), "the Write node cannot be connected")
    write.getParam("filename").set(path)
    # the PFM writer (the default for .pfm is the OpenImageIO one, which writes PNM), three channels
    natronheadless.set_option(write, "encodingPluginChoice", "fr.inria.openfx.WritePFM")
    natronheadless.set_option(write, "outputComponents", "RGB")
    write.getParam("ocioOutputSpace").set(write.getParam("ocioInputSpace").get())
    app.render(write, 1, 1)
    natronheadless.check_rendered(path)
    pixel = natronheadless.read_pfm_pixels(path)[0]
    write.destroy()
    return pixel


def write_layers(app, node, path):
    """Writes all the layers of node to an EXR file, in one part, in float."""
    write = app.createNode("fr.inria.built-in.Write")
    natronheadless.check(write is not None, "no Write node")
    natronheadless.check(write.connectInput(0, node), "the Write node cannot be connected")
    write.getParam("filename").set(path)
    natronheadless.set_option(write, "formatType", "input")
    natronheadless.set_option(write, "partSplitting", "single")
    natronheadless.set_option(write, "bitDepth", "32f")
    write.getParam("processAllPlanes").set(True)
    write.getParam("ocioOutputSpace").set(write.getParam("ocioInputSpace").get())
    app.render(write, 1, 1)
    natronheadless.check_rendered(path)
    write.destroy()


def near(pixel, expected):
    """Whether pixel has the channels of expected, each within 1e-4."""
    return len(pixel) == len(expected) and all(abs(a - b) < 1e-4 for a, b in zip(pixel, expected))


def main(app):
    natronheadless.require_plugins(*NEEDED)
    with tempfile.TemporaryDirectory(prefix="natron_layers_asked_together_", ignore_cleanup_errors=True) as tmp:
        out = tmp.replace("\\", "/")
        app.addFormat("layers %dx%d 1" % (SIZE, SIZE))
        fmt = app.getProjectParam("outputFormat")
        options = list(fmt.getOptions())
        natronheadless.check(any(o.startswith("layers") for o in options), "the format of the project cannot be set")
        fmt.set([o.startswith("layers") for o in options].index(True))
        app.addProjectLayer(NatronEngine.ImageLayer("testLayer", "testLayer", ["matte"]))

        constant = app.createNode("net.sf.openfx.ConstantPlugin")
        natronheadless.check(constant is not None, "no Constant node")
        color = constant.getParam("color")
        for dim, value in enumerate((0.2, 0.4, 0.6, 1.0)):
            color.setValue(value, dim)

        # the green of the Constant in the only channel of testLayer: 0.4, where the alpha is 1
        source = app.createNode("net.sf.openfx.ShufflePlugin")
        natronheadless.check(source.connectInput(0, constant), "the Shuffle cannot be connected")
        natronheadless.set_option(source, "outputLayer", "testLayer")
        natronheadless.set_option(source, "outputA", "B.%s.G" % COLOUR)

        # a file with the two layers, read back: the source of the nodes that are tested
        write_layers(app, source, out + "/source.exr")
        layers = app.createReader(out + "/source.exr")
        natronheadless.check(layers is not None, "no Read node")
        layers.getParam("ocioOutputSpace").set(layers.getParam("ocioInputSpace").get())

        # (plugin, Source layer of the Blur or None)
        for plugin, source_layer in (("net.sf.cimg.CImgBlur", None), ("net.sf.openfx.Reformat", None),
                                     ("net.sf.cimg.CImgBlur", "testLayer")):
            name = plugin.split(".")[-1] + ("_" + source_layer if source_layer else "")
            between = app.createNode(plugin)
            natronheadless.check(between.connectInput(0, layers), "%s cannot be connected" % name)
            if plugin == "net.sf.openfx.Reformat":
                # a box of the size of the input: nothing is resized
                natronheadless.set_option(between, "reformatType", "box")
                between.getParam("boxSize").set(SIZE, SIZE)
                natronheadless.check(between.getParam("processAllPlanes").get(), "Reformat does not process all the layers")
            else:
                natronheadless.check(not between.getParam("processAllPlanes").get(), "Blur processes all the layers")
                # a Blur of size 0 is an identity
                size = between.getParam("size")
                size.set(0, 0)
                natronheadless.check(size.getValue(0) == 0 and size.getValue(1) == 0, "the Blur size is not 0")
                if source_layer:
                    selector = between.getParam("Source_channels")
                    natronheadless.check(selector is not None, "the Blur has no Source layer")
                    options = [o for o in selector.getOptions() if source_layer in o]
                    natronheadless.check(options, "no %s in the Source layers of the Blur" % source_layer)
                    natronheadless.set_option(between, "Source_channels", options[0])

            path = "%s/%s.exr" % (out, name)
            write_layers(app, between, path)

            back = app.createReader(path)
            natronheadless.check(back is not None, "no Read node")
            back.getParam("ocioOutputSpace").set(back.getParam("ocioInputSpace").get())
            if not source_layer:
                pixel = render_pixel(app, back, "%s/%s_color.pfm" % (out, name))
                natronheadless.check(near(pixel, (0.2, 0.4, 0.6)), "color written through %s: %s" % (name, pixel))

            # the layer in the red channel; green and blue from the color plane, or its alpha
            from_layer = app.createNode("net.sf.openfx.ShufflePlugin")
            natronheadless.check(from_layer.connectInput(0, back), "the second Shuffle cannot be connected")
            auto = from_layer.getParam("setGBAFromR")
            if auto is not None:
                auto.set(False)
            natronheadless.set_option(from_layer, "outputR", "B.testLayer.matte")
            if source_layer:
                natronheadless.set_option(from_layer, "outputG", "B.%s.A" % COLOUR)
            pixel = render_pixel(app, from_layer, "%s/%s_layer.pfm" % (out, name))
            if source_layer:
                # the layer passes through; the color is the layer, in its alpha (see the docstring)
                natronheadless.check(near(pixel[:2], (0.4, 0.4)),
                                     "layer written through %s, in red, alpha of the color in green: %s" % (name, pixel))
                print("%s: the layer passes through and the color is the layer" % name)
            else:
                natronheadless.check(near(pixel, (0.4, 0.4, 0.6)), "layer written through %s, in red: %s" % (name, pixel))
                print("%s: the color and the layer are written as they are" % name)
            for node in (from_layer, back, between):
                node.destroy()

natronheadless.run(main)
