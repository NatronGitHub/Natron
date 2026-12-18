"""The names that a project's layout writes into Python are names: one that is code is not run.

A project saved in the GUI keeps its layout: the name of each pane, which becomes a Python variable (app1.pane1), and,
for each Python panel, the name of the function that creates it, which is called when the project is loaded. Both are
read from the project file and were written into Python code as they were: a project file whose text there was an
expression ran it when it was opened, the panel function even without "Load workspace embedded within projects". A
panel function that is not a function name, or that names a callable that is not a function defined in Python (a
built-in, a method of the API), is now reported and the panel is not restored, and a pane whose name is not a Python
identifier gets a new name. A project with a real function name and pane names still restores both. A project
of Natron 2.5 or older calls its panel function as Natron 2.5 did, an expression included (#3070); Natron 2.5 named
its panes itself (pane1, pane2...).
"""
import __main__
import builtins
import os
import re
import shutil
import tempfile

import NatronEngine
import NatronGui
from natronpanes import *

RAN = "natronTestLayoutRan"  # the attribute of builtins that the hostile texts set
RAN_25 = "natronTestLayoutRan25"  # the one that the panel function of the Natron 2.5 project sets
made = []  # the calls of make_panel()
called = []  # the calls of natronTestLayoutCallable, a callable that is not a function


class Callable(object):
    """A callable object with a side effect, as a built-in or an API method is for this test: not a function."""

    def __call__(self):
        called.append(1)


__main__.natronTestLayoutCallable = Callable()


def make_panel():
    """The function that creates the Python panel, called again when a project that has it is loaded."""
    made.append(1)
    panel = NatronGui.PyPanel("fr.natron.test.layoutNamesPanel", "Layout names test panel", False, app)
    app.registerPythonPanel(panel, "make_panel")
    return panel


# the project calls it in __main__, where the test script's names are not
__main__.make_panel = make_panel


def chrs(text):
    """An expression that builds text without quotes, as chr(..)+chr(..)."""
    return "+".join("chr(%d)" % ord(c) for c in text)


def load(path, what):
    """Loads path in this window (see test_layout_project_preferences.py)."""
    check(app.resetProject(), "cannot reset the project before %s" % what)
    wait_idle()
    loaded = app.loadProject(path)
    check(loaded is not None, "%s: cannot load %s" % (what, path))
    check(natron.getInstance(1) is None, "%s opened another window" % what)
    wait_idle()
    process_deferred_deletes()


settings = natron.getSettings()
load_workspace = settings.getParam("loadProjectWorkspace")
saved_load_workspace = load_workspace.getValue()
root = tempfile.mkdtemp(prefix="natron-test-layout-names-")
try:
    load_workspace.setValue(True)
    home = pane_of(NODE_GRAPH_LABEL)[0]
    panel = make_panel()
    check(app.getTabWidget(home).appendTab(panel), "appendTab() failed")
    wait_idle()
    panes = open_pane_names()
    project = os.path.join(root, "layout.ntp")
    # as XML text, which the test edits
    check(app.saveProjectAs(project, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText)
          and os.path.isfile(project), "cannot save the project %s" % project)
    with open(project) as f:
        text = f.read()
    function_tag = "<PythonFunction>make_panel</PythonFunction>"
    name_tag = "<Name>%s</Name>" % home
    check(function_tag in text, "the project has no %s" % function_tag)
    check(name_tag in text, "the project has no %s" % name_tag)

    # the project as saved: the panel is made again, the panes keep their names
    del made[:]
    load(project, "loading the project")
    check(made, "make_panel() was not called when the project was loaded")
    check(open_pane_names() == panes, "the panes are %r, not %r" % (open_pane_names(), panes))

    # the same with code in place of the function and of a pane name
    hostile_function = "__import__(%s).__dict__.setdefault(%s, []).append(%s)" % (chrs("builtins"), chrs(RAN),
                                                                                 chrs("panel"))
    hostile_name = "a=__import__(%s).__dict__.setdefault(%s,[]).append(%s);b" % (chrs("builtins"), chrs(RAN),
                                                                                 chrs("pane"))
    hostile = os.path.join(root, "hostile.ntp")
    with open(hostile, "w") as f:
        f.write(text.replace(function_tag, "<PythonFunction>%s</PythonFunction>" % hostile_function)
                .replace(name_tag, "<Name>%s</Name>" % hostile_name))
    del made[:]
    load(hostile, "loading the project with code in its layout")
    check(not hasattr(builtins, RAN), "the layout's code ran: %r" % (getattr(builtins, RAN, None),))
    check(not made, "make_panel() was called for a panel whose function is code")
    names = open_pane_names()
    check(hostile_name not in names and len(names) == len(panes),
          "the panes are %r: the pane named with code was not renamed" % (names,))

    # the name of a callable that is not a function defined in Python: not called
    callable_project = os.path.join(root, "callable.ntp")
    with open(callable_project, "w") as f:
        f.write(text.replace(function_tag, "<PythonFunction>natronTestLayoutCallable</PythonFunction>"))
    del made[:]
    load(callable_project, "loading the project whose panel function is a callable object")
    check(not called, "the callable object of the layout was called: %r" % (called,))
    check(not made, "make_panel() was called for a panel whose function is a callable object")

    # the same project as Natron 2.5 saved it, its panel function an expression that gives make_panel: called
    natron25_function = "(__import__(%s).__dict__.setdefault(%s, []).append(%s), make_panel)[1]" % (
        chrs("builtins"), chrs(RAN_25), chrs("panel"))
    text25, versions = re.subn(r"<VersionMinor>[0-9]+</VersionMinor>", "<VersionMinor>5</VersionMinor>", text, count=1)
    check(versions == 1, "the project has no VersionMinor")
    natron25 = os.path.join(root, "natron25.ntp")
    with open(natron25, "w") as f:
        f.write(text25.replace(function_tag, "<PythonFunction>%s</PythonFunction>" % natron25_function))
    del made[:]
    load(natron25, "loading the Natron 2.5 project")
    check(getattr(builtins, RAN_25, None) == ["panel"],
          "the panel function of the Natron 2.5 project did not run once: %r" % (getattr(builtins, RAN_25, None),))
    check(made, "make_panel() was not called for the Natron 2.5 project")
finally:
    load_workspace.setValue(saved_load_workspace)
    shutil.rmtree(root, ignore_errors=True)
print("the layout's pane names and panel functions are names, not code")
