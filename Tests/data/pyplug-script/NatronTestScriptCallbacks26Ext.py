"""The hand-written extension module of the PyPlug NatronTestScriptCallbacks26.py, given as NatronRenderer's script.

createInstanceExt() creates the Group InnerExt and sets its onParamChanged callback to an expression, which doesn't run:
the PyPlug that calls it was exported by Natron 2.6 (exporter version 11), whose callbacks are function names only
(#3102).
"""


def createInstanceExt(app, group):
    node = app.createNode("fr.inria.built-in.Group", 1, group)
    node.setScriptName("InnerExt")
    node.createIntParam("myInt", "My int")
    node.refreshUserParamsGUI()
    node.getParam("onParamChanged").setValue("handlers['scriptext26']")
