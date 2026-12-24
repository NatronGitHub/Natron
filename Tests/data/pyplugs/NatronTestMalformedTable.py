"""The PyPlug of headless_table_value_malformed.py: its script sets a malformed table on a multi-path parameter, which
the creation of the PyPlug accepts, as Natron 2.5 did."""

from NatronEngine import *


def getPluginID():
    return "fr.natron.test.MalformedTable"


def getLabel():
    return "MalformedTable"


def getVersion():
    return 1


def getGrouping():
    return "Other/Test"


def createInstance(app, group):
    param = group.createPathParam("paths", "Paths")
    param.setAsMultiPathTable()
    param.setValue("<Name>a")
