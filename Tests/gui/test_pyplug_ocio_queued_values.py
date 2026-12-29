# The OpenColorIO nodes inside a PyPlug keep the color spaces that the PyPlug's script set, and that the project saved,
# also when they are being rendered while Natron tells them of their configuration file (in the GUI, a preview, a viewer
# or the metadata can render a node at any time). During a render, the values that a plug-in sets are queued, and set
# when the render ends: told of its new configuration, the plug-in replaces a color space that the configuration doesn't
# have, and that queued replacement must not override the color space that Natron then gives back (queueLoadedValues()
# in Engine/Node.cpp queues it too). A Read node of the project also keeps the frame range that the project set, which
# the plug-in sets from the file: a regression check, which passed before the fix too (its values don't race here;
# test_preset_import_rendering_read.py tests that race). The test holds every node that it creates as being rendered
# (NatronGuiTest.holdRenderingOfNewNodes()), at the creation of the PyPlug and at the loads of the project that it
# saves, as .ntp and as Python. The names stay shown as missing (the plug-in shows their text, not their menu), and
# closing the loaded project asks nothing (#2316: the values set when the hold is released leave the project as the
# file has it, also for a node whose parameter follows one of them through an expression, which they refresh). Needs Tests/data/pyplugs (NatronTestOcioConfig.py) in NATRON_PLUGIN_PATH,
# openfx-io and OpenColorIO 2.2 or later (ocio://default). Before the fix, found while fixing #3164, the color spaces
# that ocio://default doesn't have were replaced with its default one.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum

OCIO_COLORSPACE = "fr.inria.openfx.OCIOColorSpace"  # openfx-io
OCIO_PYPLUG = "fr.natron.test.OcioConfig"  # Tests/data/pyplugs/NatronTestOcioConfig.py
# the nodes of the PyPlug whose color space ocio://default doesn't have, and a parameter that the project changes
MISSING = (("PyPlugMissing", "NoSuchPyPlugScriptSpace", None, None),
           ("PyPlugReadSpace", "NoSuchPyPlugReadSpace", "onMissingFrame", 1),
           ("PyPlugWriteSpace", "NoSuchPyPlugWriteSpace", "overwrite", False))


def held(create, what):
    """Calls create() with the nodes that it creates held as being rendered, releases them; returns its result."""
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.holdRenderingOfNewNodes(True)
    try:
        result = create()
    finally:
        NatronGuiTest.holdRenderingOfNewNodes(False)
    wait_idle()
    log = list(NatronGuiTest.getDialogLog())
    check(not log, "dialogs (%s): %r" % (what, log))
    return result


def check_names(current, pyplug_name, what):
    """The nodes of MISSING keep their color space, shown as missing: its text, not its menu."""
    for node, space, param, value in MISSING:
        inner = current.getNode(pyplug_name + "." + node)
        check(inner is not None, "no %s in %s (%s)" % (node, pyplug_name, what))
        found = inner.getParam("ocioInputSpace").getValue()
        check(found == space, "the color space of %s is %r (%s)" % (node, found, what))
        shown = inner.getParam("ocioInputSpace").getIsVisible()
        check(shown and not inner.getParam("ocioInputSpaceIndex").getIsVisible(),
              "%s doesn't show its color space as missing (%s)" % (node, what))


require_plugin(OCIO_COLORSPACE)
require_plugin(OCIO_PYPLUG)
require_ocio()
# OpenColorIO 2.2 or later: a node with the built-in configuration has other names in its menu
probe = app.createNode(OCIO_COLORSPACE)
check(probe is not None, "createNode(%s) failed" % OCIO_COLORSPACE)
default_options = list(probe.getParam("ocioInputSpaceIndex").getOptions())
NatronGuiTest.setDialogAnswers(["ok"])  # the error of an OpenColorIO older than 2.2
probe.getParam("ocioConfigFile").setValue("ocio://default")
wait_idle()
NatronGuiTest.setDialogAnswers([])
if list(probe.getParam("ocioInputSpaceIndex").getOptions()) == default_options:
    NatronGuiTest.skip("no built-in OpenColorIO configuration (OpenColorIO older than 2.2)")
probe.destroy()
tmpdir = tempfile.mkdtemp(prefix="natron-test-ocio-queued-")
try:
    pyplug = held(lambda: app.createNode(OCIO_PYPLUG), "creation of the PyPlug")
    check(pyplug is not None, "createNode(%s) failed" % OCIO_PYPLUG)
    pyplug_name = pyplug.getScriptName()
    check_names(app, pyplug_name, "creation of the PyPlug")
    for node, space, param, value in MISSING:
        if param:
            app.getNode(pyplug_name + "." + node).getParam(param).setValue(value)
    # a node whose parameter follows, through an expression, a parameter that the PyPlug's Read sets when the hold
    # is released (its original frame range, which the plug-in reads from its file)
    follower = app.createNode(DOT)
    check(follower is not None and follower.setScriptName("Follower"), "cannot create the Follower node")
    follow = follower.createIntParam("follow", "Follow")
    check(follow.setExpression("%s.PyPlugRead.originalFrameRange.getValue(0)" % pyplug_name, False),
          "cannot set the expression of Follower.follow")
    # a Read node of a sequence of 3 frames, of which the project keeps 1: the plug-in sets the frame range from the
    # file when a Python project's script set it, and Natron gives it back
    for frame in (1, 2, 3):
        write_png(os.path.join(tmpdir, "plate.%04d.png" % frame))
    reader = app.createNode("fr.inria.built-in.Read")
    check(reader is not None and reader.setScriptName("Plate"), "cannot create a Read node")
    reader.getParam("filename").setValue(os.path.join(tmpdir, "plate.####.png"))
    wait_idle()
    check((reader.getParam("firstFrame").getValue(), reader.getParam("lastFrame").getValue()) == (1, 3),
          "the frame range of Plate is not that of its file: %r" % ((reader.getParam("firstFrame").getValue(),
                                                                     reader.getParam("lastFrame").getValue()),))
    reader.getParam("firstFrame").setValue(2)
    reader.getParam("lastFrame").setValue(2)
    wait_idle()
    frame_range = (reader.getParam("firstFrame").getValue(), reader.getParam("lastFrame").getValue())
    check(frame_range == (2, 2), "the frame range of Plate is %r, not (2, 2)" % (frame_range,))
    for name, file_format in (("queued.ntp", FORMATS.eProjectFileFormatText),
                              ("queued.py", FORMATS.eProjectFileFormatPython)):
        project = os.path.join(tmpdir, name)
        check(app.saveProjectAs(project, file_format), "saveProjectAs(%s) failed" % project)
    for name in ("queued.ntp", "queued.py"):
        loaded = held(lambda: app.loadProject(os.path.join(tmpdir, name)), "load of " + name)
        check(loaded is not None, "could not load %s" % name)
        what = "load of " + name
        check_names(loaded, pyplug_name, what)
        for node, space, param, value in MISSING:
            if param:
                check(loaded.getNode(pyplug_name + "." + node).getParam(param).getValue() == value,
                      "%s.%s doesn't keep its value (%s)" % (node, param, what))
        plate = loaded.getNode("Plate")
        check(plate is not None, "no Plate (%s)" % what)
        found = (plate.getParam("firstFrame").getValue(), plate.getParam("lastFrame").getValue())
        check(found == frame_range, "the frame range of Plate is %r, not %r (%s)" % (found, frame_range, what))
        # the values set when the hold was released didn't change the project: closing it asks nothing
        NatronGuiTest.clearDialogLog()
        check(loaded.resetProject(), "resetProject() failed (%s)" % what)
        wait_idle()
        log = list(NatronGuiTest.getDialogLog())
        check(not log, "dialogs when %s closes: %r" % (name, log))
        app = loaded
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
