# The report of a project load lists the nodes whose OpenColorIO color space is not in their configuration, or that
# have no configuration (#3164, missingOcioNamesReport() in Engine/ProjectLoadReport.cpp), at every load, in the
# dialog of test_newer_majors_report.py: e.g. a project made with the blender configuration of Natron 2.5, loaded with
# another one. Each line names the node as Find in the Node Graph finds it, the parameter and the missing name; this
# test finds each node with Find (Ctrl+F). A node whose color space is in the configuration is not listed, also with a
# built-in configuration (ocio://default, OpenColorIO 2.2 or later), and a Read
# or Write node is listed once, with its decoder or encoder (not also the nodes inside the Write node). Before #3164,
# nothing listed these nodes: the user found them by opening each OpenColorIO node.
# A configuration file that is missing, or that OpenColorIO can't parse, is listed as no configuration, also for an
# OCIODisplay node, which then shows its display and view as text (DisplayNoConfig), and for a node whose name was
# missing when the project was saved, whose configuration file then no longer loads (Moved). The same project saved as
# Python, whose script sets the values, gives the same report, and its nodes load the configuration file that the
# script set (the menu of Builtin has the names of ocio://default) and keep the names that the configuration doesn't
# have, a display too (Display; with openfx-io 76f88cd9 or later, where OCIODisplay follows a change of its
# configuration file). Before the fix of AppInstance::runPythonProjectScript(), found while fixing #3164, they kept the
# configuration that they were created with, the default one, which they rendered with.
import os
import re
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

OCIO_COLORSPACE = "fr.inria.openfx.OCIOColorSpace"  # openfx-io
OCIO_DISPLAY = "fr.inria.openfx.OCIODisplay"
OCIO_PYPLUG = "fr.natron.test.OcioConfig"  # Tests/data/pyplugs/NatronTestOcioConfig.py
PYPLUG_MISSING_CONFIG = os.path.join(os.sep, "natron-test-3164-no-such-dir", "config.ocio")
READ_PNG = "fr.inria.openfx.ReadPNG"
WRITE_PNG = "fr.inria.openfx.WritePNG"
FORMATS = NatronEngine.Natron.ProjectFileFormatEnum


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
require_plugin(OCIO_DISPLAY)
require_plugin(OCIO_PYPLUG)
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
    write_png(image, 2, 2)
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
        builtin_options = list(builtin.getParam("ocioInputSpaceIndex").getOptions())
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
    # an OCIODisplay node without a configuration
    display_no_config = app.createNode(OCIO_DISPLAY, -1, group)
    check(display_no_config is not None and display_no_config.setScriptName("DisplayNoConfig"),
          "createNode(%s) in %s failed" % (OCIO_DISPLAY, group_name))
    display_no_config.setLabel("DisplayNoConfig")
    NatronGuiTest.setDialogAnswers(["ok"])
    display_no_config.getParam("ocioConfigFile").setValue(no_config_file)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    # an OCIODisplay node with the built-in configuration, and its second display, which the saved project names
    # otherwise
    display_saved = None
    if has_builtin:
        display = app.createNode(OCIO_DISPLAY)
        check(display is not None and display.setScriptName("Display"), "createNode(%s) failed" % OCIO_DISPLAY)
        display.setLabel("Display")
        default_displays = list(display.getParam("displayIndex").getOptions())
        display.getParam("ocioConfigFile").setValue("ocio://default")
        wait_idle()
        displays = list(display.getParam("displayIndex").getOptions())
        if displays != default_displays and len(displays) > 1:
            display_default = display.getParam("display").getValue()
            display.getParam("displayIndex").setValue(1)
            wait_idle()
            display_saved = display.getParam("display").getValue()
            check(display_saved and display_saved != display_default,
                  "the second display of Display is %r, the default %r" % (display_saved, display_default))
        else:
            print("OCIODisplay keeps its configuration when its OCIO Config File changes (openfx-io before 76f88cd9): "
                  "no Display case, and no DisplayNoConfig case in the Python project")
            display.destroy()
    # a node with a configuration file, a copy of the default configuration, whose file the saved project then
    # names otherwise (below)
    moved_dir = os.path.join(tmpdir, "natroncfg3164")
    os.mkdir(moved_dir)
    moved_file = os.path.join(moved_dir, "config.ocio")
    shutil.copyfile(os.environ["OCIO"], moved_file)
    moved = app.createNode(OCIO_COLORSPACE)
    check(moved is not None and moved.setScriptName("Moved"), "createNode(%s) failed" % OCIO_COLORSPACE)
    moved.setLabel("Moved")
    moved.getParam("ocioConfigFile").setValue(moved_file)
    wait_idle()
    moved.getParam("ocioInputSpaceIndex").setValue(3)
    moved_space = moved.getParam("ocioInputSpace").getValue()
    check(moved_space not in (default_space, saved_space, reader_space, writer_space),
          "the fourth color space of the menu of Moved is %r" % moved_space)
    # a PyPlug whose nodes have their own configurations, which their plug-ins load as the project does, without a
    # dialog, a Read node's too: Colorspace and PyPlugMissing have ocio://default, with ACEScg, which Colorspace then
    # changes and the project names otherwise, and with a color space that ocio://default doesn't have; PyPlugRead and
    # PyPlugWrite a missing file; PyPlugReadSpace and PyPlugWriteSpace ocio://default and a color space that it doesn't
    # have, and the project changes another of their parameters, after which the plug-in is told of the configuration
    # file again at the load
    pyplug_label = None
    if has_builtin:
        NatronGuiTest.clearDialogLog()
        pyplug = app.createNode(OCIO_PYPLUG)
        wait_idle()
        log = list(NatronGuiTest.getDialogLog())
        check(pyplug is not None, "createNode(%s) failed" % OCIO_PYPLUG)
        check(not log, "dialogs at the creation of the PyPlug: %r" % log)
        pyplug_label = pyplug.getLabel()
        pyplug_name = pyplug.getScriptName()
        # (not a parameter that the plug-in computes from others, as the time offset of a Read)
        edits = (("PyPlugReadSpace", "onMissingFrame", 1), ("PyPlugWriteSpace", "overwrite", False))
        for node, param, value in edits:
            inner = app.getNode(pyplug_name + "." + node)
            check(inner is not None and inner.getParam(param) is not None, "no %s.%s in the PyPlug" % (node, param))
            inner.getParam(param).setValue(value)
        wait_idle()
        inner = app.getNode(pyplug.getScriptName() + ".Colorspace")
        inner_menu = inner.getParam("ocioInputSpaceIndex")
        inner_options = [o.split("/")[-1] for o in inner_menu.getOptions()]
        check("Linear AdobeRGB" in inner_options, "ocio://default has no Linear AdobeRGB: %r" % inner_options)
        inner_menu.setValue(inner_options.index("Linear AdobeRGB"))
        wait_idle()
        pyplug_space = inner.getParam("ocioInputSpace").getValue()
        check(pyplug_space and pyplug_space != "ACEScg",
              "the color space of Colorspace in the PyPlug is %r" % pyplug_space)
    # as if the project was made with another configuration
    renames = [("ocioInputSpace", saved_space, "NoSuchColorspace"),
               ("ocioInputSpace", reader_space, "NoSuchFileSpace"),
               ("ocioInputSpace", writer_space, "NoSuchWriterSpace"),
               ("ocioInputSpace", moved_space, "NoSuchMovedSpace")]
    if display_saved:
        renames.append(("display", display_saved, "NoSuchDisplay"))
    if pyplug_label:
        renames.append(("ocioInputSpace", pyplug_space, "NoSuchPyPlugSpace"))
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

    # the report gives the configuration file as the plug-in reads it, canonical (Project::canonicalizePath()):
    # without the ".." of the OCIO variable of CI, with the symbolic links resolved (macOS /var/folders), and with "/"
    # separators (Windows)
    def canonical(path):
        return os.path.realpath(path).replace(os.sep, "/")

    ocio_file = canonical(os.environ["OCIO"])
    expected = {"Missing": ("Input Colorspace (ocioInputSpace)", "NoSuchColorspace", ocio_file),
                "Reader": ("File Colorspace (ocioInputSpace)", "NoSuchFileSpace", ocio_file),
                "Writer": ("Input Colorspace (ocioInputSpace)", "NoSuchWriterSpace", ocio_file),
                "Moved": ("Input Colorspace (ocioInputSpace)", "NoSuchMovedSpace", canonical(moved_file))}
    # the projects saved from the first load of ocio.ntp, where Moved has a name that its configuration doesn't have,
    # whose configuration file is then missing
    moved_projects = []
    gone_file = os.path.join(tmpdir, "natrongone3164", "config.ocio")
    display_lines = {}  # the lines of the report on Display, at each load
    for project in projects:
        python = project.endswith(".py")
        for what in ("first load of %s" % os.path.basename(project), "second load of %s" % os.path.basename(project)):
            loaded, reports = load_reports(app, project, what)
            check(len(reports) == 1, "one report expected at the %s, got %r" % (what, reports))
            lines = reports[0].split("\n")
            # the configuration of new nodes, in the same canonical form as the lines of the nodes
            check("The OpenColorIO configuration of new nodes is %s." % ocio_file in reports[0],
                  "the report doesn't name the configuration of new nodes as %s (%s): %r" % (ocio_file, what, reports[0]))
            for node, (param, value, config_file) in sorted(expected.items()):
                found = lines_of(lines, node)
                check(len(found) == 1 and found[0].endswith(
                    " %s is \"%s\", which is not in the OpenColorIO configuration %s." % (param, value, config_file)),
                      "the report doesn't list %s once with its missing color space (%s): %r"
                      % (node, what, reports[0]))
            if display_saved:
                found = lines_of(lines, "Display")
                check(any(l.endswith(" (display) is \"NoSuchDisplay\", which is not in the OpenColorIO configuration "
                                     "ocio://default.") for l in found),
                      "the report doesn't list the display of Display (%s): %r" % (what, reports[0]))
                # its view, a view of the display that the project names otherwise, is not one of NoSuchDisplay
                for line in found:
                    check("(view)" not in line or line.endswith(
                        " is \"%s\", which is not a view of display \"NoSuchDisplay\" in the OpenColorIO configuration "
                        "ocio://default." % line.split("(view) is \"")[1].split("\"")[0]),
                          "the view line of Display (%s): %r" % (what, line))
                display_lines[what] = found
            if pyplug_label:
                # the nodes of the PyPlug keep the names that their configuration doesn't have, and the Read node's
                # configuration file is missing
                for node, value in (("Colorspace", "NoSuchPyPlugSpace"), ("PyPlugMissing", "NoSuchPyPlugScriptSpace")):
                    found = lines_of(lines, node)
                    check(len(found) == 1 and found[0].startswith("%s in the PyPlug %s" % (node, pyplug_label)) and
                          found[0].endswith(" (ocioInputSpace) is \"%s\", which is not in the OpenColorIO "
                                            "configuration ocio://default." % value),
                          "the report doesn't list %s once with its missing color space (%s): %r"
                          % (node, what, reports[0]))
                for node, value in (("PyPlugReadSpace", "NoSuchPyPlugReadSpace"),
                                    ("PyPlugWriteSpace", "NoSuchPyPlugWriteSpace")):
                    found = lines_of(lines, node)
                    check(len(found) == 1 and found[0].startswith("%s in the PyPlug %s" % (node, pyplug_label)) and
                          found[0].endswith(" (ocioInputSpace) is \"%s\", which is not in the OpenColorIO "
                                            "configuration ocio://default." % value),
                          "the report doesn't list %s once with its missing color space (%s): %r"
                          % (node, what, reports[0]))
                for node, param, value in edits:
                    inner = loaded.getNode(pyplug_name + "." + node)
                    check(inner is not None and inner.getParam(param).getValue() == value,
                          "%s.%s doesn't keep its value (%s)" % (node, param, what))
                for node in ("PyPlugRead", "PyPlugWrite"):
                    found = lines_of(lines, node)
                    check(len(found) == 1 and found[0].startswith("%s in the PyPlug %s" % (node, pyplug_label)) and
                          "no OpenColorIO configuration (\"%s\" doesn't load)" % PYPLUG_MISSING_CONFIG in found[0],
                          "the report doesn't list %s once without a configuration (%s): %r" % (node, what, reports[0]))
            group = loaded.getNode(group_name)
            check(group is not None, "no %s node" % group_name)
            # a file that exists is canonical in the report (macOS: /private/var/folders for /var/folders, where
            # tempfile makes tmpdir), a missing one as the node has it
            for name, prefix, config_file in (("NoConfig", "NoConfig in %s (" % group.getLabel(), no_config_file),
                                              ("BadConfig", "BadConfig (", canonical(bad_config_file))):
                no_config_lines = lines_of(lines, name)
                # one line, with each color space of the node
                check(len(no_config_lines) == 1 and no_config_lines[0].startswith(prefix) and
                      "no OpenColorIO configuration (\"%s\" doesn't load); Input Colorspace (ocioInputSpace)"
                      % config_file in no_config_lines[0] and
                      "Output Colorspace (ocioOutputSpace)" in no_config_lines[0],
                      "the report doesn't list %s once without a configuration (%s): %r" % (name, what, reports[0]))
            if display_saved or not python:
                found = lines_of(lines, "DisplayNoConfig")
                check(len(found) == 1 and found[0].startswith("DisplayNoConfig in %s (" % group.getLabel()) and
                      "no OpenColorIO configuration (\"%s\" doesn't load); Input Colorspace (ocioInputSpace)"
                      % no_config_file in found[0] and "(display)" in found[0] and "(view)" in found[0],
                      "the report doesn't list DisplayNoConfig once without a configuration (%s): %r"
                      % (what, reports[0]))
            check(not lines_of(lines, "Good"), "the report lists Good (%s): %r" % (what, reports[0]))
            if has_builtin:
                check(not lines_of(lines, "Builtin"), "the report lists Builtin (%s): %r" % (what, reports[0]))
                # the configuration of the node is the one of its file
                options = list(loaded.getNode("Builtin").getParam("ocioInputSpaceIndex").getOptions())
                check(options == builtin_options, "the menu of Builtin has %d names, not the %d of ocio://default (%s)"
                      % (len(options), len(builtin_options), what))
            check_load_report_dialog(reports[0], what)
            for node in sorted(expected):
                check(find_in_graph(None, node) == [node], "Find doesn't select %s" % node)
            check(find_in_graph(group, "NoConfig") == ["NoConfig"],
                  "Find in %s doesn't select NoConfig" % group_name)
            if not moved_projects:
                for name, file_format in (("moved.ntp", FORMATS.eProjectFileFormatText),
                                          ("moved.py", FORMATS.eProjectFileFormatPython)):
                    moved_project = os.path.join(tmpdir, name)
                    check(loaded.saveProjectAs(moved_project, file_format), "saveProjectAs(%s) failed" % moved_project)
                    with open(moved_project) as f:
                        text = f.read()
                    check("natroncfg3164" in text, "%s doesn't save the configuration file of Moved" % name)
                    with open(moved_project, "w") as f:
                        f.write(text.replace("natroncfg3164", "natrongone3164"))
                    moved_projects.append(moved_project)
            # (the load didn't change the project: closing it asks nothing)
            NatronGuiTest.clearDialogLog()
            check(loaded.resetProject(), "resetProject() failed (%s)" % what)
            wait_idle()
            log = list(NatronGuiTest.getDialogLog())
            check(not log, "dialogs at the reset after the %s: %r" % (what, log))
    # the same display lines in both formats
    check(len(set(tuple(l) for l in display_lines.values())) <= 1, "the lines of Display differ: %r" % display_lines)
    for project in moved_projects:
        what = "load of %s" % os.path.basename(project)
        loaded, reports = load_reports(app, project, what)
        check(len(reports) == 1, "one report expected at the %s, got %r" % (what, reports))
        found = lines_of(reports[0].split("\n"), "Moved")
        check(len(found) == 1 and found[0].startswith("Moved (") and
              "no OpenColorIO configuration (\"%s\" doesn't load); Input Colorspace (ocioInputSpace) "
              "\"NoSuchMovedSpace\"" % gone_file in found[0],
              "the report doesn't list Moved once without a configuration (%s): %r" % (what, reports[0]))
        check(loaded.resetProject(), "resetProject() failed (%s)" % what)
        wait_idle()
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
