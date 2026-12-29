# A placeholder (the node of a plug-in that is missing) is shown disabled in the node graph as soon as the project is
# loaded, with the badge of its error message, which names the plug-in, before any render (#2800). The viewer, which
# renders the node graph through the placeholder, passes its input through, and its render doesn't clear the message
# (a viewer render clears the messages of the nodes upstream). The badge used to appear after the first render only,
# which failed, and the node was not drawn disabled.
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

DOT = "fr.inria.built-in.Dot"
MISSING = "net.natron.test.NoSuchPlugin"
PLACEHOLDER = "fr.inria.built-in.Placeholder"
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText
require_plugin(GENERATOR)

tmpdir = tempfile.mkdtemp(prefix="natron-test-2800-")
try:
    generator = app.createNode(GENERATOR)
    missing = app.createNode(DOT)
    check(generator is not None and missing is not None, "createNode failed")
    check(generator.setScriptName("Generator") and missing.setScriptName("Missing"), "setScriptName failed")
    missing.connectInput(0, generator)
    viewer_node(app).connectInput(0, missing)
    project = os.path.join(tmpdir, "placeholder.ntp")
    check(app.saveProjectAs(project, TEXT), "saveProjectAs(%s) failed" % project)
    with open(project, "rb") as f:
        data = f.read()
    name = data.find(b"<Plugin_script_name>Missing</Plugin_script_name>")
    tag = b"<Plugin_id>" + DOT.encode() + b"</Plugin_id>"
    index = data.find(tag, name)
    check(name >= 0 and index >= 0, "no Missing node in the saved project")
    with open(project, "wb") as f:
        f.write(data[:index] + b"<Plugin_id>" + MISSING.encode() + b"</Plugin_id>" + data[index + len(tag):])

    check(app.resetProject(), "resetProject() failed")
    wait_idle()
    # placeholders, without the dialog
    loaded = app.loadProject(project, NatronEngine.Natron.MissingPluginsActionEnum.eMissingPluginsActionPlaceholder)
    check(loaded is not None, "the project was not loaded")
    node = loaded.getNode("Missing")
    check(node is not None and node.getPluginID() == PLACEHOLDER, "Missing is not a placeholder")

    def check_badges(when):
        badges = NatronGuiTest.getNodeBadges("Missing")
        print("%s: %r" % (when, badges))
        check(badges["disabled"], "%s: the placeholder is not drawn disabled" % when)
        check(badges["message"], "%s: the placeholder has no message badge" % when)
        check(MISSING in badges["toolTip"] and "disabled" in badges["toolTip"],
              "%s: the tool tip of the placeholder is %r" % (when, badges["toolTip"]))
        check(not NatronGuiTest.getNodeBadges("Generator")["disabled"], "%s: the Generator is drawn disabled" % when)

    # before the events that render the viewer are processed
    check_badges("after the load")
    wait_idle()
    check_badges("after the viewer's render")
    # the Generator's 0.5 through the placeholder (8-bit, after the display LUT: about 188)
    fit_viewer("Viewer1")
    cx, cy = rod_center(loaded.getNode("Generator"))
    r = displayed_red(cx, cy)
    check(150 < r < 220, "the viewer shows %r through the placeholder" % r)
    check_badges("after the viewer's redraw")
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
