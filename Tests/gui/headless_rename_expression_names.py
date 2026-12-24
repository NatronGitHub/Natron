"""Renaming a node renames it in the expressions that name it, where its name is a whole name.

The new name replaced every occurrence of the old one in the text: renaming Ref to Foo also turned Ref10 into
Foo10, and SubRef into SubFoo, which named other nodes (or none).
"""

import natronheadless


def main(app):
    nodes = {}
    for name in ("Ref", "Ref10", "SubRef", "X"):
        node = app.createNode("fr.inria.built-in.Group")
        assert node is not None
        node.setScriptName(name)
        node.createDoubleParam("v", "V")
        nodes[name] = node
    param = nodes["X"].getParam("v")
    param.setExpression("Ref10.v.get() + SubRef.v.get() + Ref.v.get() + app.Ref.v.get()", False, 0)

    nodes["Ref"].setScriptName("Foo")
    expr = param.getExpression(0)[0]
    assert expr == "Ref10.v.get() + SubRef.v.get() + Foo.v.get() + app.Foo.v.get()", "after the rename: %r" % expr


natronheadless.run(main)
