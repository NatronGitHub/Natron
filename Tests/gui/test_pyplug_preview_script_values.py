# The previews of the nodes that a PyPlug's script created wait until Natron has told their plug-ins of the values that
# the script set (AppInstance::notifyKnobsSetByPythonGroupScript(), for the decoders and encoders of Read and Write nodes
# and for the OpenColorIO nodes). Before, each value that Natron told requested the preview of its node, which rendered
# while Natron told the plug-in of the next values: a wasted preview of an instance that didn't have its values yet, and
# in test_load_report_ocio.py a crash, when ReadOIIO rendered the preview of a Read node of its PyPlug while it loaded
# the configuration file that the script set (openfx-io's ReadOIIO reads the configuration in its render without the
# lock). The test plug-in net.natron.test.ScriptValuesPreview counts a render that runs during the instance changed
# action of one of its parameters, each waiting up to 2 s for the other. Needs Tests/data/pyplugs
# (NatronTestScriptValuesPreview.py) in NATRON_PLUGIN_PATH.
from natrontest import *

PLUGIN = "net.natron.test.ScriptValuesPreview"  # Tests/OfxTestPlugin/NatronTestPluginScriptValuesPreview.cpp
PYPLUG = "fr.natron.test.ScriptValuesPreview"  # Tests/data/pyplugs/NatronTestScriptValuesPreview.py

require_plugin(PLUGIN)
require_plugin(PYPLUG)
check(app.getProjectParam("autoPreviews").getValue(), "the project doesn't compute the previews")
for counter in ("renders", "told", "renderDuringInstanceChanged"):
    set_test_plugin_counter("ScriptValuesPreview." + counter, 0)
set_test_plugin_counter("ScriptValuesPreview.wait", 1)
try:
    pyplug = app.createNode(PYPLUG)
    check(pyplug is not None, "createNode(%s) failed" % PYPLUG)
    wait_idle()
    # the preview of the node, once its plug-in has the values
    check(wait_until(lambda: test_plugin_counter("ScriptValuesPreview.renders") > 0, 30),
          "the preview of the node of the PyPlug was not computed")
    wait_idle()
finally:
    set_test_plugin_counter("ScriptValuesPreview.wait", 0)
check(test_plugin_counter("ScriptValuesPreview.told") >= 2,
      "the plug-in was not told of the two values that the script set")
check(test_plugin_counter("ScriptValuesPreview.renderDuringInstanceChanged") == 0,
      "%d render(s) of the node of the PyPlug while Natron told its plug-in of the script's values"
      % test_plugin_counter("ScriptValuesPreview.renderDuringInstanceChanged"))
