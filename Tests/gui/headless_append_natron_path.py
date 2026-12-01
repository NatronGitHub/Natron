"""natron.appendToNatronPath() in init.py loads the PyPlugs of the directory now, and doesn't save it (#1271).

Needs Tests/data/append-natron-path/init in NATRON_PLUGIN_PATH and NATRON_TEST_APPENDED_PATH set to
Tests/data/append-natron-path/appended (set by Tests/CMakeLists.txt): the init.py of the first one adds the second
one. Its PyPlug was only registered at the next start, and the path was added to the "PyPlugs search path"
preference, which saved it with the preferences.
"""

import os

from NatronEngine import natron

import natronheadless

PYPLUG = "fr.natron.test.AppendedPath"


def main(app):
    appended = os.environ.get("NATRON_TEST_APPENDED_PATH")
    if not appended:
        raise natronheadless.Skipped("NATRON_TEST_APPENDED_PATH is not set")
    assert appended in natron.getNatronPath(), "%s not in the Natron path %r" % (appended, natron.getNatronPath())
    assert PYPLUG in natron.getPluginIDs(), "the PyPlug of the appended path was not loaded at startup"
    node = app.createNode(PYPLUG)
    assert node is not None, "createNode(%s) failed" % PYPLUG
    saved = natron.getSettings().getParam("groupPluginsSearchPath").getValue()
    assert appended not in saved, "the appended path is in the PyPlugs search path preference: %r" % saved


natronheadless.run(main)
