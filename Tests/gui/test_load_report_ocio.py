# The report of a project load lists the nodes whose OpenColorIO color space is not in their configuration, or that
# have no configuration (#3164, missingOcioNamesReport() in Engine/ProjectLoadReport.cpp), at every load, in the
# dialog of test_newer_majors_report.py: e.g. a project made with the blender configuration of Natron 2.5, loaded with
# another one. Each line names the node as Find in the Node Graph finds it, the parameter and the missing name; this
# test finds each node with Find (Ctrl+F). A node whose color space is in the configuration is not listed, also with a
# built-in configuration (ocio://default, OpenColorIO 2.2 or later), and a Read
# or Write node is listed once, with its decoder or encoder (not also the nodes inside the Write node). Before #3164,
# nothing listed these nodes: the user found them by opening each OpenColorIO node.
# A configuration file that is missing, or that OpenColorIO can't parse, is listed as no configuration. The same project
# saved as Python, whose script sets the values, gives the same report for the nodes that have the default
# configuration file. The nodes whose script sets another one keep the configuration that they were created with (their
# menus have its names), so the report can't be checked on them: the known limit that the user guide's color
# management page states.
import os
import re
import shutil
import struct
import tempfile
import zlib

import NatronEngine
import NatronGuiTest
from natrontest import *

OCIO_COLORSPACE = "fr.inria.openfx.OCIOColorSpace"  # openfx-io
READ_PNG = "fr.inria.openfx.ReadPNG"
WRITE_PNG = "fr.inria.openfx.WritePNG"
FORMATS = NatronEngine.Natron.ProjectFileFormatEnum


def write_png(path):
    """A 2x2 RGB PNG file."""
    rows = b"".join(b"\x00" + b"\x80\x40\x20" * 2 for _ in range(2))

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def rename_saved(text, python, param, value, new_value):
    """The saved project text where param, saved with value, names new_value instead, and the number of changes."""
    if python:
        pattern = r'(getParam\("%s"\)\n(?:[^\n]*\n){0,3}?\s*param\.setValue\(")%s("\))' % (param, re.escape(value))
    else:
        pattern = r"(<Name>%s</Name>(?:(?!<Name>).)*?<Value>)%s(</Value>)" % (param, re.escape(value))
    return re.subn(pattern, r"\g<1>%s\g<2>" % new_value, text, flags=re.DOTALL)


def lines_of(lines, name):
    """The lines of the report on the node named name."""
    return [l for l in lines if l.startswith(name + " (") or l.startswith(name + " in ")]


require_plugin(OCIO_COLORSPACE)
require_plugin(READ_PNG)
require_plugin(WRITE_PNG)
require_ocio()
tmpdir = tempfile.mkdtemp(prefix="natron-test-3164-")
try:
    good = app.createNode(OCIO_COLORSPACE)
    check(good is not None and good.setScriptName("Good"), "createNode(%s) failed" % OCIO_COLORSPACE)
    good.setLabel("Good")
    missing = app.createNode(OCIO_COLORSPACE)
    check(missing is not None and missing.setScriptName("Missing"), "createNode(%s) failed" % OCIO_COLORSPACE)
    missing.setLabel("Missing")
    # another color space of the configuration than the default (the second one of the menu), which the saved project
    # then names otherwise: a script or the user can't set a missing one after the load (the plug-in replaces it with
    # the default)
    space = missing.getParam("ocioInputSpace")
    default_space = space.getValue()
    missing.getParam("ocioInputSpaceIndex").setValue(1)
    saved_space = space.getValue()
    check(saved_space and saved_space != default_space,
          "the second color space of the menu of Missing is %r, the default %r" % (saved_space, default_space))
    # a Read and a Write node, whose decoder and encoder have the parameters (the Write node also has them inside)
    image = os.path.join(tmpdir, "in.png")
    write_png(image)
    reader = app.createNode("fr.inria.built-in.Read")
    check(reader is not None and reader.setScriptName("Reader"), "cannot create a Read node")
    reader.setLabel("Reader")
    reader.getParam("filename").setValue(image)
    writer = app.createNode("fr.inria.built-in.Write")
    check(writer is not None and writer.setScriptName("Writer"), "cannot create a Write node")
    writer.setLabel("Writer")
    writer.getParam("filename").setValue(os.path.join(tmpdir, "out.png"))
    # (the encoder sets its output color space, that of the file, from the name of the file at the load)
    writer.getParam("ocioInputSpaceIndex").setValue(2)
    wait_idle()
    reader_space = reader.getParam("ocioInputSpace").getValue()
    writer_space = writer.getParam("ocioInputSpace").getValue()
    # a node with a built-in configuration, which is not a file, and one of its color spaces
    builtin = app.createNode(OCIO_COLORSPACE)
    check(builtin is not None and builtin.setScriptName("Builtin"), "createNode(%s) failed" % OCIO_COLORSPACE)
    builtin.setLabel("Builtin")
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["ok"])  # the error of an OpenColorIO older than 2.2
    builtin.getParam("ocioConfigFile").setValue("ocio://default")
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    has_builtin = builtin.getParam("ocioInputSpaceIndex").getIsVisible() and not NatronGuiTest.getDialogLog()
    if has_builtin:
        builtin.getParam("ocioInputSpaceIndex").setValue(1)
    else:
        print("the plug-in has no built-in OpenColorIO configuration (OpenColorIO older than 2.2): no Builtin case")
        builtin.destroy()
    group = app.createNode("fr.inria.built-in.Group")
    check(group is not None, "cannot create a Group")
    group_name = group.getScriptName()
    no_config = app.createNode(OCIO_COLORSPACE, -1, group)
    check(no_config is not None and no_config.setScriptName("NoConfig"),
          "createNode(%s) in %s failed" % (OCIO_COLORSPACE, group_name))
    no_config.setLabel("NoConfig")
    no_config_file = os.path.join(tmpdir, "missing", "config.ocio")
    # the plug-in says that it can't load the file
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["ok"])
    no_config.getParam("ocioConfigFile").setValue(no_config_file)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    log = list(NatronGuiTest.getDialogLog())
    check(len(log) == 1 and "Cannot load OCIO config file" in log[0]["text"], "the dialogs of NoConfig: %r" % log)
    # a configuration file that exists, which OpenColorIO can't parse
    bad_config = app.createNode(OCIO_COLORSPACE)
    check(bad_config is not None and bad_config.setScriptName("BadConfig"), "createNode(%s) failed" % OCIO_COLORSPACE)
    bad_config.setLabel("BadConfig")
    bad_config_file = os.path.join(tmpdir, "bad.ocio")
    with open(bad_config_file, "w") as f:
        f.write("not an OpenColorIO configuration: [\n")
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["ok"])
    bad_config.getParam("ocioConfigFile").setValue(bad_config_file)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    log = list(NatronGuiTest.getDialogLog())
    check(len(log) == 1 and "Cannot load OCIO config file" in log[0]["text"], "the dialogs of BadConfig: %r" % log)
    # as if the project was made with another configuration
    renames = [("ocioInputSpace", saved_space, "NoSuchColorspace"),
               ("ocioInputSpace", reader_space, "NoSuchFileSpace"),
               ("ocioInputSpace", writer_space, "NoSuchWriterSpace")]
    projects = []
    for name, file_format in (("ocio.ntp", FORMATS.eProjectFileFormatText),
                              ("ocio.py", FORMATS.eProjectFileFormatPython)):
        project = os.path.join(tmpdir, name)
        check(app.saveProjectAs(project, file_format), "saveProjectAs(%s) failed" % project)
        with open(project) as f:
            text = f.read()
        for param, value, new_value in renames:
            text, count = rename_saved(text, name.endswith(".py"), param, value, new_value)
            check(count == 1, "%s saves %s %s %d times" % (name, param, value, count))
        with open(project, "w") as f:
            f.write(text)
        projects.append(project)
    check(app.resetProject(), "resetProject() failed")
    wait_idle()

    expected = {"Missing": ("Input Colorspace (ocioInputSpace)", "NoSuchColorspace"),
                "Reader": ("File Colorspace (ocioInputSpace)", "NoSuchFileSpace"),
                "Writer": ("Input Colorspace (ocioInputSpace)", "NoSuchWriterSpace")}
    for project in projects:
        for what in ("first load of %s" % os.path.basename(project), "second load of %s" % os.path.basename(project)):
            loaded, reports = load_reports(app, project, what)
            check(len(reports) == 1, "one report expected at the %s, got %r" % (what, reports))
            lines = reports[0].split("\n")
            for node, (param, value) in sorted(expected.items()):
                found = lines_of(lines, node)
                check(len(found) == 1 and found[0].endswith(
                    " %s is \"%s\", which is not in the OpenColorIO configuration %s."
                    % (param, value, os.environ["OCIO"])),
                      "the report doesn't list %s once with its missing color space (%s): %r"
                      % (node, what, reports[0]))
            group = loaded.getNode(group_name)
            check(group is not None, "no %s node" % group_name)
            for name, prefix, config_file in (("NoConfig", "NoConfig in %s (" % group.getLabel(), no_config_file),
                                              ("BadConfig", "BadConfig (", bad_config_file)):
                no_config_lines = lines_of(lines, name)
                if project.endswith(".py"):
                    # the known limit (see above): the node keeps the configuration that it was created with
                    check(not no_config_lines, "the report lists %s of the Python project (%s): update the comment of "
                          "ProjectLoadReport.cpp and the docs: %r" % (name, what, reports[0]))
                    continue
                # one line, with each color space of the node
                check(len(no_config_lines) == 1 and no_config_lines[0].startswith(prefix) and
                      "no OpenColorIO configuration (\"%s\" doesn't load); Input Colorspace (ocioInputSpace)"
                      % config_file in no_config_lines[0] and
                      "Output Colorspace (ocioOutputSpace)" in no_config_lines[0],
                      "the report doesn't list %s once without a configuration (%s): %r" % (name, what, reports[0]))
            check(not lines_of(lines, "Good"), "the report lists Good (%s): %r" % (what, reports[0]))
            if has_builtin and not project.endswith(".py"):  # (the known limit, see above)
                check(not lines_of(lines, "Builtin"), "the report lists Builtin (%s): %r" % (what, reports[0]))
            check_load_report_dialog(reports[0], what)
            for node in sorted(expected):
                check(find_in_graph(None, node) == [node], "Find doesn't select %s" % node)
            check(find_in_graph(group, "NoConfig") == ["NoConfig"],
                  "Find in %s doesn't select NoConfig" % group_name)
            check(loaded.resetProject(), "resetProject() failed (%s)" % what)
            wait_idle()
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
