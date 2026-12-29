# A PyPlug for Tests/gui/test_pyplug_preview_script_values.py (found through NATRON_PLUGIN_PATH): a node of the test
# plug-in net.natron.test.ScriptValuesPreview (Tests/OfxTestPlugin/NatronTestPluginScriptValuesPreview.cpp), with its
# preview on, whose script sets "ocioConfigFile" and "ocioInputSpace", of which Natron tells the plug-in once the script
# has ended.


def getPluginID():
    return "fr.natron.test.ScriptValuesPreview"


def getLabel():
    return "NatronTestScriptValuesPreview"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    node = app.createNode("net.natron.test.ScriptValuesPreview", -1, group)
    node.setScriptName("Generator")
    node.getParam("enablePreview").setValue(True)
    node.getParam("ocioConfigFile").setValue("natron-test-script-values-preview.ocio")
    node.getParam("ocioInputSpace").setValue("natron-test-space")
    output = app.createNode("fr.inria.built-in.Output", 1, group)
    output.connectInput(0, node)
