"""Makes the Natron project of tutorials-evaluating-script-structure.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_evaluating-script-structure-tutorial.py \
        </dev/null

The page is a list of good practices rather than steps, so the project is an
example that follows them, in the folder layout of the page's "Use paths
relative to the project" example:

    comp/
        comp-out/                 the render goes here
        _setup/
            01_01_qua_v1.ntp      the project
            sources/
                paving.jpg        the source image, made by this script

The project's format and frame rate are set before any node is added; the
Read node reads [Project]/sources/paving.jpg (a file below the project) and
the Write node writes [Project]/../comp-out/01_01_qua_v1.jpg (a folder above
it). The main stream goes down the B inputs; the lightness and the
saturation are adjusted in separate, simple nodes (Multiply, then
Saturation); a new element comes in through the A input of its own Merge
node, unpremultiplied before its colour correction and premultiplied again
after it; and the effects that a matte limits (a blur and a grade) are
applied without masks, then mixed once with the original by a KeyMix node
and that matte. Each node's label says which practice it shows.

paving.jpg is a grey checkerboard with dark joints, which stands in for the
page's photograph; the README.txt at the top of the zip says so.

The OpenFX plug-ins of openfx-misc, openfx-io and CImg (openfx-misc) must be
in the plug-in path.
"""

from __future__ import annotations

import os
import sys
from typing import Any


def _generator_folder() -> str:
    """Returns the folder of this script, from NatronRenderer's command line.

    Returns:
        The folder.

    Raises:
        SystemExit: The command line does not name the script.
    """
    for option, value in zip(sys.argv, sys.argv[1:]):
        if option in ("-t", "--interpreter") and os.path.isfile(value):
            return os.path.dirname(os.path.abspath(value))
    raise SystemExit("run it as NatronRenderer -t <path to this script>")


sys.dont_write_bytecode = True
sys.path.insert(0, _generator_folder())
import tutorial_project  # noqa: E402  # pylint: disable=wrong-import-position

SETUP = os.path.join("comp", "_setup")
OUTPUT = os.path.join("comp", "comp-out")
SOURCES = os.path.join(SETUP, "sources")
PROJECT = "01_01_qua_v1.ntp"
FORMAT = "HD"
FRAME_RATE = 24.0
SOURCE = "[Project]/sources/paving.jpg"
RENDER = "[Project]/../comp-out/01_01_qua_v1.jpg"

READ = "Read paving (path relative to the project)"
WRITE = "Write (to a folder above the project)"
LIGHTNESS = "Lightness first: Multiply"
SATURATION = "Then saturation: Saturation"
ELEMENT = "New element"
UNPREMULT = "Unpremult before the grade"
ELEMENT_GRADE = "Grade the element"
PREMULT = "Premult after the grade"
MERGE = "Merge the element through A"
MATTE = "Matte"
BLUR = "Blur, no mask"
GRADE = "Grade, no mask"
KEYMIX = "KeyMix: mix once with the matte"
README = """\
Evaluating Script Structure: the Natron project
===============================================

This is the example project of the User Guide's page "Evaluating Script
Structure":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-evaluating-script-structure.html

Open comp/_setup/01_01_qua_v1.ntp in Natron 2.6 or later. The folders are
those of the page's example of paths relative to the project:

- comp/_setup/sources/paving.jpg is read as [Project]/sources/paving.jpg.
  It is a grey checkerboard that stands in for a photograph: replace it with
  your own image of the same name, or choose another file in the Read node.
- comp/comp-out/ is where the Write node renders,
  [Project]/../comp-out/01_01_qua_v1.jpg. It is empty.

Each node's label names the practice of the page that it shows.
"""


def make_source(app: Any) -> None:
    """Writes sources/paving.jpg, then removes the nodes that made it.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created or set, or the file is missing.
    """
    paving = tutorial_project.create(
        app,
        "net.sf.openfx.CheckerBoardPlugin",
        None,
        "",
        0,
        0,
        {
            "boxSize": 120.0,
            "color0": (0.30, 0.29, 0.27, 1.0),
            "color1": (0.42, 0.40, 0.37, 1.0),
            "color2": (0.36, 0.35, 0.33, 1.0),
            "color3": (0.25, 0.24, 0.23, 1.0),
            "lineColor": (0.08, 0.08, 0.08, 1.0),
            "lineWidth": 6.0,
            "centerlineWidth": 0.0,
        },
    )
    write = tutorial_project.create(
        app,
        "fr.inria.built-in.Write",
        None,
        "",
        0,
        100,
        {"filename": SOURCE, "outputComponents": "RGB", "quality": 90},
    )
    tutorial_project.connect(write, "Source", paving)
    app.render(write, 1, 1)
    write.destroy()
    paving.destroy()
    if not os.path.isfile(os.path.join(SOURCES, "paving.jpg")):
        raise SystemExit("sources/paving.jpg was not written")


def build(app: Any) -> None:
    """Builds the example graph.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(
        app, None, "Node graph housekeeping", -150, -100, 900, 1150
    )
    read = create(
        app, "fr.inria.built-in.Read", None, READ, 0, 0, {"filename": SOURCE}
    )
    lightness = create(
        app,
        "net.sf.openfx.MultiplyPlugin",
        None,
        LIGHTNESS,
        0,
        150,
        {"value": (1.2, 1.2, 1.2, 1.0)},
    )
    connect(lightness, "Source", read)
    saturation = create(
        app,
        "net.sf.openfx.SaturationPlugin",
        None,
        SATURATION,
        0,
        250,
        {"saturation": 0.8},
    )
    connect(saturation, "Source", lightness)

    element = create(
        app,
        "net.sf.openfx.Radial",
        None,
        ELEMENT,
        350,
        0,
        {
            "bottomLeft": (760.0, 340.0),
            "size": (400.0, 400.0),
            "softness": 0.3,
            "color1": (0.9, 0.6, 0.2, 1.0),
        },
    )
    unpremult = create(
        app, "net.sf.openfx.Unpremult", None, UNPREMULT, 350, 120
    )
    connect(unpremult, "Source", element)
    element_grade = create(
        app,
        "net.sf.openfx.GradePlugin",
        None,
        ELEMENT_GRADE,
        350,
        220,
        {"gamma": (1.2, 1.2, 1.2, 1.0)},
    )
    connect(element_grade, "Source", unpremult)
    premult = create(app, "net.sf.openfx.Premult", None, PREMULT, 350, 320)
    connect(premult, "Source", element_grade)
    merge = create(app, "net.sf.openfx.MergePlugin", None, MERGE, 0, 420)
    connect(merge, "B", saturation)
    connect(merge, "A", premult)

    matte = create(
        app,
        "net.sf.openfx.Radial",
        None,
        MATTE,
        550,
        420,
        {
            "bottomLeft": (0.0, 0.0),
            "size": (960.0, 1080.0),
            "softness": 0.5,
        },
    )
    blur = create(
        app, "net.sf.cimg.CImgBlur", None, BLUR, 300, 520, {"size": (8.0, 8.0)}
    )
    connect(blur, "Source", merge)
    grade = create(
        app,
        "net.sf.openfx.GradePlugin",
        None,
        GRADE,
        300,
        620,
        {"multiply": (0.8, 0.9, 1.1, 1.0)},
    )
    connect(grade, "Source", blur)
    keymix = create(app, "net.sf.openfx.KeyMix", None, KEYMIX, 0, 720)
    connect(keymix, "B", merge)
    connect(keymix, "A", grade)
    connect(keymix, "Mask", matte)
    write = create(
        app,
        "fr.inria.built-in.Write",
        None,
        WRITE,
        0,
        870,
        {"filename": RENDER, "outputComponents": "RGB"},
    )
    connect(write, "Source", keymix)


def check(app: Any, path: str) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, or a node lost its settings.
    """
    loaded = tutorial_project.load_project(
        app,
        path,
        FORMAT,
        labels=[
            READ,
            WRITE,
            LIGHTNESS,
            SATURATION,
            ELEMENT,
            UNPREMULT,
            ELEMENT_GRADE,
            PREMULT,
            MERGE,
            MATTE,
            BLUR,
            GRADE,
            KEYMIX,
        ],
    )
    for label, filename in ((READ, SOURCE), (WRITE, RENDER)):
        node = tutorial_project.node_by_label(loaded, label)
        got = tutorial_project.param(node, "filename").getValue()
        if got != filename:
            raise SystemExit("%s: %s reads or writes %s" % (path, label, got))
    frame_rate = loaded.getProjectParam("frameRate")
    if frame_rate is None or frame_rate.getValue() != FRAME_RATE:
        raise SystemExit("%s: the frame rate is not %s" % (path, FRAME_RATE))


def main() -> None:
    """Makes the folders and the source, builds the project and checks it."""
    tutorial_project.write_text("README.txt", README)
    for folder in (OUTPUT, SOURCES):
        os.makedirs(folder, exist_ok=True)
    app = tutorial_project.natron_app()
    target = os.path.join(os.getcwd(), SETUP, PROJECT)
    had_backup = tutorial_project.start_project(app, target)
    # the format and the frame rate first, before any node
    tutorial_project.set_format(app, FORMAT)
    frame_rate = app.getProjectParam("frameRate")
    if frame_rate is None:
        raise SystemExit("the project has no frameRate parameter")
    frame_rate.set(FRAME_RATE)
    make_source(app)
    build(app)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
