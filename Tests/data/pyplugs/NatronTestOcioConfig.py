# A PyPlug with OpenColorIO nodes (openfx-io) whose script sets another configuration than the default one, for
# Tests/gui/headless_pyplug_ocio_config.py and Tests/gui/test_load_report_ocio.py (found through NATRON_PLUGIN_PATH):
# Colorspace and PyPlugMissing have the built-in configuration ocio://default (OpenColorIO 2.2 or later), with a color
# space of that configuration (ACEScg) and one that it doesn't have; PyPlugRead, a Read node of
# Tests/data/PlaneToColor.exr, and PyPlugWrite, a Write node, have a configuration file that doesn't exist;
# PyPlugReadSpace and PyPlugWriteSpace, whose other parameters test_load_report_ocio.py changes, have ocio://default and
# a color space that it doesn't have.
import os
import tempfile

MISSING_CONFIG = os.path.join(os.sep, "natron-test-3164-no-such-dir", "config.ocio")


def getPluginID():
    return "fr.natron.test.OcioConfig"


def getLabel():
    return "NatronTestOcioConfig"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    source = app.createNode("fr.inria.built-in.Input", 1, group)
    source.setScriptName("Source")
    colorspace = app.createNode("fr.inria.openfx.OCIOColorSpace", -1, group)
    colorspace.setScriptName("Colorspace")
    colorspace.setLabel("Colorspace")
    colorspace.connectInput(0, source)
    colorspace.getParam("ocioConfigFile").setValue("ocio://default")
    colorspace.getParam("ocioInputSpace").setValue("ACEScg")
    missing = app.createNode("fr.inria.openfx.OCIOColorSpace", -1, group)
    missing.setScriptName("PyPlugMissing")
    missing.setLabel("PyPlugMissing")
    missing.connectInput(0, colorspace)
    missing.getParam("ocioConfigFile").setValue("ocio://default")
    missing.getParam("ocioInputSpace").setValue("NoSuchPyPlugScriptSpace")
    image = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "PlaneToColor.exr")
    reader = app.createReader(image, group)
    reader.setScriptName("PyPlugRead")
    reader.setLabel("PyPlugRead")
    reader.getParam("ocioConfigFile").setValue(MISSING_CONFIG)
    space_reader = app.createReader(image, group)
    space_reader.setScriptName("PyPlugReadSpace")
    space_reader.setLabel("PyPlugReadSpace")
    space_reader.getParam("ocioConfigFile").setValue("ocio://default")
    space_reader.getParam("ocioInputSpace").setValue("NoSuchPyPlugReadSpace")
    # (never rendered)
    out = os.path.join(tempfile.gettempdir(), "natron-test-3164-pyplug.png")
    writer = app.createWriter(out, group)
    writer.setScriptName("PyPlugWrite")
    writer.setLabel("PyPlugWrite")
    writer.connectInput(0, missing)
    writer.getParam("ocioConfigFile").setValue(MISSING_CONFIG)
    space_writer = app.createWriter(out, group)
    space_writer.setScriptName("PyPlugWriteSpace")
    space_writer.setLabel("PyPlugWriteSpace")
    space_writer.connectInput(0, missing)
    space_writer.getParam("ocioConfigFile").setValue("ocio://default")
    space_writer.getParam("ocioInputSpace").setValue("NoSuchPyPlugWriteSpace")
    output = app.createNode("fr.inria.built-in.Output", 1, group)
    output.connectInput(0, missing)
