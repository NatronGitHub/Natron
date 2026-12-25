"""The hand-written extension module of the PyPlug NatronTestCallbacksExt25.py, which Natron doesn't rewrite.

createInstanceExt() sets the Group's onParamChanged callback to an expression, which runs: the PyPlug that calls it was
exported by Natron 2.5 (exporter version 10), whose callbacks may be expressions.
"""


def createInstanceExt(app, group):
    del app  # unused
    group.getParam("onParamChanged").setValue("handlers['ext25']")
