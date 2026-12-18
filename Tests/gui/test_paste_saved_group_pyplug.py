# A copy of a PyPlug node that a project loaded from the Group that it saved, because the PyPlug is not installed, is
# that PyPlug too, with its saved version and the nodes inside it (#2950, NodeGraphPrivate::pasteNode()). The paste
# used to fail (a "Paste error" dialog: the plug-in is missing). The project is a Group
# whose saved plug-in ID, module and version are edited to those of a PyPlug that is not installed.
import os
import re
import shutil
import tempfile

import NatronEngine
from natrontest import *

TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText
GROUP = "fr.inria.built-in.Group"
PYPLUG_ID = "net.natron.test.PasteNotInstalled"
PYPLUG_MODULE = "NatronTestPasteNotInstalled.py"  # no such file
PYPLUG_VERSION = 7

tmpdir = tempfile.mkdtemp(prefix="natron-test-2950-")
try:
    group = app.createNode(GROUP)
    check(group is not None and group.setScriptName("Kept"), "createNode(%s) failed" % GROUP)
    inside = app.createNode("fr.inria.built-in.Dot", -1, group)
    check(inside is not None and inside.setScriptName("inside"), "cannot create a Dot in the Group")
    project = os.path.join(tmpdir, "pyplug.ntp")
    check(app.saveProjectAs(project, TEXT), "saveProjectAs(%s) failed" % project)
    with open(project, "rb") as f:
        contents = f.read()
    # the Group's own fields: the only Group of the project
    fields = re.compile(rb"<Plugin_id>" + re.escape(GROUP.encode()) + rb"</Plugin_id>(\s*)<PythonModule>[^<]*</PythonModule>(\s*)"
                        rb"<PythonModuleVersion>\d+</PythonModuleVersion>")
    contents, edited = fields.subn(b"<Plugin_id>" + PYPLUG_ID.encode() + rb"</Plugin_id>\1<PythonModule>" + PYPLUG_MODULE.encode() +
                                   rb"</PythonModule>\2<PythonModuleVersion>%d</PythonModuleVersion>" % PYPLUG_VERSION, contents)
    check(edited == 1, "the project has %d Groups to edit" % edited)
    # a PyPlug node also saves whether its graph can be edited, after its last field, ConvertedPyPlugIconFilePath,
    # which follows its children (its Input, Output and Dot, none of them a Group): the one after theirs
    tag = b"</ConvertedPyPlugIconFilePath>"
    start = contents.find(b"<Plugin_id>" + PYPLUG_ID.encode() + b"</Plugin_id>")
    children = re.compile(rb"<Children>(\d+)</Children>").search(contents, start)
    check(children is not None, "the Group has no Children")
    end = children.end()
    for _ in range(int(children.group(1)) + 1):
        end = contents.find(tag, end)
        check(end >= 0, "the Group has no ConvertedPyPlugIconFilePath")
        end += len(tag)
    contents = contents[:end] + b"\n<SubGraphEditable>1</SubGraphEditable>" + contents[end:]
    with open(project, "wb") as f:
        f.write(contents)
    check(app.resetProject(), "resetProject() failed")
    wait_idle()

    loaded = app.loadProject(project)
    wait_idle()
    check(loaded is not None, "the project was not loaded")
    # the untitled, empty project of app loads it, in the window of app
    check(loaded.getAppID() == app.getAppID(), "the project was loaded in another window")
    kept = app.getNode("Kept")
    check(kept is not None and kept.getPluginID() == PYPLUG_ID, "Kept is not the PyPlug %s" % PYPLUG_ID)

    app.clearSelection()
    app.selectNode(kept, True)
    app.copySelectedNodes()
    before = set(n.getScriptName() for n in app.getChildren())
    app.pasteNodes()
    wait_idle()
    new = [n for n in app.getChildren() if n.getScriptName() not in before]
    check(len(new) == 1, "the paste created %d nodes" % len(new))
    copy = new[0]
    check(copy.getPluginID() == PYPLUG_ID, "the copy is a node of %s, not of the PyPlug %s" % (copy.getPluginID(), PYPLUG_ID))
    check(copy.getNode("inside") is not None, "the copy doesn't have the copied nodes")

    # the copy is saved as that PyPlug, of its version, as the node it copies
    saved = os.path.join(tmpdir, "pasted.ntp")
    check(app.saveProjectAs(saved, TEXT), "saveProjectAs(%s) failed" % saved)
    with open(saved, "rb") as f:
        contents = f.read()
    ids = contents.count(b"<Plugin_id>" + PYPLUG_ID.encode() + b"</Plugin_id>")
    versions = contents.count(b"<PythonModuleVersion>%d</PythonModuleVersion>" % PYPLUG_VERSION)
    check(ids == 2 and versions == 2, "the saved project has %d nodes of the PyPlug and %d of its version, not 2" % (ids, versions))
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
