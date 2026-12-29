"""Makes the Natron project of tutorials-keying-despill.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_keying-despill-tutorial.py </dev/null

It saves keying-despill-tutorial.ntp there, in Natron's default (binary)
format, with one Backdrop per section of the page, and a README.txt and
footage/README.txt:

- "The three despill nodes side by side": Read1 (the green screen plate)
  and Despill1, with Spillmap to Alpha checked, and ColorSuppress1 (Green 1,
  Output Alpha), which the page's introduction describes. The two other
  despill nodes of the page, lp_ChillSpill and DespillMadness, are
  community PyPlugs that Natron doesn't bundle, so the project leaves them
  out; the README.txt says where to get them.
- "Turning the spill map into a matte": ColorLookup1 (an alpha curve
  through (0, 0), (0.03, 0), (0.17, 1) and (1, 1), Clamp Black and Clamp
  White on) and Invert1 (only its A channel checked).
- "Building the composite": ErodeBlur1 (Size 1, Blur 1), Merge1 (copy, only
  the A output channel, Despill1 on B and ErodeBlur1 on A), Premult1, and
  Merge2 (over) on Read2 (the background plate) blurred by Blur1 (Size 12).

The two Tears of Steel plates of the page (CC BY 3.0) are not included:
Read1 and Read2 read footage/04_5k_00200.exr and footage/01_1a_00819.exr,
and footage/README.txt says where to download them. The project loads
without them.

The OpenFX plug-ins of openfx-misc and the CImg plug-ins must be in the
plug-in path.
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

NAME = "keying-despill-tutorial"
FORMAT = "HD"
PLATE = "footage/04_5k_00200.exr"
BACKGROUND = "footage/01_1a_00819.exr"
README = """\
Green screen despilling tips: the Natron project
================================================

This is the project of the User Guide's tutorial "Green Screen Despilling
Tips":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-keying-despill.html

Open keying-despill-tutorial.ntp in Natron 2.6 or later. Its Backdrops are
the sections of the page.

The two Tears of Steel plates of the page are not included: put them in the
footage/ folder first (footage/README.txt says where to download them).
Read1 reads the green screen plate, footage/04_5k_00200.exr, and Read2 the
background plate, footage/01_1a_00819.exr.

The page also compares Despill with two community PyPlugs, lp_ChillSpill
and DespillMadness, which Natron does not bundle. To add them, install the
natron-plugins collection (https://github.com/NatronGitHub/natron-plugins),
connect them to Read1 and turn on "shuffle spillmatte to alpha" in
lp_ChillSpill and "output spill matte in alpha" in DespillMadness.
"""
FOOTAGE_README = """\
The footage of the despilling tutorial
======================================

Read1 and Read2 read two frames of the open movie Tears of Steel, (CC)
Blender Foundation | mango.blender.org, licensed under CC BY 3.0
(https://creativecommons.org/licenses/by/3.0/): the green screen plate
04_5k, frame 200, and the background plate 01_1a, frame 819, in linear HD
OpenEXR. Download them from the folders of the Xiph.org mirror:

- 04_5k_00200.exr from
  https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/04_5k/linear_hd/
- 01_1a_00819.exr from
  https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/01_1a/linear_hd/

and save them here with these names.
"""

SIDE_BY_SIDE = "The three despill nodes side by side"
MATTE = "Turning the spill map into a matte"
COMPOSITE = "Building the composite"
READ = "Read1"
READ_BACKGROUND = "Read2"
DESPILL = "Despill1"
SUPPRESS = "ColorSuppress1"
LOOKUP = "ColorLookup1"
INVERT = "Invert1"
ERODE = "ErodeBlur1"
COPY = "Merge1"
PREMULT = "Premult1"
BLUR = "Blur1"
OVER = "Merge2"
DESPILL_SETTINGS = {"screenType": "green", "outputSpillMap": True}
SUPPRESS_SETTINGS = {"greenSuppress": 1.0, "outputMode": "alpha"}
LOOKUP_SETTINGS = {"clampBlack": True, "clampWhite": True}
# The alpha curve of ColorLookup1, the curve 4 of its lookupTable.
ALPHA_CURVE = 4
ALPHA_POINTS = ((0.0, 0.0), (0.03, 0.0), (0.17, 1.0), (1.0, 1.0))
INVERT_SETTINGS = {
    "NatronOfxParamProcessR": False,
    "NatronOfxParamProcessG": False,
    "NatronOfxParamProcessB": False,
    "NatronOfxParamProcessA": True,
}
ERODE_SETTINGS = {"size": 1.0, "blur": 1.0}
COPY_SETTINGS = {
    "operation": "copy",
    "OutputChannelsR": False,
    "OutputChannelsG": False,
    "OutputChannelsB": False,
    "OutputChannelsA": True,
}
BLUR_SETTINGS = {"size": 12.0}


def build(app: Any) -> None:
    """Builds the graphs of the page's sections.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect

    tutorial_project.section(app, None, SIDE_BY_SIDE, -100, -100, 600, 400)
    read = create(
        app,
        "fr.inria.built-in.Read",
        "Read1",
        READ,
        0,
        0,
        {"filename": "[Project]/" + PLATE},
    )
    despill = create(
        app,
        "net.sf.openfx.Despill",
        "Despill1",
        DESPILL,
        0,
        150,
        DESPILL_SETTINGS,
    )
    connect(despill, "Source", read)
    suppress = create(
        app,
        "net.sf.openfx.ColorSuppress",
        "ColorSuppress1",
        SUPPRESS,
        250,
        150,
        SUPPRESS_SETTINGS,
    )
    connect(suppress, "Source", read)

    tutorial_project.section(app, None, MATTE, -100, 350, 600, 350)
    lookup = create(
        app,
        "net.sf.openfx.ColorLookupPlugin",
        "ColorLookup1",
        LOOKUP,
        0,
        450,
        LOOKUP_SETTINGS,
    )
    tutorial_project.set_curve(lookup, "lookupTable", ALPHA_CURVE, ALPHA_POINTS)
    connect(lookup, "Source", despill)
    invert = create(
        app,
        "net.sf.openfx.Invert",
        "Invert1",
        INVERT,
        0,
        600,
        INVERT_SETTINGS,
    )
    connect(invert, "Source", lookup)

    tutorial_project.section(app, None, COMPOSITE, -100, 750, 900, 650)
    erode = create(
        app, "eu.cimg.ErodeBlur", "ErodeBlur1", ERODE, 0, 850, ERODE_SETTINGS
    )
    connect(erode, "Source", invert)
    copy = create(
        app,
        "net.sf.openfx.MergePlugin",
        "Merge1",
        COPY,
        -50,
        1000,
        COPY_SETTINGS,
    )
    connect(copy, "B", despill)
    connect(copy, "A", erode)
    premult = create(
        app, "net.sf.openfx.Premult", "Premult1", PREMULT, -50, 1150
    )
    connect(premult, "Source", copy)
    background = create(
        app,
        "fr.inria.built-in.Read",
        "Read2",
        READ_BACKGROUND,
        500,
        850,
        {"filename": "[Project]/" + BACKGROUND},
    )
    blur = create(
        app, "net.sf.cimg.CImgBlur", "Blur1", BLUR, 500, 1000, BLUR_SETTINGS
    )
    connect(blur, "Source", background)
    over = create(app, "net.sf.openfx.MergePlugin", "Merge2", OVER, 250, 1300)
    connect(over, "A", premult)
    connect(over, "B", blur)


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
            READ_BACKGROUND,
            DESPILL,
            SUPPRESS,
            LOOKUP,
            INVERT,
            ERODE,
            COPY,
            PREMULT,
            BLUR,
            OVER,
        ],
    )
    for label, values in (
        (READ, {"filename": "[Project]/" + PLATE}),
        (READ_BACKGROUND, {"filename": "[Project]/" + BACKGROUND}),
        (DESPILL, DESPILL_SETTINGS),
        (SUPPRESS, SUPPRESS_SETTINGS),
        (LOOKUP, LOOKUP_SETTINGS),
        (INVERT, INVERT_SETTINGS),
        (ERODE, ERODE_SETTINGS),
        (COPY, COPY_SETTINGS),
        (BLUR, BLUR_SETTINGS),
    ):
        tutorial_project.check_params(loaded, path, label, values)
    tutorial_project.check_curve(
        loaded, path, LOOKUP, "lookupTable", ALPHA_CURVE, ALPHA_POINTS
    )


def main() -> None:
    """Builds the project, saves it in the current folder and checks it."""
    tutorial_project.write_text("README.txt", README)
    os.makedirs("footage", exist_ok=True)
    tutorial_project.write_text(
        os.path.join("footage", "README.txt"), FOOTAGE_README
    )
    app = tutorial_project.natron_app()
    target = os.path.join(os.getcwd(), NAME + ".ntp")
    had_backup = tutorial_project.start_project(app, target)
    tutorial_project.set_format(app, FORMAT)
    build(app)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
