"""A project whose files are all in its folder saves no absolute path, and loads from another folder.

The project, saved in a temporary folder, has two Read nodes and a Write node, a Group with file and
output file parameters, a PyPlug with an icon and a copy of it converted to a Group, and project
paths of its own: [Shots] = [Project]/shots, [Inside] = a folder inside the project's, given as an
absolute path, and [Outside] = a folder outside it. A third Read and a Group file parameter have
absolute paths, of a file in the project's folder and of a file in the folder of the OCIO config
([OCIO]). It is saved as a .ntp file (text and binary) and as a Python script. No file has an
absolute path (not the temporary folder, not the home folder, not a path that starts with a system
folder or a drive), except [Outside], which the user chose outside the project, and the file in the
OCIO config's folder, which is not saved through [OCIO] (it follows the OCIO config of each
session): [Project] is left out (the load sets it), [Inside] is saved as [Project]/inside, the
absolute file path in the project's folder as [Project]/..., the PyPlug's script and the converted
Group's icon by their file names. Saved again through other ways of writing its folder (with "/./",
as a relative path and as a bare file name, with the auto-fix of relative paths off and on), the file
has the same [Project]/... values; an absolute value written with "/./" and a value through a project
path that ends with "/" are saved through their project paths. Copies saved in another folder (a .ntp
file and a Python script, App.saveProjectCopy()) go through the [Project] of that folder: loaded
from there, the Reads read the files of the project. Then the folder is moved, and each saved file,
loaded from the new folder, has the same paths, whose [Project] is the new folder, and the absolute
one through [Project]: the Reads read the files that were moved with the project, the Write renders
next to them, and the file saved again from there names the icon by its file name. The value through
the project path that ends with "/" and the project's load by a bare file name are checked last.

With NATRON_TEST_OCIO_BUILTIN=1 (and OCIO=ocio://default, a built-in OpenColorIO config, which has no
folder: Tests/CMakeLists.txt), the project also sets [OCIO] to a folder of its own inside the
project, and a file parameter uses [OCIO]/...: the [OCIO] path is saved, as [Project]/ocio, and
loaded back; the absolute file path in that folder is saved through [Project] ([Project]/ocio/...).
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
# the parameters set to an absolute path, by the folder of the project path that the file is in, and the file in it:
# saved and loaded through [Project] when the file is in its folder (#3097), and absolute otherwise: never through
# [OCIO], which follows the OCIO config of each session
ABSOLUTE = {("Abs", "filename"): ("Project", "abs.pfm"), ("Grp", "ocioAbs"): ("OCIO", "luts/abs.cube")}
SYSTEM_FOLDERS = ("tmp", "private", "var", "home", "Users", "opt", "usr", "root", "mnt", "Volumes", "work",
                  "Applications", "Library", "System")


def is_clean_folder(value, folder):
    """value (a [Project] folder) is folder, written without "." or "..", with or without a trailing "/"."""
    return os.path.realpath(value) == os.path.realpath(folder) and os.path.normpath(value) == value.rstrip("/")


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


def folder_of(app, name):
    """The folder of the project path name of app, with [Project] expanded."""
    value = project_paths(app)[name]
    natronheadless.check(bool(value), "[%s] has no folder" % name)
    return value.replace("[Project]", project_paths(app)["Project"].rstrip("/"))


def absolute_values(app):
    """The values of the ABSOLUTE parameters of app, by (node, parameter)."""
    return dict(((node, name), os.path.join(folder_of(app, var), path))
                for (node, name), (var, path) in ABSOLUTE.items())


def saved_absolute(absolute):
    """The values of the ABSOLUTE parameters (absolute: absolute_values()) as a save in the project's folder writes
    them: through [Project] if the file is in it, as they are otherwise."""
    if BUILTIN_OCIO:
        return dict((k, "[Project]/" + ("ocio/" if var == "OCIO" else "") + f) for k, (var, f) in ABSOLUTE.items())
    return dict((k, "[Project]/" + f if var == "Project" else absolute[k]) for k, (var, f) in ABSOLUTE.items())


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
    write_pfm(os.path.join(folder, "abs.pfm"))
    absolute = absolute_values(app)
    for node, reader in (("Read", True), ("Shot", True), ("Write", False), ("Abs", True)):
        path = PATHS.get((node, "filename"), absolute.get((node, "filename")))
        created = app.createReader(path) if reader else app.createWriter(path)
        natronheadless.check(created is not None, "no reader or writer for " + path)
        created.setScriptName(node)
        got = created.getParam("filename").getValue()
        natronheadless.check(got == path, "%s is %r" % (node, got))
    app.getNode("Write").connectInput(0, app.getNode("Read"))
    group = app.createNode(GROUP)
    group.setScriptName("Grp")
    for (node, name), value in sorted(list(PATHS.items()) + list(absolute.items())):
        if node == "Grp":
            param = group.createOutputFileParam(name, name) if name == "outFile" else group.createFileParam(name, name)
            param.setValue(value)
            natronheadless.check(param.getValue() == value, "Grp.%s is %r" % (name, param.getValue()))
    for name in ("Plug", "Converted"):
        plug = app.createNode(PYPLUG)
        natronheadless.check(plug is not None, "no %s: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG)
        plug.setScriptName(name)
    app.getNode("Converted").getParam("convertToGroup").trigger()
    natronheadless.check(app.getNode("Converted").getPluginID() == GROUP, "Converted is not converted to a Group")


def archive_strings(data):
    """The strings of data, a binary project file (Engine/PortableBinaryArchive.cpp), one per line.

    A string is its length, as every integer of the archive (a byte with the size of the length, then its bytes,
    little-endian), then its UTF-8 bytes. The other bytes are not text: the knobs' ages, for instance, start at random
    64-bit numbers (Node::load()), whose bytes are sometimes those of a drive ("X:/"). Every string is found, and only
    the bytes that are framed as a UTF-8 string without NUL are taken as one.
    """
    strings = []
    for i in range(len(data) - 1):
        size = data[i]
        if not 1 <= size <= 3:
            continue
        length = int.from_bytes(data[i + 1:i + 1 + size], "little")
        start = i + 1 + size
        if length == 0 or start + length > len(data):
            continue
        chunk = data[start:start + length]
        if b"\0" in chunk:
            continue
        try:
            strings.append(chunk.decode("utf-8"))
        except UnicodeDecodeError:
            continue
    return "\n".join(strings)


def check_saved(path, folders, outside, kept):
    """The saved file path has no absolute path, except the [Outside] folder and the paths kept; returns its text
    (of a binary file: its strings)."""
    with open(path, "rb") as f:
        data = f.read()
    if data.startswith(b"\x01\x16serialization::archive"):
        text = archive_strings(data)
    else:
        text = data.decode("utf-8", errors="replace")
    natronheadless.check(outside in text, "%s doesn't have the [Outside] folder %s" % (path, outside))
    for value in kept:
        natronheadless.check(value in text, "%s doesn't have %s" % (path, value))
        text = text.replace(value, "<a file outside the project>")
    places = absolute_paths(text.replace(outside, "<the outside folder>"), folders)
    for place in places:
        # ascii(): the report must not fail on a console that can't print what it found (cp1252 on Windows)
        print("absolute path in %s: ...%s..." % (os.path.basename(path), ascii(place)))
    natronheadless.check(not places, "%d absolute paths in %s" % (len(places), path))
    return text


def check_saved_pyplugs(path, text):
    """The .ntp text names the PyPlug's script and the converted Group's icon by their file names."""
    modules = saved_values(text, "PythonModule")
    natronheadless.check(modules == ["NatronTestIcon.py"], "%s: PythonModule is %r" % (path, modules))
    icons = saved_values(text, "ConvertedPyPlugIconFilePath")
    natronheadless.check(icons == ["NatronTestIcon.png"], "%s: the converted icon is %r" % (path, icons))


def check_copy(app, path, files, paths):
    """Loads path, a copy of the project saved in another folder, whose Reads have the values files (by node) and
    read the files of the project, and whose project paths include paths (by name)."""
    loaded = app.loadProject(path)
    natronheadless.check(loaded is not None, "could not load " + path)
    for name, value in sorted(paths.items()):
        got = project_paths(loaded).get(name)
        natronheadless.check(got == value, "%s: [%s] is %r, not %r" % (path, name, got, value))
    for node, file in sorted(files.items()):
        got = loaded.getNode(node).getParam("filename").getValue()
        natronheadless.check(got == file, "%s: %s.filename is %r, not %r" % (path, node, got, file))
        rod = loaded.getNode(node).getRegionOfDefinition(1, 0)
        natronheadless.check((rod.x2 - rod.x1, rod.y2 - rod.y1) == (2, 2),
                             "%s: %s did not read %s" % (path, node, file))


def check_loaded(app, path, folder, outside, absolute):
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
    for (node, name), value in sorted(list(PATHS.items()) + list(saved_absolute(absolute).items())):
        got = loaded.getNode(node).getParam(name).getValue()
        natronheadless.check(got == value, "%s: %s.%s is %r, not %r" % (path, node, name, got, value))
    for node in ("Read", "Shot", "Abs"):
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
        binary = os.path.join(first, "project-binary.ntp")
        natronheadless.check(app.saveProjectCopy(binary, FORMATS.eProjectFileFormatBinary), "the binary save failed")
        natronheadless.check(app.saveProjectAs(text, FORMATS.eProjectFileFormatText), "the .ntp save failed")
        natronheadless.check(app.saveProjectCopy(python, FORMATS.eProjectFileFormatPython), "the Python save failed")
        # the OCIO config's folder too, which is not where the project is loaded
        folders = {tmp, os.path.realpath(tmp), os.path.expanduser("~"), folder_of(app, "OCIO")}
        absolute = absolute_values(app)
        # the absolute values that are saved as they are: in no folder of a project path but [OCIO]
        kept = sorted(v for k, v in absolute.items() if saved_absolute(absolute)[k] == v)
        check_saved_pyplugs(text, check_saved(text, folders, outside, kept))
        check_saved(binary, folders, outside, kept)
        check_saved(python, folders, outside, kept)
        # the parameters keep their absolute values
        for (node, name), value in sorted(absolute.items()):
            got = app.getNode(node).getParam(name).getValue()
            natronheadless.check(got == value, "%s.%s is %r after the saves, not %r" % (node, name, got, value))

        # saved again through other ways of writing the project's folder: the same [Project]/... values
        cwd = os.getcwd()
        try:
            os.chdir(tmp)
            for name, path in (("project-dot.ntp", os.path.join(first, ".", "project-dot.ntp")),
                               ("rel.ntp", os.path.join("first", "rel.ntp"))):
                natronheadless.check(app.saveProjectAs(path, FORMATS.eProjectFileFormatText),
                                     "the save as %s failed" % path)
                saved = check_saved(os.path.join(first, name), folders, outside, kept)
                for value in ("[Project]/in.pfm", "[Project]/abs.pfm"):
                    natronheadless.check("<Value>%s</Value>" % value in saved, "%s doesn't have %s" % (name, value))
        finally:
            os.chdir(cwd)
        natronheadless.check(app.saveProjectAs(text, FORMATS.eProjectFileFormatText), "the .ntp save failed")
        # [Project] of the save through "first/rel.ntp" is the absolute folder, whatever the working directory is now
        got = app.getNode("Read").getParam("filename").getValue()
        natronheadless.check(got == "[Project]/in.pfm", "Read.filename is %r after the saves" % got)

        # an absolute value written another way than the folder ("first/./"), matched clean, kept as typed
        dotted = app.getNode("Grp").createFileParam("dotted", "dotted")
        typed = os.path.join(first, ".", "abs.pfm")
        dotted.setValue(typed)
        natronheadless.check(app.saveProjectAs(text, FORMATS.eProjectFileFormatText), "the .ntp save failed")
        saved = check_saved(text, folders, outside, kept)
        found = re.search(r"<Name>dotted</Name>.*?<Value>([^<]*)</Value>", saved, re.S)
        natronheadless.check(found and found.group(1) == "[Project]/abs.pfm",
                             "Grp.dotted is saved as %r" % (found and found.group(1)))
        natronheadless.check(dotted.getValue() == typed, "Grp.dotted is %r after the save" % dotted.getValue())
        # a trailing backslash: a separator on Windows, where the folder is saved with a "/"; elsewhere a character of
        # file names, after which no "/" is added
        back = app.getNode("Grp").createFileParam("back", "back")
        back.setValue(os.path.join(first, "back\\"))
        natronheadless.check(app.saveProjectAs(text, FORMATS.eProjectFileFormatText), "the .ntp save failed")
        with open(text) as f:
            found = re.search(r"<Name>back</Name>.*?<Value>([^<]*)</Value>", f.read(), re.S)
        expected = "[Project]/back/" if os.name == "nt" else "[Project]/back\\"
        natronheadless.check(found and found.group(1) == expected,
                             "Grp.back is saved as %r, not %r" % (found and found.group(1), expected))

        # a bare file name, saved from the project's folder, with the auto-fix of relative paths off and on: [Project]
        # is that folder, and the values through it are kept
        fix = natronheadless.natron.getSettings().getParam("autoFixRelativePaths")
        was = fix.getValue()
        try:
            os.chdir(first)
            for on in (False, True):
                fix.setValue(on)
                natronheadless.check(app.saveProjectAs("bare.ntp", FORMATS.eProjectFileFormatText),
                                     "the save as bare.ntp failed")
                saved = check_saved(os.path.join(first, "bare.ntp"), folders, outside, kept)
                natronheadless.check("<Value>[Project]/in.pfm</Value>" in saved,
                                     "auto-fix %s: bare.ntp doesn't have [Project]/in.pfm" % on)
                got = app.getNode("Read").getParam("filename").getValue()
                natronheadless.check(got == "[Project]/in.pfm",
                                     "auto-fix %s: Read.filename is %r after the save as bare.ntp" % (on, got))
                project = project_paths(app)["Project"]
                natronheadless.check(is_clean_folder(project, first),
                                     "auto-fix %s: [Project] is %r after the save as bare.ntp" % (on, project))
        finally:
            fix.setValue(was)
            os.chdir(cwd)
        natronheadless.check(app.saveProjectAs(text, FORMATS.eProjectFileFormatText), "the .ntp save failed")

        # copies in another folder: the files of the project by their paths, which the [Project] of the copies doesn't
        # have (the values typed through [Project] included); [Shots] = [Project]/shots is saved as the folder it
        # names, so that [Shots]/shot.pfm still names its file
        copies = os.path.join(tmp, "copies")
        os.mkdir(copies)
        files = {"Read": os.path.join(first, "in.pfm"), "Shot": "[Shots]/shot.pfm",
                 "Abs": absolute[("Abs", "filename")]}
        for name, fmt in (("copy.ntp", FORMATS.eProjectFileFormatText), ("copy.py", FORMATS.eProjectFileFormatPython)):
            natronheadless.check(app.saveProjectCopy(os.path.join(copies, name), fmt), "the copy %s failed" % name)
        for name in ("copy.ntp", "copy.py"):
            check_copy(app, os.path.join(copies, name), files, {"Shots": os.path.join(first, "shots")})

        os.rename(first, moved)
        for name in ("project.ntp", "project-binary.ntp", "project.py"):
            loaded = check_loaded(app, os.path.join(moved, name), moved, outside, absolute)
            # saved again from the new folder: the icon of the converted Group was found again from its file name
            again = os.path.join(moved, "again.ntp")
            natronheadless.check(loaded.saveProjectCopy(again, FORMATS.eProjectFileFormatText),
                                 "the save of %s from the new folder failed" % name)
            check_saved_pyplugs(again, check_saved(again, folders, outside, kept))
        # a project path whose folder ends with "/", and a value through it without a separator, as the file dialog
        # writes them: saved as [Project]/slashed/ and [Slashed]s.pfm, and loaded back so after a move
        param = app.getProjectParam("projectPaths")
        param.setTable([list(row) for row in param.getTable()] + [["Slashed", os.path.join(moved, "slashed") + "/"]])
        app.getNode("Grp").createFileParam("slashed", "slashed").setValue("[Slashed]s.pfm")
        slashed = os.path.join(moved, "slashed.ntp")
        natronheadless.check(app.saveProjectAs(slashed, FORMATS.eProjectFileFormatText),
                             "the save as slashed.ntp failed")
        with open(slashed) as f:
            saved = f.read()
        found = re.search(r"\[Project\]/slashed(/?)", saved)
        natronheadless.check(found and found.group(1) == "/",
                             "slashed.ntp has [Slashed] as %r" % (found and found.group(0)))
        found = re.search(r"<Name>slashed</Name>.*?<Value>([^<]*)</Value>", saved, re.S)
        natronheadless.check(found and found.group(1) == "[Slashed]s.pfm",
                             "Grp.slashed is saved as %r" % (found and found.group(1)))
        elsewhere = os.path.join(tmp, "slashed-moved")
        shutil.copytree(moved, elsewhere, symlinks=True)
        loaded = app.loadProject(os.path.join(elsewhere, "slashed.ntp"))
        natronheadless.check(loaded is not None, "could not load the moved slashed.ntp")
        got = project_paths(loaded).get("Slashed")
        natronheadless.check(got == "[Project]/slashed/", "the moved slashed.ntp: [Slashed] is %r" % got)
        got = loaded.getNode("Grp").getParam("slashed").getValue()
        natronheadless.check(got == "[Slashed]s.pfm", "the moved slashed.ntp: Grp.slashed is %r" % got)
        # a copy saved in another folder: [Slashed] by its folder, with its "/", and the value still through it
        copy = os.path.join(tmp, "slashed-copy", "copy.ntp")
        os.mkdir(os.path.dirname(copy))
        natronheadless.check(loaded.saveProjectCopy(copy, FORMATS.eProjectFileFormatText),
                             "the copy of slashed.ntp failed")
        with open(copy) as f:
            saved = f.read()
        folder = os.path.join(elsewhere, "slashed")
        found = re.search(re.escape(folder) + "(/?)", saved)
        natronheadless.check(found and found.group(1) == "/",
                             "the copy has [Slashed] as %r" % (found and found.group(0)))
        found = re.search(r"<Name>slashed</Name>.*?<Value>([^<]*)</Value>", saved, re.S)
        natronheadless.check(found and found.group(1) == "[Slashed]s.pfm",
                             "the copy has Grp.slashed as %r" % (found and found.group(1)))
        loaded = app.loadProject(copy)
        natronheadless.check(loaded is not None, "could not load the copy of slashed.ntp")
        got = project_paths(loaded).get("Slashed")
        natronheadless.check(got == folder + "/", "the copy of slashed.ntp: [Slashed] is %r" % got)
        got = loaded.getNode("Grp").getParam("slashed").getValue()
        natronheadless.check(got == "[Slashed]s.pfm", "the copy of slashed.ntp: Grp.slashed is %r" % got)

        # loaded by a bare file name: [Project] is the working directory, clean ("/moved", not "/moved/.")
        try:
            os.chdir(moved)
            loaded = app.loadProject("project.ntp")
            natronheadless.check(loaded is not None, "could not load project.ntp from its folder")
            project = project_paths(loaded)["Project"]
            natronheadless.check(is_clean_folder(project, moved),
                                 "[Project] is %r after the load of project.ntp" % project)
        finally:
            os.chdir(cwd)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("a project whose files are in its folder saves no absolute path and loads from another folder")


natronheadless.run(main)
