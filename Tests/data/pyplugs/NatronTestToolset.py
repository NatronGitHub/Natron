# A toolset, whose script adds two nodes to the graph, for Tests/gui/test_graph_replace_node.py (found through
# NATRON_PLUGIN_PATH): it can't take the place of a node.


def getPluginID():
    return "fr.natron.test.Toolset"


def getLabel():
    return "NatronTestToolset"


def getVersion():
    return 1


def getGrouping():
    return "Other"


def getIsToolset():
    return True


def createInstance(app, group):
    # group is an empty string for a toolset: the nodes go to the current graph
    first = app.createNode("fr.inria.built-in.Dot")
    second = app.createNode("fr.inria.built-in.Dot")
    second.connectInput(0, first)
