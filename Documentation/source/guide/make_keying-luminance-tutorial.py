"""Makes the Natron project of tutorials-keying-luminance.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_keying-luminance-tutorial.py </dev/null

It saves keying-luminance-tutorial.ntp there, in Natron's default (binary)
format, with one Backdrop per section of the page that has a node graph,
and a README.txt:

- "Replacing a sky": the page's graph, Keyer1 (Luminance, Invert), Grade1
  (on the alpha only: Black Point 0.5, White Point 0.75, Clamp White),
  ErodeBlur1 (Size 1, Blur 0.5), Premult1 and Merge1 (over), with the new
  sky on its B input: a blue Ramp with SeNoise clouds merged over it with
  the screen operation. The page's images are made in Natron from
  generators, and so is the plate here: a pale sky (a Ramp) over a dark,
  textured landscape (two Radial hills and a SeNoise on an opaque black
  Constant), whose alpha after Keyer1 is below 0.4 in the sky and above
  0.85 on the landscape, as the page says.
- "Recoloring a white garment": a plate made from Rectangles (a white shirt
  on a dark figure, a white window on a gray wall), Keyer2 (Luminance),
  Grade2 (the same crush of the alpha), the garbage matte Roto1 (a
  rectangle around the shirt) merged with the mask operation (Merge2), and
  Grade3, masked by Merge2, whose Gain darkens the shirt.

The OpenFX plug-ins of openfx-misc must be in the plug-in path.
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

NAME = "keying-luminance-tutorial"
FORMAT = "HD"
README = """\
Pulling a matte without a green screen: the Natron project
==========================================================

This is the project of the User Guide's tutorial "Pulling a matte without a
green screen":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-keying-luminance.html

Open keying-luminance-tutorial.ntp in Natron 2.6 or later. Its Backdrops are
the sections of the page that have a node graph: "Replacing a sky" and
"Recoloring a white garment".

The plates are made in Natron, from generators: "Plate (landscape)" and
"Plate (white shirt)" stand in for the Read nodes of the page. To follow the
tutorial on your own footage, add a Read node of it (choose "Relative to:
Project" in the file dialog), connect it in place of the plate, and set the
Black Point and White Point of the Grade nodes again for your image.
"""

SKY_SECTION = "Replacing a sky"
SHIRT_SECTION = "Recoloring a white garment"
SKY_PLATE = "Plate (landscape)"
KEYER1 = "Keyer1"
GRADE1 = "Grade1"
ERODE = "ErodeBlur1"
PREMULT = "Premult1"
MERGE1 = "Merge1"
NEW_SKY = "New sky"
SHIRT_PLATE = "Plate (white shirt)"
KEYER2 = "Keyer2"
GRADE2 = "Grade2"
ROTO = "Roto1"
MERGE2 = "Merge2"
GRADE3 = "Grade3"

# The plate of the sky section: a pale sky, luminance above 0.6 (alpha below
# 0.4 after the inverted Keyer), over a dark landscape, a noise between 0 and
# LAND, luminance below 0.15 (alpha above 0.85).
SKY_TOP = (0.75, 0.82, 0.92, 1.0)
SKY_HORIZON = (0.92, 0.93, 0.94, 1.0)
LAND = (0.08, 0.12, 0.05, 1.0)
HILLS = (
    {"bottomLeft": (-400.0, -500.0), "size": (1700.0, 1000.0)},
    {"bottomLeft": (900.0, -650.0), "size": (1600.0, 1100.0)},
)
# The new sky: a blue Ramp and SeNoise clouds, merged with screen.
NEW_SKY_TOP = (0.10, 0.25, 0.65, 1.0)
NEW_SKY_HORIZON = (0.45, 0.62, 0.85, 1.0)
CLOUDS = {"noiseSize": (500.0, 250.0), "gamma": 1.5}
# The crush of the alpha in Grade1 and Grade2.
ALPHA_ONLY = {
    "NatronOfxParamProcessR": False,
    "NatronOfxParamProcessG": False,
    "NatronOfxParamProcessB": False,
    "NatronOfxParamProcessA": True,
}
CRUSH = dict(ALPHA_ONLY, blackPoint=0.5, whitePoint=0.75, clampWhite=True)
KEYER1_SETTINGS = {"mode": "luminance", "invert": True}
KEYER2_SETTINGS = {"mode": "luminance", "invert": False}
ERODE_SETTINGS = {"size": 1.0, "blur": 0.5}
# The plate of the garment section: shapes on a gray wall.
WALL = (0.2, 0.18, 0.16, 1.0)
SHAPES = (
    ("Figure", (760.0, 0.0), (400.0, 760.0), (0.08, 0.06, 0.05, 1.0)),
    ("Shirt", (800.0, 300.0), (320.0, 340.0), (0.85, 0.85, 0.83, 1.0)),
    ("Window", (1400.0, 550.0), (300.0, 350.0), (0.95, 0.96, 0.98, 1.0)),
)
# The garbage matte around the shirt: a square of Roto1, by its top-left
# corner and its size, as Roto.createRectangle takes it (x 720 to 1200, y 230
# to 710).
GARBAGE = (720.0, 710.0, 480.0)
GRADE3_SETTINGS = {"white": 0.15}


def build_sky(app: Any) -> None:
    """Builds the graph of "Replacing a sky".

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, SKY_SECTION, -650, -400, 1500, 1350)
    sky = create(
        app,
        "net.sf.openfx.Ramp",
        "PaleSky",
        "Pale sky",
        -500,
        -300,
        {
            "point0": (960.0, 400.0),
            "point1": (960.0, 1080.0),
            "color0": SKY_HORIZON,
            "color1": SKY_TOP,
        },
    )
    # SeNoise adds the noise to its Source: on an opaque black Constant, the
    # texture is opaque (without a Source, its alpha would be the noise).
    base = create(
        app,
        "net.sf.openfx.ConstantPlugin",
        "LandscapeBase",
        "Landscape base",
        -300,
        -400,
        {"color": (0.0, 0.0, 0.0, 1.0)},
    )
    noise = create(
        app,
        "net.sf.openfx.SeNoise",
        "LandscapeTexture",
        "Landscape texture",
        -300,
        -300,
        {"noiseSize": (40.0, 40.0)},
    )
    connect(noise, "Source", base)
    # the noise is between 0 and 1: Gain makes it a dark green
    texture = create(
        app,
        "net.sf.openfx.GradePlugin",
        "LandscapeColour",
        "Landscape colour",
        -300,
        -200,
        {"white": LAND},
    )
    connect(texture, "Source", noise)
    hills = None
    for i, values in enumerate(HILLS):
        hill = create(
            app,
            "net.sf.openfx.Radial",
            "Hill%d" % (i + 1),
            "Hill %d" % (i + 1),
            -100 + 150 * i,
            -300,
            dict(values, softness=0.0),
        )
        if hills is not None:
            connect(hill, "Source", hills)
        hills = hill
    landscape = create(
        app,
        "net.sf.openfx.MergePlugin",
        "Landscape",
        "Landscape",
        -200,
        -100,
        {"operation": "mask"},
    )
    connect(landscape, "B", texture)
    connect(landscape, "A", hills)
    plate = create(
        app, "net.sf.openfx.MergePlugin", "PlateLandscape", SKY_PLATE, -400, 0
    )
    connect(plate, "B", sky)
    connect(plate, "A", landscape)

    keyer = create(
        app,
        "net.sf.openfx.KeyerPlugin",
        "Keyer1",
        KEYER1,
        -400,
        150,
        KEYER1_SETTINGS,
    )
    connect(keyer, "Source", plate)
    grade = create(
        app, "net.sf.openfx.GradePlugin", "Grade1", GRADE1, -400, 300, CRUSH
    )
    connect(grade, "Source", keyer)
    erode = create(
        app,
        "eu.cimg.ErodeBlur",
        "ErodeBlur1",
        ERODE,
        -400,
        450,
        ERODE_SETTINGS,
    )
    connect(erode, "Source", grade)
    premult = create(
        app, "net.sf.openfx.Premult", "Premult1", PREMULT, -400, 600
    )
    connect(premult, "Source", erode)

    ramp = create(
        app,
        "net.sf.openfx.Ramp",
        "NewSkyGradient",
        "New sky gradient",
        300,
        300,
        {
            "point0": (960.0, 400.0),
            "point1": (960.0, 1080.0),
            "color0": NEW_SKY_HORIZON,
            "color1": NEW_SKY_TOP,
        },
    )
    clouds = create(
        app, "net.sf.openfx.SeNoise", "Clouds", "Clouds", 500, 300, CLOUDS
    )
    new_sky = create(
        app,
        "net.sf.openfx.MergePlugin",
        "NewSky",
        NEW_SKY,
        400,
        450,
        {"operation": "screen"},
    )
    connect(new_sky, "B", ramp)
    connect(new_sky, "A", clouds)
    merge = create(app, "net.sf.openfx.MergePlugin", "Merge1", MERGE1, 0, 750)
    connect(merge, "A", premult)
    connect(merge, "B", new_sky)


def build_shirt(app: Any) -> None:
    """Builds the graph of "Recoloring a white garment".

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, SHIRT_SECTION, 950, -400, 1100, 1350)
    previous = create(
        app,
        "net.sf.openfx.ConstantPlugin",
        "Wall",
        "Wall",
        1050,
        -300,
        {"color": WALL},
    )
    for i, (label, bottom_left, size, color) in enumerate(SHAPES):
        shape = create(
            app,
            "net.sf.openfx.Rectangle",
            label,
            label,
            1050,
            -220 + 80 * i,
            {"bottomLeft": bottom_left, "size": size, "color1": color},
        )
        connect(shape, "Source", previous)
        previous = shape
    plate = create(
        app, "net.sf.openfx.NoOpPlugin", "PlateShirt", SHIRT_PLATE, 1050, 50
    )
    connect(plate, "Source", previous)
    keyer = create(
        app,
        "net.sf.openfx.KeyerPlugin",
        "Keyer2",
        KEYER2,
        1050,
        150,
        KEYER2_SETTINGS,
    )
    connect(keyer, "Source", plate)
    grade = create(
        app, "net.sf.openfx.GradePlugin", "Grade2", GRADE2, 1050, 300, CRUSH
    )
    connect(grade, "Source", keyer)
    roto = create(app, "fr.inria.built-in.Roto", "Roto1", ROTO, 1300, 300)
    x, y, size = GARBAGE
    roto.getRotoContext().createRectangle(x, y, size, 1)
    mask = create(
        app,
        "net.sf.openfx.MergePlugin",
        "Merge2",
        MERGE2,
        1150,
        450,
        {"operation": "mask"},
    )
    connect(mask, "B", grade)
    connect(mask, "A", roto)
    recolor = create(
        app,
        "net.sf.openfx.GradePlugin",
        "Grade3",
        GRADE3,
        1500,
        600,
        GRADE3_SETTINGS,
    )
    connect(recolor, "Source", plate)
    connect(recolor, "Mask", mask)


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
            SKY_PLATE,
            KEYER1,
            GRADE1,
            ERODE,
            PREMULT,
            MERGE1,
            NEW_SKY,
            SHIRT_PLATE,
            KEYER2,
            GRADE2,
            ROTO,
            MERGE2,
            GRADE3,
        ],
    )
    for label, values in (
        (KEYER1, KEYER1_SETTINGS),
        (GRADE1, CRUSH),
        (ERODE, ERODE_SETTINGS),
        (KEYER2, KEYER2_SETTINGS),
        (GRADE2, CRUSH),
        (MERGE2, {"operation": "mask"}),
        (GRADE3, GRADE3_SETTINGS),
    ):
        tutorial_project.check_params(loaded, path, label, values)
    roto = tutorial_project.node_by_label(loaded, ROTO)
    if roto.getRotoContext().getBaseLayer() is None or not (
        roto.getRotoContext().getItemByName("Rectangle1")
    ):
        raise SystemExit("%s: %s has no garbage matte" % (path, ROTO))


def main() -> None:
    """Builds the project, saves it in the current folder and checks it."""
    tutorial_project.write_text("README.txt", README)
    app = tutorial_project.natron_app()
    target = os.path.join(os.getcwd(), NAME + ".ntp")
    had_backup = tutorial_project.start_project(app, target)
    tutorial_project.set_format(app, FORMAT)
    build_sky(app)
    build_shirt(app)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
