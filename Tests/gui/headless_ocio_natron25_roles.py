"""A project saved by Natron 2.5 renders under Natron's default OpenColorIO configuration as it did under blender.

Natron 2.5 used the blender configuration, and its OpenColorIO plug-ins saved a role name when the chosen colorspace was
the one of a role: Raw as color_picking, Linear as scene_linear. Natron's default configuration gives these roles other
colorspaces (color_picking is the sRGB curve), so the project would render differently, without an error. Natron
replaces these role names by the colorspaces that they named in blender when it opens a project saved by 2.5 or earlier
under another configuration (Engine/Natron25OcioRoles.h).

Tests/data/OcioRoles-2.5.ntp, saved by Natron 2.5.0 (Tests/data/OcioRoles-2.5.py): a 0.18 Constant, an OCIOColorSpace
from Raw (color_picking) to Linear (scene_linear), and a Write from Linear to Linear (a PFM file); and a Read of a 0.18
PFM file from Raw (color_picking) to Linear, and a Write. Rendered with the role names, each image is the sRGB curve
decoded, 0.0272; with Raw, 0.18, as in Natron 2.5. scene_linear names Linear in both configurations, and stays.
Needs NATRON_TEST_DATA (Tests/data) and OCIO set to Tests/data/ocio-natron25-roles/natron/config.ocio (set by
Tests/CMakeLists.txt), openfx-io's OCIOColorSpace, ReadPFM and WriteOIIO, and openfx-misc's Constant.
"""

import os
import shutil
import tempfile

import natronheadless
from natronheadless import check

PLUGINS = ("net.sf.openfx.ConstantPlugin", "fr.inria.openfx.OCIOColorSpace", "fr.inria.openfx.ReadPFM",
           "fr.inria.openfx.WriteOIIO")
PROJECT = "OcioRoles-2.5.ntp"


def main(app):
    data = os.environ.get("NATRON_TEST_DATA")
    if not data:
        raise natronheadless.Skipped("NATRON_TEST_DATA is not set")
    check(os.environ.get("OCIO", "").endswith(os.path.join("ocio-natron25-roles", "natron", "config.ocio")),
          "OCIO is not the test configuration: %r" % os.environ.get("OCIO"))
    natronheadless.require_plugins(*PLUGINS)
    with tempfile.TemporaryDirectory() as tmp:
        # the Writes write [Project]/out_#.pfm and [Project]/read_#.pfm, the Read reads [Project]/OcioRoles-2.5.pfm
        shutil.copy(os.path.join(data, PROJECT), tmp)
        shutil.copy(os.path.join(data, "OcioRoles-2.5.pfm"), tmp)
        loaded, output = natronheadless.output_of(app.loadProject, os.path.join(tmp, PROJECT))
        check(loaded is not None, "could not load %s:\n%s" % (PROJECT, output))
        natronheadless.check_no_python_error(output, "the load")
        for name, image in (("Write1", "out_1.pfm"), ("Write2", "read_1.pfm")):
            write = loaded.getNode(name)
            check(write is not None, "no " + name)
            loaded.render(write, 1, 1)
            path = os.path.join(tmp, image)
            natronheadless.check_rendered(path)
            pixel = natronheadless.read_pfm_pixels(path, [(8, 8)])[0]  # inside the 16x16 image
            check(natronheadless.near(pixel, (0.18, 0.18, 0.18)), "%s rendered %r, not 0.18 (Raw to Linear)" % (name, pixel))
        colorspace = loaded.getNode("OCIOColorSpace1")
        spaces = (colorspace.getParam("ocioInputSpace").getValue(), colorspace.getParam("ocioOutputSpace").getValue())
        check(spaces == ("Raw", "scene_linear"), "OCIOColorSpace1 converts %r" % (spaces,))
        for line in ("OCIOColorSpace1.ocioInputSpace: color_picking -> Raw", "Read1.ocioInputSpace: color_picking -> Raw"):
            check(line in output, "the load doesn't report %r:\n%s" % (line, output))
        check("scene_linear ->" not in output, "the load reports scene_linear, which names Linear:\n" + output)
        check("have no equivalent in the configuration in use" in output and "color_timing -> lg10" in output,
              "the load doesn't warn about lg10:\n" + output)


natronheadless.run(main)
