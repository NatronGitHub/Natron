"""A project whose files are all in its folder saves no absolute path, and loads from another folder.

The project, saved in a temporary folder, has two Read nodes and a Write node, a Group with file and
output file parameters, a PyPlug with an icon and a copy of it converted to a Group, and project
paths of its own: [Shots] = [Project]/shots, [Inside] = a folder inside the project's, given as an
absolute path, and [Outside] = a folder outside it. It is saved as a .ntp file and as a Python
script. Neither file has an absolute path (not the temporary folder, not the home folder, not a path
that starts with a system folder or a drive), except [Outside], which the user chose outside the
project: [Project] is left out (the load sets it), [Inside] is saved as [Project]/inside, the PyPlug's
script and the converted Group's icon by their file names. Then the folder is moved, and each saved
file, loaded from the new folder, has the same paths, whose [Project] is the new folder: the Reads
read the files that were moved with the project, the Write renders next to them, and the file saved
again from there names the icon by its file name.

With NATRON_TEST_OCIO_BUILTIN=1 (and OCIO=ocio://default, a built-in OpenColorIO config, which has no
folder: Tests/CMakeLists.txt), the project also sets [OCIO] to a folder of its own inside the
project, and a file parameter uses [OCIO]/...: the [OCIO] path is saved, as [Project]/ocio, and
loaded back.
Needs openfx-io (ReadPFM, WriteOIIO) and Tests/data/pyplugs in NATRON_PLUGIN_PATH (Tests/CMakeLists.txt).
"""
import os
import re
import shutil
import struct
import tempfile

import NatronEngine

import natronheadless

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum
READ_PFM = "fr.inria.openfx.ReadPFM"
PYPLUG = "fr.natron.test.Icon"
GROUP = "fr.inria.built-in.Group"
BUILTIN_OCIO = os.environ.get("NATRON_TEST_OCIO_BUILTIN") == "1"
# the paths of the project, as set and as saved
PATHS = {("Read", "filename"): "[Project]/in.pfm", ("Shot", "filename"): "[Shots]/shot.pfm",
         ("Write", "filename"): "[Project]/out.####.exr", ("Grp", "file"): "[Project]/lut.cube",
         ("Grp", "outFile"): "[Project]/out.txt", ("Grp", "inside"): "[Inside]/x.txt",
         ("Grp", "outside"): "[Outside]/y.txt"}
if BUILTIN_OCIO:
    PATHS[("Grp", "ocioFile")] = "[OCIO]/luts/x.cube"
SYSTEM_FOLDERS = ("tmp", "private", "var", "home", "Users", "opt", "usr", "root", "mnt", "Volumes", "work",
                  "Applications", "Library", "System")


def write_pfm(path):
    """A 2x2 color PFM file (bottom-up, little-endian) with every pixel (0.25, 0.5, 0.75)."""
    with open(path, "wb") as f:
        f.write(b"PF\n2 2\n-1.0\n")
        f.write(struct.pack("<12f", *([0.25, 0.5, 0.75] * 4)))


def absolute_paths(text, folders):
    """The places of text that name folders, the home folder, a system folder or a drive, with their context."""
    patterns = [re.escape(f) for f in folders]
    patterns.append(r"(?<![\w\]\[.])/(?:%s)(?=/)" % "|".join(SYSTEM_FOLDERS))
    patterns.append(r"(?<![\w])[A-Za-z]:[/\\]")
    found = []
    for m in re.finditer("|".join("(?:%s)" % p for p in patterns), text):
        found.append(text[max(0, m.start() - 80):m.end() + 80].replace("\n", " "))
    return found


def project_paths(app):
    """The project paths of app (the projectPaths table), by name."""
    return dict((row[0], row[1]) for row in app.getProjectParam("projectPaths").getTable())


def saved_values(text, tag):
    """The values of the XML elements tag of text that are not empty."""
    return [v for v in re.findall(r"<%s>([^<]*)</%s>" % (tag, tag), text) if v]


def make_project(app, folder, outside):
    """The project in folder: saved first, so that [Project] is folder."""
    natronheadless.check(app.saveProjectAs(os.path.join(folder, "start.ntp"), FORMATS.eProjectFileFormatText),
                         "the first save failed")
    os.mkdir(os.path.join(folder, "shots"))
    write_pfm(os.path.join(folder, "in.pfm"))
    write_pfm(os.path.join(folder, "shots", "shot.pfm"))
    rows = {"Shots": "[Project]/shots", "Inside": os.path.join(folder, "inside"), "Outside": outside}
    if BUILTIN_OCIO:
        rows["OCIO"] = os.path.join(folder, "ocio")
    param = app.getProjectParam("projectPaths")
    table = [list(row) for row in param.getTable() if row[0] not in rows]
    param.setTable(table + [[name, value] for name, value in sorted(rows.items())])
    for name, value in rows.items():
        natronheadless.check(project_paths(app).get(name) == value, "[%s] was not set" % name)
    for node, reader in (("Read", True), ("Shot", True), ("Write", False)):
        path = PATHS[(node, "filename")]
        created = app.createReader(path) if reader else app.createWriter(path)
        natronheadless.check(created is not None, "no reader or writer for " + path)
        created.setScriptName(node)
    app.getNode("Write").connectInput(0, app.getNode("Read"))
    group = app.createNode(GROUP)
    group.setScriptName("Grp")
    for (node, name), value in sorted(PATHS.items()):
        if node == "Grp":
            param = group.createOutputFileParam(name, name) if name == "outFile" else group.createFileParam(name, name)
            param.setValue(value)
    for name in ("Plug", "Converted"):
        plug = app.createNode(PYPLUG)
        natronheadless.check(plug is not None, "no %s: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG)
        plug.setScriptName(name)
    app.getNode("Converted").getParam("convertToGroup").trigger()
    natronheadless.check(app.getNode("Converted").getPluginID() == GROUP, "Converted is not converted to a Group")


def check_saved(path, folders, outside):
    """The saved file path has no absolute path, except the [Outside] folder; returns its text."""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    natronheadless.check(outside in text, "%s doesn't have the [Outside] folder %s" % (path, outside))
    places = absolute_paths(text.replace(outside, "<the outside folder>"), folders)
    for place in places:
        print("absolute path in %s: ...%s..." % (os.path.basename(path), place))
    natronheadless.check(not places, "%d absolute paths in %s" % (len(places), path))
    return text


def check_saved_pyplugs(path, text):
    """The .ntp text names the PyPlug's script and the converted Group's icon by their file names."""
    modules = saved_values(text, "PythonModule")
    natronheadless.check(modules == ["NatronTestIcon.py"], "%s: PythonModule is %r" % (path, modules))
    icons = saved_values(text, "ConvertedPyPlugIconFilePath")
    natronheadless.check(icons == ["NatronTestIcon.png"], "%s: the converted icon is %r" % (path, icons))


def check_loaded(app, path, folder, outside):
    """Loads path, a project saved in another folder and moved to folder, and checks its paths and a render."""
    loaded = app.loadProject(path)
    natronheadless.check(loaded is not None, "could not load " + path)
    paths = project_paths(loaded)
    got = os.path.normpath(paths.get("Project", ""))
    natronheadless.check(os.path.realpath(got) == os.path.realpath(folder), "%s: [Project] is %r" % (path, got))
    natronheadless.check("OCIO" in paths, "%s: no [OCIO] project path in %r" % (path, paths))
    expected = {"Shots": "[Project]/shots", "Inside": "[Project]/inside", "Outside": outside}
    if BUILTIN_OCIO:
        expected["OCIO"] = "[Project]/ocio"
    for name, value in sorted(expected.items()):
        natronheadless.check(paths.get(name) == value, "%s: [%s] is %r, not %r" % (path, name, paths.get(name), value))
    for (node, name), value in sorted(PATHS.items()):
        got = loaded.getNode(node).getParam(name).getValue()
        natronheadless.check(got == value, "%s: %s.%s is %r, not %r" % (path, node, name, got, value))
    for node in ("Read", "Shot"):
        rod = loaded.getNode(node).getRegionOfDefinition(1, 0)
        natronheadless.check((rod.x2 - rod.x1, rod.y2 - rod.y1) == (2, 2), "%s: %s did not read its moved file"
                             % (path, node))
    for node, plugin in (("Plug", PYPLUG), ("Converted", GROUP)):
        got = loaded.getNode(node).getPluginID()
        natronheadless.check(got == plugin, "%s: %s is %s, not %s" % (path, node, got, plugin))
    out = os.path.join(folder, "out.0001.exr")
    if os.path.exists(out):
        os.remove(out)
    loaded.render(loaded.getNode("Write"), 1, 1)
    natronheadless.check_rendered(out)
    return loaded


def main(app):
    """Saves the project in both formats, checks the files, moves them, loads them and saves them again."""
    natronheadless.require_plugins(READ_PFM, "fr.inria.openfx.WriteOIIO", PYPLUG)
    if BUILTIN_OCIO and project_paths(app).get("OCIO"):
        raise natronheadless.Skipped("the OCIO config has a folder (OCIO=%r): [OCIO] is %r"
                                     % (os.environ.get("OCIO"), project_paths(app).get("OCIO")))
    tmp = tempfile.mkdtemp(prefix="natron-test-project-relative-paths-")
    try:
        first, moved, outside = (os.path.join(tmp, name) for name in ("first", "moved", "outside"))
        os.mkdir(first)
        os.mkdir(outside)
        make_project(app, first, outside)
        text, python = os.path.join(first, "project.ntp"), os.path.join(first, "project.py")
        natronheadless.check(app.saveProjectAs(text, FORMATS.eProjectFileFormatText), "the .ntp save failed")
        natronheadless.check(app.saveProjectCopy(python, FORMATS.eProjectFileFormatPython), "the Python save failed")
        folders = {tmp, os.path.realpath(tmp), os.path.expanduser("~")}
        check_saved_pyplugs(text, check_saved(text, folders, outside))
        check_saved(python, folders, outside)

        os.rename(first, moved)
        for name in ("project.ntp", "project.py"):
            loaded = check_loaded(app, os.path.join(moved, name), moved, outside)
            # saved again from the new folder: the icon of the converted Group was found again from its file name
            again = os.path.join(moved, "again.ntp")
            natronheadless.check(loaded.saveProjectCopy(again, FORMATS.eProjectFileFormatText),
                                 "the save of %s from the new folder failed" % name)
            check_saved_pyplugs(again, check_saved(again, folders, outside))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("a project whose files are in its folder saves no absolute path and loads from another folder")


natronheadless.run(main)
