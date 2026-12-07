# Version 2 of NatronTestInnerValues.py, installed next to version 1 (Tests/gui/headless_pyplug_inner_values.py):
# the same nodes, with another feather on the square.

import NatronTestInnerValues


def getPluginID():
    return NatronTestInnerValues.getPluginID()


def getLabel():
    return NatronTestInnerValues.getLabel()


def getVersion():
    return 2


def getGrouping():
    return NatronTestInnerValues.getGrouping()


def createInstance(app, group):
    NatronTestInnerValues.createInstance(app, group)
    group.getNode("Roto").getRotoContext().getItemByName("Square").getFeatherDistanceParam().set(40.)
