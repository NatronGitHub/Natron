"""An OpenColorIO node inside a PyPlug loads the configuration file that the PyPlug's script sets, and sets its menus
from the names that the script sets, as a node of a project does.

Needs Tests/data/pyplugs in NATRON_PLUGIN_PATH (set by Tests/CMakeLists.txt), with NatronTestOcioConfig.py, a PyPlug
whose OCIOColorSpace node (openfx-io) has the built-in configuration ocio://default (OpenColorIO 2.2 or later) and its
color space ACEScg, which the default configuration of the tests (OCIO) doesn't have, and whose PyPlugMissing node, and
its PyPlugReadSpace and PyPlugWriteSpace Read and Write nodes, have a color space that ocio://default doesn't have,
which they keep (before the fix, the plug-in replaced it with its default when it loaded the configuration). While a
PyPlug's script runs, the plug-ins are told of no parameter change; before the fix of
AppInstance::notifyKnobsSetByPythonGroupScript(), found while fixing #3164, only the decoders and encoders of the Read
and Write nodes were told afterwards, so the node kept the configuration that it was created with, the default one,
which it rendered with, and its menu had the names of that configuration.
"""
import os
import shutil
import tempfile

from NatronEngine import natron

import natronheadless
from natronheadless import check

PYPLUG = "fr.natron.test.OcioConfig"
OCIO_COLORSPACE = "fr.inria.openfx.OCIOColorSpace"  # openfx-io


def names(options):
    """The color space names of the options of a menu, without their family ("ACES/ACEScg")."""
    return [o.split("/")[-1] for o in options]


def main(app):
    natronheadless.require_plugins(PYPLUG, OCIO_COLORSPACE)
    if not os.environ.get("OCIO"):
        raise natronheadless.Skipped("OCIO is not set")
    # the menu of a node of the project with the built-in configuration
    builtin = app.createNode(OCIO_COLORSPACE)
    check(builtin is not None, "createNode(%s) failed" % OCIO_COLORSPACE)
    default_options = list(builtin.getParam("ocioInputSpaceIndex").getOptions())
    builtin.getParam("ocioConfigFile").setValue("ocio://default")
    menu = builtin.getParam("ocioInputSpaceIndex")
    builtin_options = list(menu.getOptions())
    if not menu.getIsVisible() or builtin_options == default_options:
        raise natronheadless.Skipped("no built-in OpenColorIO configuration (OpenColorIO older than 2.2)")
    check("ACEScg" in names(builtin_options), "ocio://default has no ACEScg: %r" % builtin_options)
    check("ACEScg" not in names(default_options), "the configuration of OCIO has ACEScg")
    pyplug = app.createNode(PYPLUG)
    check(pyplug is not None, "createNode(%s) failed" % PYPLUG)
    inner = app.getNode(pyplug.getScriptName() + ".Colorspace")
    check(inner is not None, "no Colorspace node in %s" % pyplug.getScriptName())
    menu = inner.getParam("ocioInputSpaceIndex")
    options = list(menu.getOptions())
    check(options == builtin_options, "the menu of the node has %d names, not the %d of ocio://default"
          % (len(options), len(builtin_options)))
    check(inner.getParam("ocioInputSpace").getValue() == "ACEScg",
          "the color space of the node is %r" % inner.getParam("ocioInputSpace").getValue())
    # the menu shows the color space, which is in the configuration
    check(menu.getIsVisible() and names(options)[menu.getValue()] == "ACEScg",
          "the menu of the node shows %r (visible: %s)" % (options[menu.getValue()], menu.getIsVisible()))
    # a color space that the configuration doesn't have is kept, and shown as text
    missing = app.getNode(pyplug.getScriptName() + ".PyPlugMissing")
    check(missing is not None, "no PyPlugMissing node in %s" % pyplug.getScriptName())
    space = missing.getParam("ocioInputSpace")
    check(space.getValue() == "NoSuchPyPlugScriptSpace", "the color space of PyPlugMissing is %r" % space.getValue())
    check(space.getIsVisible() and not missing.getParam("ocioInputSpaceIndex").getIsVisible(),
          "PyPlugMissing shows its menu, not its color space")
    check(list(missing.getParam("ocioInputSpaceIndex").getOptions()) == builtin_options,
          "the menu of PyPlugMissing doesn't have the names of ocio://default")
    # so do the decoder of a Read node and the encoder of a Write node
    for name, value in (("PyPlugReadSpace", "NoSuchPyPlugReadSpace"), ("PyPlugWriteSpace", "NoSuchPyPlugWriteSpace")):
        node = app.getNode(pyplug.getScriptName() + "." + name)
        check(node is not None, "no %s node in %s" % (name, pyplug.getScriptName()))
        space = node.getParam("ocioInputSpace").getValue()
        check(space == value, "the color space of %s is %r" % (name, space))
    # in a load of the project (.ntp), whose other parameters of these nodes it changed, they keep them too: told again
    # of their configuration file, the plug-ins replace the names, which the load gives back (NatronRenderer applies
    # every value at once: nothing waits for a render)
    edits = (("PyPlugReadSpace", "onMissingFrame", 1, "NoSuchPyPlugReadSpace"),
             ("PyPlugWriteSpace", "overwrite", False, "NoSuchPyPlugWriteSpace"))
    pyplug_name = pyplug.getScriptName()  # (the load destroys pyplug)
    for name, param, value, _ in edits:
        app.getNode(pyplug_name + "." + name).getParam(param).setValue(value)
    tmpdir = tempfile.mkdtemp(prefix="natron-test-pyplug-ocio-")
    try:
        project = os.path.join(tmpdir, "pyplug_ocio.ntp")
        check(app.saveProjectAs(project), "saveProjectAs(%s) failed" % project)
        loaded = app.loadProject(project)
        check(loaded is not None, "could not load " + project)
        for name, param, value, space in edits:
            node = loaded.getNode(pyplug_name + "." + name)
            check(node is not None, "no %s node in the loaded %s" % (name, pyplug_name))
            check(node.getParam(param).getValue() == value,
                  "%s.%s doesn't keep its value after the load" % (name, param))
            check(node.getParam("ocioInputSpace").getValue() == space,
                  "the color space of %s is %r after the load" % (name, node.getParam("ocioInputSpace").getValue()))
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)


natronheadless.run(main)
