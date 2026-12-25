"""The callbacks of a PyPlug given to NatronRenderer as its script follow the rule of the Natron that exported it.

NatronRenderer runs the createInstance(app, app) of a script that defines one (AppInstance::loadPythonScript()), such
as a PyPlug exported by Natron. Like an installed PyPlug, a PyPlug exported by Natron 2.6 or later sets callbacks that
are function names only, from its script and from the createInstanceExt() of its extension module, while the
expressions that a PyPlug exported by Natron 2.5 sets keep running, as in Natron 2.5 (#3102). Natron ran the script
with the 2.5 rule whatever its exporter version.

ctest runs "NatronRenderer -l <this script> -t Tests/data/pyplug-script/NatronTestScriptCallbacks<25|26>.py"
(headless.pyplug_script_callbacks_25 and _26, Tests/CMakeLists.txt): the PyPlug is the script, and this one, run
after it (--onload), changes the parameters of the Groups Inner and InnerExt that it created, whose onParamChanged
callbacks are expressions, set by the PyPlug and by its extension module. NATRON_TEST_PYPLUG_SCRIPT is 25 or 26.
"""

import os

import natronheadless
from natronheadless import check

calls = []  # the callbacks that ran, by the key of handlers


def _param_changed(key):
    return lambda thisParam, thisNode, thisGroup, app, userEdited: calls.append(key)


# the callbacks of the PyPlugs: handlers['<key>'] (a module-level name of __main__, where the callbacks run)
handlers = {key: _param_changed(key) for key in ("script25", "scriptext25", "script26", "scriptext26")}


def main(app):
    version = os.environ.get("NATRON_TEST_PYPLUG_SCRIPT")
    check(version in ("25", "26"), "NATRON_TEST_PYPLUG_SCRIPT is %r, not 25 or 26" % version)
    runs = version == "25"
    failures = []  # both rows are checked, then the test fails with all that went wrong
    for name, key in (("Inner", "script" + version), ("InnerExt", "scriptext" + version)):
        node = app.getNode(name)
        if node is None:
            failures.append("the PyPlug script did not create %s" % name)
            continue
        text = node.getParam("onParamChanged").getValue()
        if text != "handlers[%r]" % key:
            failures.append("the onParamChanged of %s is %r" % (name, text))
            continue
        del calls[:]
        node.getParam("myInt").setValue(7)
        if (key in calls) != runs:
            failures.append("%s of the PyPlug exported by Natron %s.%s: the callback %s: %r"
                            % (name, version[0], version[1], "ran" if key in calls else "did not run", calls))
    check(not failures, "; ".join(failures))


natronheadless.run(main)
