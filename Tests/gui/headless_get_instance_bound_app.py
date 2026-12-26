"""natron.getInstance() returns the object that Natron bound as app1 (and app), so that a script that rebinds "app" to
it after loading a project keeps the expressions of that project working.

In background mode, the variables of the nodes of the project (app.Source, which the expressions read) are attributes
of the object bound as app and app1. natron.getInstance(0) returned a new App object for the same project, without
those attributes: after "app = natron.getInstance(0)" in a "NatronRenderer -t" script, every expression of the loaded
project failed with an AttributeError, and its parameter kept a stale value. natron.getActiveInstance(),
App.loadProject() and Effect.getContainerGroup() return the bound object too. When app1 is not an object of the
project (a script rebound it), natron.getInstance(0) still returns an object of the project.
"""

import os
import tempfile

from NatronEngine import natron

import natronheadless

GROUP = "fr.inria.built-in.Group"
EXPRESSIONS = ("Source.value.get()", "app.Source.value.get()", "app1.Source.value.get()",
               "thisGroup.Source.value.get()")
check = natronheadless.check


def make(app):
    """The project: Source, and Target, whose parameters read Source through each form of EXPRESSIONS."""
    source = app.createNode(GROUP)
    source.setScriptName("Source")
    source.createDoubleParam("value", "Value").set(33.)
    target = app.createNode(GROUP)
    target.setScriptName("Target")
    for i, expression in enumerate(EXPRESSIONS):
        param = target.createDoubleParam("result%d" % i, "Result %d" % i)
        check(param.setExpression(expression, False), expression)
    target.refreshUserParamsGUI()


def check_expressions(expected, what):
    """The parameters of Target read the value of Source, expected, through each expression."""
    target = app1.getNode("Target")
    for i, expression in enumerate(EXPRESSIONS):
        value = target.getParam("result%d" % i).get()
        check(value == expected, "%s: %s gives %r, not %r" % (what, expression, value, expected))


def main(_):
    global app  # pylint: disable=global-statement
    make(app)
    with tempfile.TemporaryDirectory() as root:
        path = os.path.join(root, "expressions.ntp")
        check(app.saveProjectAs(path), "could not save " + path)
        loaded, output = natronheadless.output_of(app.loadProject, path)
        check(loaded is not None, "could not load " + path)
        natronheadless.check_no_python_error(output, "loading " + path)

    app = natron.getInstance(0)  # rebinds the global that the variables of the nodes are declared on
    source = app.getNode("Source")
    # the expressions read the new value of Source, through the attribute Source of app
    _, output = natronheadless.output_of(source.getParam("value").set, 44.)
    natronheadless.check_no_python_error(output, "setting Source.value")
    check_expressions(44., "after app = natron.getInstance(0)")
    check(getattr(app, "Source", None) == source, "app has no attribute Source")

    check(app is app1, "natron.getInstance(0) is another object than app1")
    check(natron.getInstance(0) is app, "natron.getInstance(0) gives another object each time")
    check(loaded is app1, "App.loadProject() returned another object than app1")
    check(natron.getActiveInstance() is app1, "natron.getActiveInstance() is another object than app1")
    check(source.getContainerGroup() is app1, "Effect.getContainerGroup() is another object than app1")

    # app1 rebound to something else: natron.getInstance(0) is a new object of the project
    other = natronheadless.other_app_object()
    check(other.getNode("Source") == source, "the other App object is not of the project")
    check(natron.getInstance(0) is app1, "natron.getInstance(0) is not app1 once app1 is bound again")


natronheadless.run(main)
