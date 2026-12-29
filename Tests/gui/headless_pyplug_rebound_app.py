"""A PyPlug can be created after a script rebinds the global "app" (#1525).

Needs Tests/data/pyplugs in NATRON_PLUGIN_PATH (set by Tests/CMakeLists.txt). In background mode,
the nodes are declared on "app"; the PyPlug creation looked its group node up on "app1", another App
object once "app" is rebound, and failed with "AttributeError: ... has no attribute
'NatronTestReboundApp1'". natron.getInstance(0) now returns app1 itself (headless_get_instance_bound_app.py): the
test gets another App object with natronheadless.other_app_object().
"""

from NatronEngine import natron

import natronheadless

PYPLUG = "fr.natron.test.ReboundApp"


def main(_):
    global app  # pylint: disable=global-statement
    assert PYPLUG in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG
    # rebinds the global to another App object for the same project than app1 (natron.getInstance(0) is app1 now)
    app = natronheadless.other_app_object()
    node = app.createNode(PYPLUG)
    assert node is not None, "createNode(%s) failed" % PYPLUG
    name = node.getScriptName()
    # the variable that #1525 is about: the group node is declared on the rebound app
    assert getattr(app, name, None) is not None, "%s is not declared on app" % name
    assert app.getNode(name + ".Inner") is not None, "the PyPlug did not create its Inner node"


natronheadless.run(main)
