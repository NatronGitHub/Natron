# A PyPlug in a directory that Tests/data/append-natron-path/init/init.py adds with natron.appendToNatronPath(), for
# Tests/gui/headless_append_natron_path.py (#1271).


def getPluginID():
    return "fr.natron.test.AppendedPath"


def getLabel():
    return "NatronTestAppendedPath"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def createInstance(app, group):
    pass
