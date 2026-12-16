# A PyPlug for Tests/gui/headless_pyplug_file_name.py, whose file name is not a module name (it has dashes).
# Tests/CMakeLists.txt copies it into a directory whose name has an apostrophe, given in NATRON_PLUGIN_PATH.


def getPluginID():
    return "fr.natron.test.FileName"


def getLabel():
    return "NatronTestFileName"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    inner = app.createNode("fr.inria.built-in.Dot", 1, group)
    inner.setScriptName("Inner")
