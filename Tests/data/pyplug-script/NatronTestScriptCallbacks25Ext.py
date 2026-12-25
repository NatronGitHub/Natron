"""The hand-written extension module of the PyPlug NatronTestScriptCallbacks25.py, given as NatronRenderer's script.

createInstanceExt() creates the Group InnerExt and sets its onParamChanged callback to an expression, which runs: the
PyPlug that calls it was exported by Natron 2.5 (exporter version 10), whose callbacks may be expressions.
"""


def createInstanceExt(app, group):
    node = app.createNode("fr.inria.built-in.Group", 1, group)
    node.setScriptName("InnerExt")
    node.createIntParam("myInt", "My int")
    node.refreshUserParamsGUI()
    node.getParam("onParamChanged").setValue("handlers['scriptext25']")
