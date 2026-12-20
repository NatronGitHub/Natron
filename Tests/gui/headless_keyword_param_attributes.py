"""A user parameter, page or group named with a Python keyword has its Python attribute, in the projects saved as
Python too.

Natron declares each parameter of a node to Python as an attribute of the node, named after the parameter. A user
parameter may be named with a keyword ("if"), as in Natron 2.5, but "app1.Group1.if = ..." is a SyntaxError, and
Node::declarePythonFields() declares all the parameters of the node in one script: no parameter of the node got its
attribute, the error was printed, and removing the parameter printed another one. An expression on that parameter
could not be set ("thisParam = thisNode.if", and its function "app1.Group1.if.expression0"), and a project or PyPlug
saved as Python ("lastNode.if = param") could not be loaded. Once the attribute existed, the onParamChanged callback
of the node, called as "callback(app1.Group1.if, ...)", was a SyntaxError on each change of the parameter. These
attributes are now set, read and deleted with setattr(), getattr() and delattr() for a keyword, and for "__debug__",
which "app1.Group1.__debug__ = ..." can't set either. Built-in nodes only.
"""

import __main__  # app1, whose attributes Natron declares (natron.getInstance(0) is another App object)
import os
import tempfile

import NatronEngine

import natronheadless

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum
check = natronheadless.check


def check_attributes(what):
    """Group1 has the attributes of its parameters, page and group named with keywords."""
    group = getattr(__main__.app1, "Group1", None)
    check(group is not None, "%s: no attribute Group1" % what)
    for name in ("while", "if", "after", "elif", "__debug__"):
        param = getattr(group, name, None)
        check(param is not None, "%s: Group1 has no attribute %r" % (what, name))
        check(param.getScriptName() == name,
              "%s: the attribute %r is the parameter %r" % (what, name, param.getScriptName()))
    # the expression of the parameter "if" uses thisParam
    check(getattr(group, "if").get(3) == 6, "%s: the expression of if gives %r" % (what, getattr(group, "if").get(3)))


def make(app):
    group = app.createNode("fr.inria.built-in.Group")
    group.setScriptName("Group1")
    page = group.createPageParam("while", "While")
    keyword = group.createIntParam("if", "If")
    page.addParam(keyword)
    after = group.createIntParam("after", "After")
    page.addParam(after)
    debug = group.createIntParam("__debug__", "Debug")
    page.addParam(debug)
    folder = group.createGroupParam("elif", "Elif")
    page.addParam(folder)
    inside = group.createIntParam("inside", "Inside")
    folder.addParam(inside)
    group.refreshUserParamsGUI()
    keyword.setExpression("2 * frame if thisParam.getScriptName() == 'if' else -1", False)
    return group


def main(app):
    _, output = natronheadless.output_of(make, app)
    natronheadless.check_no_python_error(output, "making the parameters")
    check_attributes("new")
    check(getattr(__main__.app1.Group1, "inside", None) is not None, "Group1 has no attribute inside")

    with tempfile.TemporaryDirectory() as root:
        for fmt, name in ((FORMATS.eProjectFileFormatText, "params.ntp"),
                          (FORMATS.eProjectFileFormatPython, "params.py")):
            path = os.path.join(root, name)
            check(app.saveProjectCopy(path, fmt), "could not save " + path)
        for name in ("params.ntp", "params.py"):
            path = os.path.join(root, name)
            loaded, output = natronheadless.output_of(app.loadProject, path)
            check(loaded is not None, "could not load " + path)
            natronheadless.check_no_python_error(output, "loading " + path)
            check(not loaded.projectLoadedWithErrors(), "%s loaded with errors" % name)
            check_attributes(name)
            app = loaded

    # the onParamChanged callback of the node gets the parameter (a function name of __main__, where callbacks run)
    group = __main__.app1.Group1
    changed = []
    __main__.keywordParamChanged = lambda thisParam, thisNode, thisGroup, app, userEdited: changed.append(
        thisParam.getScriptName())
    group.getParam("onParamChanged").setValue("keywordParamChanged")
    keyword = group.createIntParam("pass", "Pass")
    group.refreshUserParamsGUI()
    _, output = natronheadless.output_of(keyword.setValue, 3)
    natronheadless.check_no_python_error(output, "changing the parameter pass")
    check("pass" in changed, "the onParamChanged callback did not get the parameter pass: %r" % changed)
    group.getParam("onParamChanged").setValue("")

    # removed: its attribute goes
    _, output = natronheadless.output_of(group.removeParam, getattr(group, "if"))
    natronheadless.check_no_python_error(output, "removing the parameter if")
    check(not hasattr(__main__.app1.Group1, "if"), "the attribute of the removed parameter if is still there")


natronheadless.run(main)
