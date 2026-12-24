# A paste of nodes whose expressions name other pasted nodes: each copied expression names the copies, where the name
# is a whole name of a top-level node. The new name replaced every occurrence of the old one in the text, so that a
# paste of Ref, renamed Ref1, also turned Ref10 into Ref110, and the name of a node inside a Group (Group1.Ref) into
# that of another node. Neither the paste nor the destroy of the copies prints a Python traceback: the re-checks of the
# invalid expressions that each destroy makes printed the error of the copied expression, which names the destroyed
# copy of Ref, and that of the expression of the destroyed copy of X, whose node had no Python variable any more.
from natrontest import *

MERGE = "net.sf.openfx.MergePlugin"
require_plugin(MERGE)

ref = app.createNode(MERGE)
ref.setScriptName("Ref")
ref10 = app.createNode(MERGE)
ref10.setScriptName("Ref10")
group = app.createNode("fr.inria.built-in.Group")
group.setScriptName("Grp")
inner = app.createNode(MERGE, -1, group)
inner.setScriptName("Ref")
x = app.createNode(MERGE)
x.setScriptName("X")
EXPR = "Ref10.mix.get() + Grp.Ref.mix.get() + Ref.mix.get() + app.Ref.mix.get() + thisGroup.Ref.mix.get()"
x.getParam("mix").setExpression(EXPR, False)
wait_idle()

for first, second in ((ref, x), (x, ref)):
    app.clearSelection()
    app.selectNode(first, False)
    app.selectNode(second, False)
    app.copySelectedNodes()
    before = set(n.getScriptName() for n in app.getChildren())
    app.pasteNodes()
    wait_idle()
    new = [n for n in app.getChildren() if n.getScriptName() not in before]
    check(len(new) == 2, "the paste made %d nodes" % len(new))
    ref_copy = [n for n in new if n.getScriptName().startswith("Ref")]
    x_copy = [n for n in new if n.getScriptName().startswith("X")]
    check(len(ref_copy) == 1 and len(x_copy) == 1, "the paste made %r" % [n.getScriptName() for n in new])
    name = ref_copy[0].getScriptName()
    check(name != "Ref", "the copy of Ref kept its name")
    expr = x_copy[0].getParam("mix").getExpression(0)[0]
    expected = EXPR.replace("+ Ref.", "+ %s." % name).replace("app.Ref.", "app.%s." % name)
    expected = expected.replace("thisGroup.Ref.", "thisGroup.%s." % name)
    check(expr == expected, "copied %s then %s: the copied expression is %r, not %r"
          % (first.getScriptName(), second.getScriptName(), expr, expected))
    check_no_traceback("copied %s then %s: the paste" % (first.getScriptName(), second.getScriptName()))
    for n in new:
        n.destroy()
    wait_idle()
    # the re-checks of the destroys: the expression of the copy of X names the destroyed copy of Ref, and is the
    # expression of a destroyed node
    check_no_traceback("copied %s then %s: the destroy of the copies" % (first.getScriptName(), second.getScriptName()))
print("a pasted expression names the copies of the pasted nodes, by whole names")
