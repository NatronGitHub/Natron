# Functional test: in the GUI, with several projects, the functions of the Python API that return the App of a
# project return the object that Natron bound as app<N> in __main__ (a GuiApp), never a new one: natron.getInstance(),
# natron.getGuiInstance(), natron.getActiveInstance(), App.newProject(), App.loadProject() (into a new window) and
# Effect.getContainerGroup(). The variables of the nodes (app2.Dot1) are attributes of that object only. In background
# mode, see headless_get_instance_bound_app.py. Each check is recorded, and the test fails at the end with all those
# that failed.
import os
import shutil
import tempfile

import __main__

import NatronGuiTest
from natrontest import *

failures = []


def expect(condition, message):
    """Records message if condition is false, so that the later checks still run."""
    if not condition:
        failures.append(message)


def bound(app_id):
    """The object bound as app<app_id + 1> in __main__."""
    return getattr(__main__, "app%d" % (app_id + 1), None)


expect(app is __main__.app1, "the app of the test is not app1")
for what, obj in (("getInstance(0)", natron.getInstance(0)), ("getGuiInstance(0)", natron.getGuiInstance(0))):
    expect(obj is __main__.app1, "natron.%s is another object than app1" % what)

second = app.newProject()
wait_idle()
check(second is not None, "newProject() failed")
app_id = second.getAppID()
name = "app%d" % (app_id + 1)
expect(second is bound(app_id), "newProject() returned another object than %s" % name)
for what, obj in (("getInstance", natron.getInstance(app_id)), ("getGuiInstance", natron.getGuiInstance(app_id))):
    expect(obj is bound(app_id), "natron.%s(%d) is another object than %s" % (what, app_id, name))
expect(natron.getInstance(0) is __main__.app1, "natron.getInstance(0) is another object than app1")
active = natron.getActiveInstance()
expect(active is __main__.app1 or active is bound(app_id),
       "natron.getActiveInstance() is a new object: %r" % (active,))

dot = second.createNode("fr.inria.built-in.Dot")
check(dot is not None, "createNode(Dot) failed")
expect(dot.getContainerGroup() is bound(app_id), "Effect.getContainerGroup() is another object than %s" % name)
expect(getattr(natron.getInstance(app_id), dot.getScriptName(), None) == dot,
       "natron.getInstance(%d) has no attribute %s" % (app_id, dot.getScriptName()))

# App.loadProject() from a saved project that has nodes opens the file in a new window, a new instance
tmpdir = tempfile.mkdtemp(prefix="natron-test-bound-app-")
third = None
try:
    current = os.path.join(tmpdir, "current.ntp")
    check(second.saveProjectAs(current), "saveProjectAs(%s) failed" % current)
    path = os.path.join(tmpdir, "dot.ntp")
    # another file: a project that is open already is not opened again
    check(second.saveProjectCopy(path), "saveProjectCopy(%s) failed" % path)
    instances = natron.getNumInstances()
    third = second.loadProject(path)
    wait_idle()
    check(third is not None, "loadProject(%s) failed" % path)
    check(natron.getNumInstances() == instances + 1, "loadProject() did not open a new window")
    third_name = "app%d" % (third.getAppID() + 1)
    expect(third is bound(third.getAppID()), "loadProject() returned another object than %s" % third_name)
    expect(natron.getInstance(third.getAppID()) is bound(third.getAppID()),
           "natron.getInstance(%d) is another object than %s" % (third.getAppID(), third_name))
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)

for project in (third, second):
    if project is not None:
        NatronGuiTest.setDialogAnswers(["discard"])  # "Save changes?" if it is asked
        check(project.closeProject(), "closeProject() failed")
        wait_idle()

check(not failures, "%d failed checks:\n%s" % (len(failures), "\n".join(failures)))
