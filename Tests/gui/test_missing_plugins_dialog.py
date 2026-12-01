# The dialog of a project load with missing plug-ins (#2134): it names the nodes, and its answers keep placeholder
# nodes ("Use Placeholders", the default), delete the nodes ("Delete Nodes"), or don't load the project ("Cancel",
# without a second dialog: the user saw the list). The load with placeholders wrote to the error log, which is shown (#2210).
import os
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

DOT = "fr.inria.built-in.Dot"
MISSING = "fr.inria.built-in.NoSuchPlugin"
PLACEHOLDER = "fr.inria.built-in.Placeholder"
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText

tmpdir = tempfile.mkdtemp(prefix="natron-test-2134-")
try:
    missing = app.createNode(DOT)
    kept = app.createNode(DOT)
    check(missing is not None and kept is not None, "createNode(Dot) failed")
    check(missing.setScriptName("Missing") and kept.setScriptName("Kept"), "setScriptName failed")
    kept.connectInput(0, missing)
    project = os.path.join(tmpdir, "missing.ntp")
    check(app.saveProjectAs(project, TEXT), "saveProjectAs(%s) failed" % project)
    with open(project, "rb") as f:
        data = f.read()
    name = data.find(b"<Plugin_script_name>Missing</Plugin_script_name>")
    tag = b"<Plugin_id>" + DOT.encode() + b"</Plugin_id>"
    index = data.find(tag, name)
    check(name >= 0 and index >= 0, "no Missing node in the saved project")
    with open(project, "wb") as f:
        f.write(data[:index] + b"<Plugin_id>" + MISSING.encode() + b"</Plugin_id>" + data[index + len(tag):])

    for answers, expected in ((["yes"], PLACEHOLDER), (["no"], None), (["cancel"], "failed")):
        check(app.resetProject(), "resetProject() failed")
        wait_idle()
        NatronGuiTest.clearDialogLog()
        NatronGuiTest.setDialogAnswers(answers)
        loaded = app.loadProject(project)
        wait_idle()
        log = list(NatronGuiTest.getDialogLog())
        print("answers %r: loaded %r, dialogs %r" % (answers, loaded, log))
        check(len(log) == len(answers), "answers %r: dialogs %r" % (answers, log))
        # (the title of a QMessageBox is empty on macOS)
        text = log[0].get("text", "") if log else ""
        check("Missing: the plug-in %s" % MISSING in text and "placeholder" in text,
              "answers %r: first dialog %r" % (answers, log[:1]))
        if expected == "failed":
            check(loaded is None, "cancel: the project was loaded")
            continue
        check(loaded is not None, "answers %r: the project was not loaded" % answers)
        node = loaded.getNode("Missing")
        check((node.getPluginID() if node else None) == expected,
              "answers %r: Missing is %r" % (answers, node.getPluginID() if node else None))
        check(loaded.getNode("Kept") is not None, "answers %r: no Kept node" % answers)
        if expected == PLACEHOLDER:
            check(loaded.getNode("Kept").getInput(0) is not None, "the placeholder is not connected to Kept")
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
