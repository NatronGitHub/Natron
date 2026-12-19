"""A PyPlug in a directory whose name has an apostrophe, in a file whose name is not a module name, loads (#2785).

Needs NATRON_TEST_QUOTED_PYPLUG_PATH, a directory "pyplugs O'Brien" of the build tree that has
Tests/data/pyplug-file-name/natron-test-file-name.py and an empty __pycache__ directory, also in NATRON_PLUGIN_PATH
(set by Tests/CMakeLists.txt). The __pycache__ directory, Python's bytecode cache, is not added to sys.path.
Natron wrote the directory into a Python string between apostrophes, which broke the sys.path line, and the module
name into Python code ("import natron-test-file-name"), which is not valid Python.

The project's file name is given to its onProjectSave callback (beforeProjectSave) as it is: Natron wrote it between
double quotes, so that a project in a directory whose name has a double quote or a backslash broke the callback, and
a crafted name ran code at the save.
"""

import os
import sys
import tempfile

from NatronEngine import natron

import natronheadless

PYPLUG = "fr.natron.test.FileName"


def normalized(path):
    return os.path.normcase(os.path.abspath(path))


saved_names = []  # the file names that on_project_save() got


def on_project_save(filename, app, autoSave):  # pylint: disable=invalid-name
    del app, autoSave  # unused
    saved_names.append(filename)
    return filename


def check_project_save_file_name(app):
    """The onProjectSave callback gets the project's file name, quotes and backslashes included."""
    # Windows file names can't have a double quote or a backslash
    special = "q'u$o" if os.name == "nt" else "q\"u'o\\te\\n"
    with tempfile.TemporaryDirectory() as tmp:
        directory = os.path.join(tmp, special)
        os.mkdir(directory)
        path = os.path.join(directory, "save.ntp")
        app.getProjectParam("beforeProjectSave").setValue("on_project_save")
        try:
            assert app.saveProjectAs(path), "could not save " + path
        finally:
            app.getProjectParam("beforeProjectSave").setValue("")
        assert [normalized(p) for p in saved_names] == [normalized(path)], \
            "the onProjectSave callback got %r, not %r" % (saved_names, path)
        assert os.path.isfile(path), "%s was not written" % path


def main(app):
    check_project_save_file_name(app)
    path = os.environ.get("NATRON_TEST_QUOTED_PYPLUG_PATH")
    if not path:
        raise natronheadless.Skipped("NATRON_TEST_QUOTED_PYPLUG_PATH is not set")
    assert "'" in path, path
    # the PyPlugs search path goes into sys.path as it is
    assert normalized(path) in [normalized(p) for p in sys.path], "%s not in sys.path %r" % (path, sys.path)
    # but not Python's bytecode cache in it
    pycache = os.path.join(path, "__pycache__")
    assert os.path.isdir(pycache), pycache
    assert normalized(pycache) not in [normalized(p) for p in sys.path], "%s in sys.path %r" % (pycache, sys.path)
    assert PYPLUG in natron.getPluginIDs(), "%s was not loaded" % PYPLUG
    node = app.createNode(PYPLUG)
    assert node is not None, "createNode(%s) failed" % PYPLUG
    assert app.getNode(node.getScriptName() + ".Inner") is not None, "the PyPlug did not create its Inner node"


natronheadless.run(main)
