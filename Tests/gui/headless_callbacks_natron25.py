"""The callbacks of a file of Natron 2.5 run as in Natron 2.5, an expression included; those of 2.6 files are names.

Natron 2.5 evaluated the text of a callback parameter, so that an expression that gives a function, such as
handlers['cb'], was a callback. Natron 2.6 runs only a function name from a file that it saved (#3051), and keeps
running the texts of the files of Natron 2.5 or older as 2.5 did, and those that the Python API sets (#3070).

Tests/data/Callbacks-2.5.ntp, saved by Natron 2.5.0 (Tests/data/Callbacks-2.5.py), has such callbacks: the project's
afterProjectLoad and afterNodeCreated, and the afterNodeCreated and onParamChanged of a Group. They run when it is
loaded, and after a save by this version and a reload they don't. The PyPlugs NatronTestCallbacks25.py and
NatronTestCallbacks26.py (Tests/data/pyplugs, in the format of the exporters of Natron 2.5 and 2.6) set their Group's
onParamChanged to an expression: it runs for the first one only. So do NatronTestCallbacksExt25.py and
NatronTestCallbacksExt26.py, from the createInstanceExt() of their hand-written extension modules, which follow the rule
of the PyPlug that calls them (#3102).
The project part is skipped without openfx-misc's Transform and CornerPin (the project has a Tracker, which creates
them inside it); the PyPlugs are checked first, without them.
Needs NATRON_TEST_DATA (Tests/data) and Tests/data/pyplugs in NATRON_PLUGIN_PATH (set by Tests/CMakeLists.txt).
"""

import os
import tempfile

from NatronEngine import natron

import natronheadless
from natronheadless import check

DOT = "fr.inria.built-in.Dot"
PYPLUG_25 = "fr.natron.test.Callbacks25"
PYPLUG_26 = "fr.natron.test.Callbacks26"
PYPLUG_EXT_25 = "fr.natron.test.CallbacksExt25"
PYPLUG_EXT_26 = "fr.natron.test.CallbacksExt26"
calls = []  # the callbacks that ran, by the key of handlers


def _node_created(key):
    return lambda thisNode, app, userEdited: calls.append(key)  # the argument names that Natron checks


def _param_changed(key):
    return lambda thisParam, thisNode, thisGroup, app, userEdited: calls.append(key)


# the callbacks of the files: handlers['<key>'] (a module-level name of __main__, where the callbacks run)
handlers = {
    "afterProjectLoad": lambda app: calls.append("afterProjectLoad"),
    "projectAfterNodeCreated": _node_created("projectAfterNodeCreated"),
    "groupAfterNodeCreated": _node_created("groupAfterNodeCreated"),
    "onParamChanged": _param_changed("onParamChanged"),
    "pyplug25": _param_changed("pyplug25"),
    "pyplug26": _param_changed("pyplug26"),
    "ext25": _param_changed("ext25"),
    "ext26": _param_changed("ext26"),
}
EXPECTED_25 = ["afterProjectLoad", "projectAfterNodeCreated", "groupAfterNodeCreated", "onParamChanged"]


def exercise(app):
    """Creates a node in the Group and changes its param: the callbacks that ran (afterProjectLoad at the load)."""
    group = app.getNode("CallbackGroup")
    check(group is not None, "no CallbackGroup")
    texts = (app.getProjectParam("afterNodeCreated").getValue(), group.getParam("onParamChanged").getValue())
    check(texts == ("handlers['projectAfterNodeCreated']", "handlers['onParamChanged']"),
          "the callbacks are not those of the file: %r" % (texts,))
    app.createNode(DOT, -1, group)
    group.getParam("myInt").setValue(group.getParam("myInt").getValue() + 1)
    ran = sorted(set(calls))
    del calls[:]
    return ran


def check_pyplugs(app):
    """The expression that a PyPlug, or its extension module, sets runs if Natron 2.5 exported the PyPlug."""
    ids = natron.getPluginIDs()
    for plugin in (PYPLUG_25, PYPLUG_26, PYPLUG_EXT_25, PYPLUG_EXT_26):
        check(plugin in ids, "the PyPlug %s is not loaded (NATRON_PLUGIN_PATH=%s)"
              % (plugin, os.environ.get("NATRON_PLUGIN_PATH", "")))
    for plugin, key, runs in ((PYPLUG_25, "pyplug25", True), (PYPLUG_26, "pyplug26", False),
                              (PYPLUG_EXT_25, "ext25", True), (PYPLUG_EXT_26, "ext26", False)):
        node = app.createNode(plugin)
        check(node is not None, "could not create " + plugin)
        text = node.getParam("onParamChanged").getValue()
        check(text == "handlers[%r]" % key, "the onParamChanged of %s is %r" % (plugin, text))
        del calls[:]
        node.getParam("myInt").setValue(7)
        check((key in calls) == runs, "%s: the callback ran: %r" % (plugin, calls))


def main(app):
    # the PyPlugs need no OpenFX plug-in: before the skip below
    check_pyplugs(app)
    data = os.environ.get("NATRON_TEST_DATA")
    if not data:
        raise natronheadless.Skipped("NATRON_TEST_DATA is not set")
    natronheadless.require_plugins(*natronheadless.TRACKER_PLUGINS)
    del calls[:]
    loaded = app.loadProject(os.path.join(data, "Callbacks-2.5.ntp"))
    check(loaded is not None, "could not load Callbacks-2.5.ntp")
    ran = exercise(loaded)
    check(ran == sorted(EXPECTED_25), "in the Natron 2.5 project, the callbacks that ran are %r" % ran)

    # saved by this version: the same texts are not run
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "callbacks.ntp")
        check(loaded.saveProjectAs(path), "could not save " + path)
        del calls[:]
        reloaded = loaded.loadProject(path)
        check(reloaded is not None, "could not load " + path)
        ran = exercise(reloaded)
        check(ran == [], "in the project saved again, the callbacks that ran are %r" % ran)


natronheadless.run(main)
