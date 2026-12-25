"""The hand-written extension module of the PyPlug NatronTestCallbacksExt26.py, which Natron doesn't rewrite.

createInstanceExt() sets the Group's onParamChanged callback to an expression, which doesn't run: the PyPlug that calls
it was exported by Natron 2.6 (exporter version 11), whose callbacks are function names only (#3102).
"""


def createInstanceExt(app, group):
    del app  # unused
    group.getParam("onParamChanged").setValue("handlers['ext26']")
