"""The Effect of a destroyed node refuses its functions with RuntimeError, its Group and user parameter functions too.

Effect, Group (the Group functions of an Effect) and the user parameter functions share one check
(raiseIfEffectDeleted()): an Effect whose node was destroyed by Effect.destroy() raises "The node was destroyed", and
the App, a Group that is not a node, is never refused.
"""

import natronheadless

GROUP = "fr.inria.built-in.Group"
DOT = "fr.inria.built-in.Dot"


def check_raises(call, what):
    """Checks that call() raises the RuntimeError of a destroyed node."""
    try:
        call()
    except RuntimeError as e:
        assert "destroyed" in str(e), (what, str(e))
        return
    raise AssertionError("%s did not raise RuntimeError" % what)


def main(app):
    group = app.createNode(GROUP)
    inner = app.createNode(DOT, -1, group)
    assert inner is not None
    name = group.getScriptName()
    assert [n.getScriptName() for n in group.getChildren()], "the Group has no children"
    group.destroy()
    assert app.getNode(name) is None
    check_raises(group.getChildren, "Group.getChildren()")  # a Group function
    check_raises(lambda: group.getNode(inner.getScriptName()), "Group.getNode()")
    check_raises(lambda: group.getInput(0), "Effect.getInput(0)")  # an Effect function
    check_raises(group.getScriptName, "Effect.getScriptName()")  # identity: only a deleted node still answers
    check_raises(lambda: group.createIntParam("n", "N"), "Effect.createIntParam()")  # a user parameter function
    # the App is a Group that is not a node
    dot = app.createNode(DOT)
    assert dot.getScriptName() in [n.getScriptName() for n in app.getChildren()]
    assert app.getNode(dot.getScriptName()) is not None


natronheadless.run(main)
