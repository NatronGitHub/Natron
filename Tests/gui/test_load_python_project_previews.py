# The previews of the nodes of a project saved as Python render after its load. While its decoders and encoders read
# their files and get the values that the script set, no node of the project renders
# (AppInstance::runPythonProjectScript()): their previews are forbidden then (Node::forbidPreviews_blocking()), and
# allowed again at the end. A node whose previews stay forbidden never draws its preview again. The test plug-in's
# generator, which no viewer shows, renders only for its preview, which this test turns on after the load (the Preview
# checkbox is not saved, and only the Reads have it on by default). The saved file gives its "wide" parameter another
# value than the one it had when its preview rendered before the save, so that the preview after the load is not the
# cached image of that one.
# Second, a preview that evaluates a Python expression is rendering when the load waits for it, from app.loadProject():
# the load releases the GIL while it waits.
import os
import re
import shutil
import tempfile

import NatronEngine
from natrontest import *

GENERATOR = "net.natron.test.Generator"  # Tests/OfxTestPlugin/NatronTestPlugin.cpp

require_plugin(GENERATOR)
check(app.getProjectParam("autoPreviews").getValue(), "the project doesn't compute the previews")
tmpdir = tempfile.mkdtemp(prefix="natron-test-previews-")
try:
    generator = app.createNode(GENERATOR)
    check(generator is not None, "createNode(%s) failed" % GENERATOR)
    generator.setScriptName("Previewed")
    for viewer in [n for n in app.getChildren() if n.getPluginID() == "fr.inria.built-in.Viewer"]:
        for i in range(viewer.getMaxInputCount()):
            viewer.disconnectInput(i)
    generator.getParam("wide").setValue(True)
    set_test_plugin_counter("Generator.render", 0)
    generator.getParam("enablePreview").setValue(False)
    generator.getParam("enablePreview").setValue(True)
    # the way this test sees a preview
    check(wait_until(lambda: test_plugin_counter("Generator.render") > 0, 30),
          "the preview of the generator was not rendered before the save")
    wait_idle()
    project = os.path.join(tmpdir, "previews.py")
    check(app.saveProjectAs(project, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatPython),
          "saveProjectAs(%s) failed" % project)
    with open(project) as f:
        text = f.read()
    text, count = re.subn(r'(getParam\("wide"\)\n(?:[^\n]*\n){0,3}?\s*param\.setValue\()True(\))', r"\g<1>False\g<2>",
                          text)
    check(count == 1, "previews.py saves wide True %d times" % count)
    with open(project, "w") as f:
        f.write(text)
    check(app.resetProject(), "resetProject() failed")
    wait_idle()
    set_test_plugin_counter("Generator.render", 0)
    loaded = app.loadProject(project)
    check(loaded is not None, "the project was not loaded")
    wait_idle()
    previewed = loaded.getNode("Previewed")
    check(previewed is not None, "the loaded project has no node Previewed")
    check(test_plugin_counter("Generator.render") == 0, "the generator rendered at the load, before its preview was on")
    previewed.getParam("enablePreview").setValue(True)
    check(wait_until(lambda: test_plugin_counter("Generator.render") > 0, 30),
          "the preview of the generator was not rendered after the load of the Python project")
    check(loaded.resetProject(), "resetProject() failed")
    wait_idle()

    # A preview that is still rendering when the decoders get their values, and that evaluates a Python expression
    # (which takes the GIL), while the project is loaded from Python (app.loadProject(), the GIL held): the load
    # waits for that preview with the GIL released, else neither ends (the test times out). The saved file turns the
    # preview on and gives "wide", which the generator reads at each render, an expression that sleeps.
    slow = loaded.createNode(GENERATOR)
    check(slow is not None, "createNode(%s) failed" % GENERATOR)
    slow.setScriptName("Slow")
    wait_idle()
    project = os.path.join(tmpdir, "slow_preview.py")
    check(loaded.saveProjectAs(project, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatPython),
          "saveProjectAs(%s) failed" % project)
    with open(project) as f:
        text = f.read()
    text, count = re.subn(r'(\n(\s*)lastNode\.setScriptName\("Slow"\)\n)',
                          r'\g<1>\g<2>lastNode.getParam("enablePreview").setValue(True)\n'
                          r'\g<2>lastNode.getParam("wide").setExpression("__import__(\'time\').sleep(2) or False", False)\n',
                          text)
    check(count == 1, "slow_preview.py names Slow %d times" % count)
    with open(project, "w") as f:
        f.write(text)
    check(loaded.resetProject(), "resetProject() failed")
    wait_idle()
    set_test_plugin_counter("Generator.render", 0)
    slow_loaded = loaded.loadProject(project)
    check(slow_loaded is not None, "slow_preview.py was not loaded")
    wait_idle()
    check(slow_loaded.getNode("Slow") is not None, "the loaded project has no node Slow")
    check(wait_until(lambda: test_plugin_counter("Generator.render") > 0, 30),
          "the preview of Slow was not rendered at the load of slow_preview.py")
    check(slow_loaded.resetProject(), "resetProject() failed")
    wait_idle()
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
