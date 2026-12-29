"""Helpers shared by the generators of the User Guide's tutorial projects.

A tutorial page of the User Guide, tutorials-<page>.rst, may have a generator
next to it, make_<page>-tutorial.py, which builds the tutorial's Natron
project under NatronRenderer, headless:

    NatronRenderer -t <path to>/make_<page>-tutorial.py </dev/null

A generator saves its project, the small assets that it makes and a
README.txt in the current folder; tools/tutorials/make_tutorial_projects.py
runs it in an empty folder and zips that folder as <page>-tutorial.zip, the
file that the reader downloads. Every file path in the project is relative to
it, through the [Project] variable.

This module holds what the generators share: the creation, naming,
placement and connection of nodes, the setting of parameters, the saving of
a project that holds no absolute path, and the checks of the saved project
once loaded again.

Keep it in step with openfx-misc's doc/tutorial_project.py, which does the
same for the plug-in tutorials: the functions of the same name do the same
thing, with the same arguments first (this module's create also takes the
parameter values, its load_project the labels of the nodes to find, and it
adds set_format, set_frame_range, set_curve, curve_points, check_params,
check_curve, set_keys, check_keys, colorspace_option_is, file_colorspace,
set_colorspace, check_colorspace, WriteSpec, create_writes, check_writes,
node_by_label and write_text).

NatronRenderer -t runs a generator without __file__, so a generator finds
this module from its own path on the command line, the argument after -t,
and puts that folder on sys.path before it imports it.
"""

from __future__ import annotations

import os
import re
import sys
from typing import Any, Sequence, cast

# A Write node of a tutorial, as create_writes and check_writes take it: its
# label, its file name below [Project] (with #### for the frame number of a
# sequence), the names of its File Colorspace, its settings as set_params
# takes them, and the pixel coding that WriteFFmpeg selects (its Selected
# Pixel Coding, such as YUV422/10), or None not to check it.
WriteSpec = tuple[str, str, Sequence[str], dict[str, Any], str | None]
# The keys of a parameter, as set_keys and check_keys take them: (frame,
# value) pairs, where a value is a number for every dimension or a tuple with
# one number per dimension.
Keys = Sequence[tuple[int, Any]]

# The project holds no absolute path. Natron keeps the [OCIO] and [Project]
# folders in the projectPaths parameter and sets both when it loads a
# project, [Project] to the folder of the .ntp and [OCIO] to that of the
# colour configuration in use, so their saved values are never used. [OCIO]
# is emptied before the project is saved. [Project] can't be, because saving
# sets it to the folder of the .ntp: its value is emptied in the saved file,
# where the parameter is one string preceded by its length, as Natron's
# portable binary archive writes it (Engine/PortableBinaryArchive.h). This
# works around Natron saving the absolute folder of [Project] in the
# project, which Natron 2.5 and RB-2.6 builds before its commit 26f76e6f03
# do: since that commit, a saved project has no [Project] entry, and there
# is nothing to empty. Remove clear_project_path, encode_length, SAVED_PATHS,
# PROJECT_ENTRY and EMPTY_PATHS, and keep the reload check, once the
# natron-weekly packages include 26f76e6f03: the generators run only with
# RB-2.6 builds, so the splice serves only development ones.
OCIO_PATH = re.compile(r"<Name>OCIO</Name><Value>[^<]*</Value>")
SAVED_PATHS = re.compile(
    rb"<Name>OCIO</Name><Value></Value><Name>Project</Name><Value>[^<]*</Value>"
)
PROJECT_ENTRY = b"<Name>Project</Name>"
EMPTY_PATHS = (
    b"<Name>OCIO</Name><Value></Value><Name>Project</Name><Value></Value>"
)


def natron_app() -> Any:
    """Returns Natron's app object, which NatronRenderer provides.

    Returns:
        The app.
    """
    import __main__  # pylint: disable=import-outside-toplevel

    return getattr(__main__, "app")


def natron_engine() -> Any:
    """Returns the NatronEngine module, which NatronRenderer provides.

    Returns:
        The module.
    """
    return sys.modules["NatronEngine"]


def param(node: Any, name: str) -> Any:
    """Returns a parameter of a node, or stops if it has none of that name.

    Args:
        node: The node.
        name: The script name of the parameter.

    Returns:
        The parameter.

    Raises:
        SystemExit: The node has no parameter of that name.
    """
    p = node.getParam(name)
    if p is None:
        raise SystemExit(
            "%s has no parameter %s" % (node.getScriptName(), name)
        )
    return p


def set_params(node: Any, values: dict[str, Any]) -> None:
    """Sets parameters of a node, in the order given.

    Args:
        node: The node.
        values: The values by script name: a number (the option index of a
            choice parameter), a boolean, a string (the option ID of a choice
            parameter, or the text of a string or file parameter) or a tuple
            or list of numbers, one per dimension. A number given to a
            parameter of several dimensions, such as a colour, goes to all of
            them: give a tuple to a colour whose alpha must stay at 1.

    Raises:
        SystemExit: The node lacks one of the parameters, a choice parameter
            gets neither an option ID nor an option index, or has no option
            of that ID or index (Natron would keep the old value), or a
            tuple or list has not one number per dimension.
    """
    choice_param = natron_engine().ChoiceParam
    for name, value in values.items():
        p = param(node, name)
        if isinstance(p, choice_param) and (
            isinstance(value, bool) or not isinstance(value, (str, int))
        ):
            raise SystemExit(
                "%s.%s takes an option ID or index, not %r"
                % (node.getScriptName(), name, value)
            )
        if isinstance(value, str) and isinstance(p, choice_param):
            p.set(value)
            if p.getValueID() != value:
                raise SystemExit(
                    "%s.%s has no option %s"
                    % (node.getScriptName(), name, value)
                )
            continue
        if (
            isinstance(value, int)
            and not isinstance(value, bool)
            and isinstance(p, choice_param)
            and not 0 <= value < p.getNumOptions()
        ):
            raise SystemExit(
                "%s.%s has no option %d" % (node.getScriptName(), name, value)
            )
        if (
            isinstance(value, (int, float))
            and not isinstance(value, bool)
            and p.getNumDimensions() > 1
        ):
            value = (value,) * p.getNumDimensions()
        if isinstance(value, (tuple, list)):
            value = cast(Sequence[Any], value)
            if len(value) != p.getNumDimensions():
                raise SystemExit(
                    "%s.%s has %d dimensions, not %d"
                    % (
                        node.getScriptName(),
                        name,
                        p.getNumDimensions(),
                        len(value),
                    )
                )
            for dimension, v in enumerate(value):
                p.setValue(v, dimension)
        else:
            p.set(value)


def set_curve(
    node: Any,
    name: str,
    curve: int,
    points: Sequence[tuple[float, float]],
) -> None:
    """Replaces the control points of one curve of a parametric parameter.

    The curves of a node's curve parameter (the lookupTable of ColorLookup,
    the hue of HueCorrect and HueKeyer) are numbered as the plug-in numbers
    them: in ColorLookup, 0 is the master curve and 4 the alpha one.

    Args:
        node: The node.
        name: The script name of the parametric parameter.
        curve: The index of the curve.
        points: The (x, y) control points.

    Raises:
        SystemExit: A control point can't be added.
    """
    p = param(node, name)
    p.deleteAllControlPoints(curve)
    ok = natron_engine().Natron.StatusEnum.eStatusOK
    for x, y in points:
        if p.addControlPoint(curve, x, y) != ok:
            raise SystemExit(
                "%s.%s: cannot add the point (%s, %s) to curve %d"
                % (node.getScriptName(), name, x, y, curve)
            )


def curve_points(node: Any, name: str, curve: int) -> list[tuple[float, float]]:
    """Returns the control points of one curve of a parametric parameter.

    Args:
        node: The node.
        name: The script name of the parametric parameter.
        curve: The index of the curve.

    Returns:
        The (x, y) control points.
    """
    p = param(node, name)
    points = []
    for i in range(p.getNControlPoints(curve)):
        _, x, y, _, _ = p.getNthControlPoint(curve, i)
        points.append((x, y))
    return points


def check_params(
    project: Any, path: str, label: str, values: dict[str, Any]
) -> None:
    """Checks parameters of a node of a loaded project.

    Args:
        project: The app that holds the loaded project.
        path: The .ntp file, for the messages.
        label: The label of the node.
        values: The expected values by script name, as set_params takes
            them (a choice parameter by its option ID); numbers are compared
            within 1e-6, and a number given to a parameter of several
            dimensions is expected in all of them.

    Raises:
        SystemExit: The node is missing or lacks a parameter, or a parameter
            has another value.
    """
    node = node_by_label(project, label)
    choice = natron_engine().ChoiceParam
    for name, value in values.items():
        p = param(node, name)
        if isinstance(p, choice):
            got: Any = p.getValueID()
            same = got == value
        elif isinstance(value, (bool, str)):
            got = p.getValue()
            same = got == value
        else:
            n = p.getNumDimensions()
            want = (
                tuple(value)
                if isinstance(value, (tuple, list))
                else (value,) * n
            )
            got = (
                tuple(p.getValue(d) for d in range(n))
                if n > 1
                else (p.getValue(),)
            )
            same = len(got) == len(want) and all(
                abs(a - b) <= 1e-6 for a, b in zip(got, want)
            )
        if not same:
            raise SystemExit(
                "%s: %s.%s is %s, not %s" % (path, label, name, got, value)
            )


def check_curve(
    project: Any,
    path: str,
    label: str,
    name: str,
    curve: int,
    points: Sequence[tuple[float, float]],
) -> None:
    """Checks the control points of one curve of a node of a loaded project.

    Args:
        project: The app that holds the loaded project.
        path: The .ntp file, for the messages.
        label: The label of the node.
        name: The script name of the parametric parameter.
        curve: The index of the curve, as set_curve takes it.
        points: The expected (x, y) control points, compared within 1e-6.

    Raises:
        SystemExit: The node is missing, or the curve has other points.
    """
    got = curve_points(node_by_label(project, label), name, curve)
    if len(got) != len(points) or any(
        abs(a - b) > 1e-6 for p, q in zip(got, points) for a, b in zip(p, q)
    ):
        raise SystemExit(
            "%s: curve %d of %s.%s is %s, not %s"
            % (path, curve, label, name, got, list(points))
        )


def set_keys(node: Any, name: str, keys: Keys) -> None:
    """Sets keyframes on a parameter.

    Args:
        node: The node.
        name: The script name of the parameter.
        keys: The keys: a number is set in every dimension, a tuple gives
            one number per dimension.

    Raises:
        SystemExit: The node has no such parameter, or a tuple has the wrong
            length.
    """
    p = param(node, name)
    n = p.getNumDimensions()
    for frame, value in keys:
        values = (
            tuple(value) if isinstance(value, (tuple, list)) else (value,) * n
        )
        if len(values) != n:
            raise SystemExit(
                "%s.%s has %d dimensions, not %d"
                % (node.getScriptName(), name, n, len(values))
            )
        for dimension, v in enumerate(values):
            p.setValueAtTime(v, frame, dimension)


def check_keys(
    project: Any, path: str, label: str, name: str, keys: Keys
) -> None:
    """Checks the keyframes of a parameter of a node of a loaded project.

    Args:
        project: The app that holds the loaded project.
        path: The .ntp file, for the messages.
        label: The label of the node.
        name: The script name of the parameter.
        keys: The keys, as set_keys takes them; values are compared within
            1e-6.

    Raises:
        SystemExit: The node or the parameter is missing, or the parameter
            has another value at a key.
    """
    p = param(node_by_label(project, label), name)
    n = p.getNumDimensions()
    for frame, value in keys:
        values = (
            tuple(value) if isinstance(value, (tuple, list)) else (value,) * n
        )
        got = tuple(p.getValueAtTime(frame, d) for d in range(n))
        if len(got) != len(values) or any(
            abs(a - b) > 1e-6 for a, b in zip(got, values)
        ):
            raise SystemExit(
                "%s: %s.%s is %s at frame %d, not %s"
                % (path, label, name, got, frame, values)
            )


def colorspace_option_is(option: str, name: str) -> bool:
    """Tells whether an option of a File Colorspace menu is a colour space.

    Args:
        option: The option ID, the menu label: the colour space name, after
            its family and a slash if it has one (Curves/Rec 709 Curve).
            openfx-io writes a slash of the name as a division slash, U+2215
            (Spaces/Linear sRGB \u2215 REC.709 D65), since its commit
            ade68a5f; the plain slash is also matched for the development
            packages built before it. Match only the division slash once
            every package that the generators run with includes ade68a5f.
        name: The colour space name.

    Returns:
        Whether the option is that colour space.
    """
    for label in (name.replace("/", "\u2215"), name):
        if option == label or option.endswith("/" + label):
            return True
    return False


def file_colorspace(node: Any) -> str:
    """Returns the prefix of the File Colorspace parameters of a node.

    Args:
        node: The Read or Write node.

    Returns:
        ocioInputSpace for a Read node, which converts from the file's colour
        space, ocioOutputSpace for a Write node, which converts to it.
    """
    if node.getPluginID() == "fr.inria.built-in.Read":
        return "ocioInputSpace"
    return "ocioOutputSpace"


def set_colorspace(node: Any, names: Sequence[str]) -> None:
    """Sets the File Colorspace of a Read or Write node, by its config name.

    The colour spaces have other names in other OpenColorIO configs (Rec 709
    Curve in Natron's natron config, nuke_rec709 in the blender one), so the
    first of the names that the node's config has is set, through the menu.
    The colour space is also marked as chosen (ocioInputSpaceSet or
    ocioOutputSpaceSet), so that a change of file name keeps it: the menu
    marks it only when the choice differs from the default for the file type.

    A Read node of a file that is not there yet (footage that the reader
    downloads) needs it: the JPEG reader can't guess the colour space of a
    missing file and leaves the default, linear, where sRGB is meant.

    Args:
        node: The Read or Write node.
        names: The colour space names to look for, in order.

    Raises:
        SystemExit: The node has no File Colorspace parameters, its config
            has none of the names, or the menu doesn't take the option.
    """
    prefix = file_colorspace(node)
    choice = param(node, prefix + "Index")
    options = [str(choice.getOption(i)) for i in range(choice.getNumOptions())]
    for name in names:
        for option in options:
            if colorspace_option_is(option, name):
                set_params(node, {prefix + "Index": option})
                if node.getParam(prefix + "Set") is not None:
                    set_params(node, {prefix + "Set": True})
                return
    raise SystemExit(
        "%s: the OpenColorIO config has no colour space %s"
        % (node.getScriptName(), " or ".join(names))
    )


def check_colorspace(
    project: Any, path: str, label: str, names: Sequence[str]
) -> None:
    """Checks the File Colorspace of a Read or Write node of a loaded project.

    Args:
        project: The app that holds the loaded project.
        path: The .ntp file, for the messages.
        label: The label of the node.
        names: The colour space names that set_colorspace was given.

    Raises:
        SystemExit: The node is missing, or its File Colorspace is not one of
            the names or is not marked as chosen.
    """
    node = node_by_label(project, label)
    prefix = file_colorspace(node)
    got = param(node, prefix + "Index").getValueID()
    if not any(colorspace_option_is(got, n) for n in names):
        raise SystemExit(
            "%s: the File Colorspace of %s is %s" % (path, label, got)
        )
    chosen = node.getParam(prefix + "Set")
    if chosen is not None and not chosen.getValue():
        raise SystemExit(
            "%s: the File Colorspace of %s is not marked as chosen"
            % (path, label)
        )


def check_writes(
    project: Any,
    path: str,
    writes: Sequence[WriteSpec],
    frame: int,
) -> None:
    """Checks the Write nodes of a loaded project and renders one frame.

    For each Write node: its file name, its settings, its File Colorspace
    (chosen, and one of the names given), the pixel coding that WriteFFmpeg
    selects, and a render of the frame, whose file is then removed.

    Args:
        project: The app that holds the loaded project.
        path: The .ntp file.
        writes: The Write nodes, a WriteSpec each.
        frame: The frame to render.

    Raises:
        SystemExit: A node is missing or lost a setting, WriteFFmpeg selects
            another pixel coding, or a Write node renders no file.
    """
    folder = os.path.dirname(path)
    for label, filename, colorspaces, settings, coding in writes:
        node = node_by_label(project, label)
        check_params(
            project,
            path,
            label,
            dict(settings, filename="[Project]/" + filename),
        )
        check_colorspace(project, path, label, colorspaces)
        if coding is not None:
            got = param(node, "infoPixelFormat").getValue()
            if got != coding:
                raise SystemExit(
                    "%s: %s writes %s, not %s" % (path, label, got, coding)
                )
        project.render(node, frame, frame)
        rendered = os.path.join(
            folder, filename.replace("####", "%04d" % frame)
        )
        if not os.path.isfile(rendered) or os.path.getsize(rendered) == 0:
            raise SystemExit("%s: %s rendered no %s" % (path, label, rendered))
        os.remove(rendered)


def create_writes(
    app: Any,
    source: Any,
    sections: Sequence[tuple[str, float, float, Sequence[WriteSpec]]],
) -> None:
    """Creates the Write nodes of a tutorial, one Backdrop per section.

    Args:
        app: Natron's app.
        source: The node that every Write node renders.
        sections: One tuple per section: its title, the left and the width
            of its Backdrop, and its Write nodes, a WriteSpec each (the
            pixel coding is not used here).

    Raises:
        SystemExit: A node can't be created, set or connected, or the config
            lacks a colour space.
    """
    for title, left, width, writes in sections:
        section(app, None, title, left, 0, width, 300)
        for i, (label, filename, colorspaces, settings, _) in enumerate(writes):
            write = create(
                app,
                "fr.inria.built-in.Write",
                None,
                label,
                left + 100 + 250 * i,
                150,
                {"filename": "[Project]/" + filename},
            )
            # the writer's parameters exist once the file name has chosen it
            set_params(write, settings)
            set_colorspace(write, colorspaces)
            connect(write, "Source", source)


def create(
    app: Any,
    plugin_id: str,
    script_name: str | None,
    label: str,
    x: float,
    y: float,
    values: dict[str, Any] | None = None,
) -> Any:
    """Creates a node, names it, places it and sets its parameters.

    Args:
        app: Natron's app.
        plugin_id: The plug-in identifier.
        script_name: The script name, or None to keep the name that Natron
            gives the node.
        label: The label shown in the node graph, or "" for none.
        x: The horizontal position in the node graph.
        y: The vertical position in the node graph.
        values: The parameter values, as set_params takes them.

    Returns:
        The node.

    Raises:
        SystemExit: The plug-in is not loaded, the script name is taken, or
            a parameter can't be set.
    """
    node = app.createNode(plugin_id)
    if node is None:
        raise SystemExit(
            "cannot create %s: is its plug-in in the plug-in path?" % plugin_id
        )
    if script_name is not None and not node.setScriptName(script_name):
        raise SystemExit("cannot name a node %s" % script_name)
    if label:
        node.setLabel(label)
    node.setPosition(x, y)
    if values:
        set_params(node, values)
    return node


def connect(node: Any, label: str, source: Any) -> None:
    """Connects a node to the input of another, by the input's label.

    Args:
        node: The node whose input is connected.
        label: The label of the input (Source, B, A, A2, Mask...).
        source: The node connected to it.

    Raises:
        SystemExit: The node has no input of that label, or the connection
            fails.
    """
    for i in range(node.getMaxInputCount()):
        if node.getInputLabel(i) == label:
            if not node.connectInput(i, source):
                raise SystemExit(
                    "cannot connect input %s of %s"
                    % (label, node.getScriptName())
                )
            return
    raise SystemExit("%s has no input %s" % (node.getScriptName(), label))


def section(
    app: Any,
    script_name: str | None,
    title: str,
    x: float,
    y: float,
    w: float,
    h: float,
) -> None:
    """Creates the Backdrop of a section of a tutorial.

    Args:
        app: Natron's app.
        script_name: The script name of the Backdrop, or None.
        title: The title of the section in the tutorial page.
        x: The left of the Backdrop in the node graph.
        y: The top of the Backdrop in the node graph.
        w: The width.
        h: The height.

    Raises:
        SystemExit: The Backdrop can't be created.
    """
    create(app, "fr.inria.built-in.BackDrop", script_name, title, x, y).setSize(
        w, h
    )


def set_format(
    app: Any, format_id: str, size: tuple[int, int] | None = None
) -> None:
    """Sets the output format of the project, adding it first if needed.

    Args:
        app: Natron's app.
        format_id: The name of the format, such as HD.
        size: The width and height of a format to add (with square pixels),
            or None for one of Natron's formats.

    Raises:
        SystemExit: The project has no output format parameter, or the
            format is not set.
    """
    if size is not None:
        app.addFormat("%s %dx%d 1" % (format_id, size[0], size[1]))
    output_format = app.getProjectParam("outputFormat")
    if output_format is None:
        raise SystemExit("the project has no outputFormat parameter")
    output_format.set(format_id)
    if output_format.getValueID() != format_id:
        raise SystemExit("cannot set the project format to %s" % format_id)


def set_frame_range(app: Any, frames: tuple[int, int]) -> None:
    """Sets the frame range of the project.

    Args:
        app: Natron's app.
        frames: The first and last frames.

    Raises:
        SystemExit: The project has no frame range parameter.
    """
    frame_range = app.getProjectParam("frameRange")
    if frame_range is None:
        raise SystemExit("the project has no frameRange parameter")
    frame_range.setValue(frames[0], 0)
    frame_range.setValue(frames[1], 1)


def encode_length(length: int) -> bytes:
    """Encodes a string length as Natron's portable binary archive does.

    The archive stores an integer as a signed byte count followed by the
    magnitude, little-endian, in as few bytes as it needs
    (Engine/PortableBinaryArchive.cpp).

    Args:
        length: The length, 0 or more.

    Returns:
        The encoded length.
    """
    if length == 0:
        return b"\x00"
    magnitude = length.to_bytes((length.bit_length() + 7) // 8, "little")
    return bytes([len(magnitude)]) + magnitude


def clear_ocio_path(app: Any) -> None:
    """Empties the [OCIO] folder in the projectPaths parameter.

    It is called before the project is saved.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: The project has no projectPaths parameter.
    """
    paths = app.getProjectParam("projectPaths")
    if paths is None:
        raise SystemExit("the project has no projectPaths parameter")
    paths.set(
        OCIO_PATH.sub("<Name>OCIO</Name><Value></Value>", str(paths.getValue()))
    )


# Works around the absolute [Project] folder in saved projects; see
# SAVED_PATHS.
def clear_project_path(path: str) -> None:
    """Empties the saved [Project] folder in a binary .ntp file.

    A file without a [Project] entry, which Natron saves since its commit
    26f76e6f03, is left as it is.

    Args:
        path: The .ntp file, saved in the binary format with an empty [OCIO]
            folder.

    Raises:
        SystemExit: The file has a [Project] entry but not exactly one
            projectPaths string with it, or the string's length is not where
            it should be.
    """
    with open(path, "rb") as ntp:
        project = ntp.read()
    found = list(SAVED_PATHS.finditer(project))
    if not found and PROJECT_ENTRY not in project:
        return
    if len(found) != 1:
        raise SystemExit(
            "%s: expected one projectPaths string, found %d"
            % (path, len(found))
        )
    old = found[0]
    prefix = encode_length(len(old.group(0)))
    if project[old.start() - len(prefix) : old.start()] != prefix:
        raise SystemExit(
            "%s: the projectPaths string has no length before it" % path
        )
    project = (
        project[: old.start() - len(prefix)]
        + encode_length(len(EMPTY_PATHS))
        + EMPTY_PATHS
        + project[old.end() :]
    )
    with open(path, "wb") as ntp:
        ntp.write(project)


def binary_format() -> Any:
    """Returns Natron's binary project format, its default one.

    Returns:
        The format, from the NatronEngine module that NatronRenderer provides.
    """
    engine = natron_engine()
    return engine.Natron.ProjectFileFormatEnum.eProjectFileFormatBinary


def start_project(app: Any, target: str) -> bool:
    """Saves the empty project once, before its nodes are created.

    The first save makes [Project] the folder of the .ntp while the Read and
    Write nodes are created.

    Args:
        app: Natron's app.
        target: The .ntp file.

    Returns:
        Whether the backup that the second save makes, <target>.~1~, was
        already there; finish_project removes it otherwise.

    Raises:
        SystemExit: The project can't be saved.
    """
    had_backup = os.path.exists(target + ".~1~")
    if not app.saveProjectAs(target, binary_format()):
        raise SystemExit("cannot save %s" % target)
    return had_backup


def finish_project(app: Any, target: str, had_backup: bool) -> None:
    """Saves the project with no absolute path in it.

    It empties [OCIO], saves the project again, removes the backup of the
    first save unless it was there before, and empties [Project] in the saved
    file if Natron saved it there.

    Args:
        app: Natron's app.
        target: The .ntp file, which start_project saved.
        had_backup: What start_project returned.

    Raises:
        SystemExit: The project can't be saved, or its [Project] folder can't
            be emptied.
    """
    clear_ocio_path(app)
    if not app.saveProjectAs(target, binary_format()):
        raise SystemExit("cannot save %s" % target)
    backup = target + ".~1~"
    if not had_backup and os.path.exists(backup):
        os.remove(backup)
    clear_project_path(target)


def load_project(
    app: Any,
    path: str,
    format_id: str,
    frame_range: tuple[int, int] | None = None,
    labels: Sequence[str] = (),
) -> Any:
    """Loads a saved project again and makes the checks that all share.

    The output format and the frame range are stored after the projectPaths
    string that clear_project_path rewrites, so a wrong length there would
    show in them.

    Args:
        app: Natron's app.
        path: The .ntp file.
        format_id: The option ID of the project's output format.
        frame_range: The project's frame range, or None not to check it.
        labels: The labels of the nodes that the project must have.

    Returns:
        The app that holds the loaded project, for the generator's own checks.

    Raises:
        SystemExit: The project does not load or loads with errors, its output
            format or its frame range is not the expected one, a node is
            missing, or Natron did not set [Project] again.
    """
    loaded = app.loadProject(path)
    if loaded is None:
        raise SystemExit("%s does not load" % path)
    if loaded.projectLoadedWithErrors():
        raise SystemExit("%s loads with errors" % path)
    output_format = loaded.getProjectParam("outputFormat")
    got_format = None if output_format is None else output_format.getValueID()
    if got_format != format_id:
        raise SystemExit(
            "%s: the output format is %s, not %s"
            % (path, got_format, format_id)
        )
    if frame_range is not None:
        project_range = loaded.getProjectParam("frameRange")
        got_range = (
            None
            if project_range is None
            else (project_range.getValue(0), project_range.getValue(1))
        )
        if got_range != frame_range:
            raise SystemExit(
                "%s: the frame range is %s, not %d-%d"
                % ((path, got_range) + frame_range)
            )
    found = {str(node.getLabel()) for node in loaded.getChildren()}
    missing = sorted(set(labels) - found)
    if missing:
        raise SystemExit("%s: no node %s" % (path, ", ".join(missing)))
    paths = loaded.getProjectParam("projectPaths")
    if (
        paths is None
        or re.search(
            r"<Name>Project</Name><Value>[^<]+</Value>", str(paths.getValue())
        )
        is None
    ):
        raise SystemExit("%s: [Project] is not set after loading" % path)
    return loaded


def node_by_label(project: Any, label: str) -> Any:
    """Returns the node of a project that has a label.

    Args:
        project: The app that holds the project.
        label: The label.

    Returns:
        The node.

    Raises:
        SystemExit: No node, or more than one, has that label.
    """
    found = [n for n in project.getChildren() if n.getLabel() == label]
    if len(found) != 1:
        raise SystemExit("%d nodes labelled %s" % (len(found), label))
    return found[0]


def write_text(path: str, text: str) -> None:
    """Writes a text file of the tutorial (an asset, its README.txt).

    Args:
        path: The file.
        text: Its content, written in UTF-8 with Unix line ends.
    """
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
