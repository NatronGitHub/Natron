# A PyPlug with an icon, for Tests/gui/headless_project_relative_paths.py (found through NATRON_PLUGIN_PATH): a
# project saves its script and, once converted to a Group, its icon, by their file names.


def getPluginID():
    return "fr.natron.test.Icon"


def getLabel():
    return "NatronTestIcon"


def getVersion():
    return 1


def getIconPath():
    return "NatronTestIcon.png"


def getGrouping():
    return "Other"


def createInstance(app, group):
    inp = app.createNode("fr.inria.built-in.Input", -1, group)
    out = app.createNode("fr.inria.built-in.Output", -1, group)
    out.connectInput(0, inp)
