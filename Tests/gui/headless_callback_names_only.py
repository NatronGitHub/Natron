"""A node's Python callbacks from a project file are function names: one whose text is an expression is not run (#3051).

Natron wrote the text of a callback parameter (onInputChanged, a Group's afterNodeCreated, ...) into Python code to
check its signature, before it knew that the text named a function: an expression there ran at each call, when a
project was loaded or nodes were pasted. A text that the Python API sets still runs as in Natron 2.5, an expression
included (#3070: headless_callbacks_natron25.py tests the files of Natron 2.5), but once the project is saved and
loaded again, such a callback is an invalid one, which does nothing. A callback named by a name, or by a dotted name,
runs, also after the reload.
The nodes with an onInputChanged callback are filters of the test plug-ins (Tests/OfxTestPlugin, MultiPAR: a Dot has
no onInputChanged parameter), which Tests/CMakeLists.txt puts in OFX_PLUGIN_PATH.
"""

import builtins
import os
import tempfile
import types

import natronheadless

DOT = "fr.inria.built-in.Dot"
GROUP = "fr.inria.built-in.Group"
FILTER = "net.natron.test.MultiPAR"
RAN = "natronTest3051Ran"  # the list in builtins that the side effects and the callbacks append to
callbacks_run = []


def expression(what):
    """A callback text that is an expression with a side effect, which evaluates to a function (print)."""
    return "(__import__('builtins').__dict__.setdefault(%r, []).append(%r), print)[1]" % (RAN, what)


def on_input_changed(inputIndex, thisNode, thisGroup, app):  # pylint: disable=invalid-name
    del inputIndex, thisGroup, app  # unused
    callbacks_run.append("onInputChanged " + thisNode.getScriptName())


def after_node_created(thisNode, app, userEdited):  # pylint: disable=invalid-name
    del app, userEdited  # unused
    callbacks_run.append("afterNodeCreated " + thisNode.getScriptName())


# a dotted name: an attribute of a module-level object
callbacks = types.SimpleNamespace(on_input_changed=on_input_changed)


def side_effects():
    return list(getattr(builtins, RAN, []))


def main(app):
    # built with the tests: missing, it is a broken build, not a reason to skip
    natronheadless.check(FILTER in natronheadless.natron.getPluginIDs(),
                         "no %s: the test plug-ins are not in OFX_PLUGIN_PATH" % FILTER)
    group = app.createNode(GROUP)
    group.setScriptName("CallbackGroup")
    source = app.createNode(DOT)
    source.setScriptName("Source")
    hostile = app.createNode(FILTER)
    hostile.setScriptName("Hostile")
    for node, name in ((group, "afterNodeCreated"), (hostile, "onInputChanged")):
        natronheadless.check(node.getParam(name) is not None, "%s has no %s parameter" % (node.getScriptName(), name))
    group.getParam("afterNodeCreated").setValue(expression("afterNodeCreated"))
    hostile.getParam("onInputChanged").setValue(expression("onInputChanged"))
    app.createNode(DOT, -1, group)
    hostile.connectInput(0, source)
    # set by the Python API: as in Natron 2.5 (each text runs twice: for the signature, then for the call)
    natronheadless.check(sorted(set(side_effects())) == ["afterNodeCreated", "onInputChanged"],
                         "the callback expressions set by Python did not run: %r" % side_effects())
    # closing this project at the load below would disconnect Hostile, and run its callback: disconnect it now
    hostile.disconnectInput(0)
    getattr(builtins, RAN)[:] = []

    # callbacks that are names still run
    named = app.createNode(FILTER)
    named.setScriptName("Named")
    named.getParam("onInputChanged").setValue("on_input_changed")
    dotted = app.createNode(FILTER)
    dotted.setScriptName("Dotted")
    dotted.getParam("onInputChanged").setValue("callbacks.on_input_changed ")  # trailing spaces are allowed
    named_group = app.createNode(GROUP)
    named_group.setScriptName("NamedGroup")
    named_group.getParam("afterNodeCreated").setValue("after_node_created")
    named.connectInput(0, source)
    dotted.connectInput(0, source)
    inner = app.createNode(DOT, -1, named_group)
    for expected in ("onInputChanged Named", "onInputChanged Dotted", "afterNodeCreated " + inner.getScriptName()):
        natronheadless.check(expected in callbacks_run, "the callback %r did not run: %r" % (expected, callbacks_run))

    # after a save and a reload, as a project or a node clipboard from elsewhere
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "callbacks.ntp")
        natronheadless.check(app.saveProjectAs(path), "could not save " + path)
        del callbacks_run[:]
        loaded = app.loadProject(path)
        natronheadless.check(loaded is not None, "could not load " + path)
        natronheadless.check(not side_effects(), "a callback expression ran at the load: %r" % side_effects())
        # the hostile texts are still there: the checks below are not vacuous
        for node, name, what in (("Hostile", "onInputChanged", "onInputChanged"),
                                 ("CallbackGroup", "afterNodeCreated", "afterNodeCreated")):
            value = loaded.getNode(node).getParam(name).getValue()
            natronheadless.check(value == expression(what), "the saved %s of %s is %r" % (name, node, value))
        loaded.createNode(DOT, -1, loaded.getNode("CallbackGroup"))
        loaded.getNode("Hostile").connectInput(0, loaded.getNode("Source"))
        natronheadless.check(not side_effects(), "a callback expression ran after the load: %r" % side_effects())
        loaded.getNode("Named").disconnectInput(0)
        loaded.getNode("Dotted").disconnectInput(0)
        reloaded_inner = loaded.createNode(DOT, -1, loaded.getNode("NamedGroup"))
        for expected in ("onInputChanged Named", "onInputChanged Dotted",
                         "afterNodeCreated " + reloaded_inner.getScriptName()):
            natronheadless.check(expected in callbacks_run,
                                 "the callback %r did not run after the load: %r" % (expected, callbacks_run))


natronheadless.run(main)
