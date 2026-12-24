"""A table value that is not a table, set from Python, raises ValueError in every build (#3136).

The project's paths and views, and a multi-path parameter, are tables: each cell between a start tag and an end tag
of its column (<Name>a</Name><Value>b</Value>). A debug build asserted on a cell without its end tag before the error
could be raised, and a release build set the value, which failed later where it was read. Now set(), setValue(),
setValueAtTime() and setDefaultValue() raise ValueError, and the parameter keeps its value. A path parameter that is
not a multi-path is not a table: it accepts such a text. The script of a PyPlug being created sets the value it has,
as in Natron 2.5, with a warning (Tests/data/pyplugs/NatronTestMalformedTable.py, in NATRON_PLUGIN_PATH), and so does
the script of a project saved as Python, which writes that value: the project saved with it, as a .ntp and as a .py,
loads again.
"""

import os
import re
import tempfile

import NatronEngine

import natronheadless

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum

PYPLUG = "fr.natron.test.MalformedTable"
MALFORMED = ("<Name>a", "<Name>a</Name><Value>b", "<Name>a</Name><Value>")


def check_refused(param, value, default=False):
    """Checks that setting value raises ValueError and keeps the value of param (and its default if default)."""
    before = param.getValue()
    calls = [param.setValue, param.set, lambda v: param.setValueAtTime(v, 3)]
    if default:
        calls.append(param.setDefaultValue)
    default_before = param.getDefaultValue()
    for call in calls:
        try:
            call(value)
        except ValueError as e:
            assert "wrongly encoded" in str(e), str(e)
        else:
            raise AssertionError("%r(%r) did not raise ValueError" % (call, value))
        assert param.getValue() == before, (param.getValue(), before)
        assert param.getDefaultValue() == default_before, (param.getDefaultValue(), default_before)


def main(app):
    # the views are decoded as soon as they change (a debug build aborted there)
    views = app.getProjectParam("viewsList")
    assert views is not None
    check_refused(views, "<Name>Main")
    assert app.getViewNames(), app.getViewNames()

    paths = app.getProjectParam("projectPaths")
    assert paths is not None
    for value in MALFORMED:
        check_refused(paths, value)
    # a well-formed table is set
    paths.setValue(paths.getValue() + "<Name>natronTest</Name><Value>/tmp</Value>")
    assert ["natronTest", "/tmp"] in [list(row) for row in paths.getTable()], paths.getTable()

    # a user multi-path parameter, its default value included, and a single path, which is not a table
    group = app.createNode("fr.inria.built-in.Group")
    multi = group.createPathParam("multi", "Multi")
    multi.setAsMultiPathTable()
    for value in MALFORMED:
        check_refused(multi, value, default=True)
    multi.setValue("<Name>a</Name><Value>/tmp</Value>")
    assert [list(row) for row in multi.getTable()] == [["a", "/tmp"]], multi.getTable()
    single = group.createPathParam("single", "Single")
    single.setValue("<Name>a")
    assert single.getValue() == "<Name>a", single.getValue()

    # a PyPlug's script sets the value it has, as Natron 2.5 did
    pyplug = app.createNode(PYPLUG)
    assert pyplug is not None, "the PyPlug %s is not found (NATRON_PLUGIN_PATH)" % PYPLUG
    param = pyplug.getParam("paths")
    assert param is not None
    assert param.getValue() == "<Name>a", param.getValue()
    name = pyplug.getScriptName()

    with tempfile.TemporaryDirectory() as tmp:
        ntp = os.path.join(tmp, "malformed.ntp")
        py = os.path.join(tmp, "malformed.py")
        assert app.saveProjectCopy(ntp, FORMATS.eProjectFileFormatText), "save as .ntp failed"
        assert app.saveProjectCopy(py, FORMATS.eProjectFileFormatPython), "save as .py failed"
        # the project script sets the PyPlug parameter's value itself (the PyPlug sets it too, when the script makes
        # the node): its load runs the exemption
        with open(py, encoding="utf-8") as f:
            text = f.read()
        assert re.search(r'getParam\("paths"\)\s*if param is not None:\s*param\.setValue\("<Name>a"\)', text), \
            "the Python project doesn't set the malformed value of the PyPlug's parameter"
        for path in (ntp, py):
            loaded = app.loadProject(path)
            assert loaded is not None, "could not load " + path
            assert not loaded.projectLoadedWithErrors(), path + " loaded with errors"
            param = loaded.getNode(name).getParam("paths")
            assert param is not None and param.getValue() == "<Name>a", (path, param and param.getValue())
            app = loaded


natronheadless.run(main)
