"""Makes the Natron project of tutorials-keying-huekeyer.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_keying-huekeyer-tutorial.py </dev/null

It saves keying-huekeyer-tutorial.ntp there, in Natron's default (binary)
format, with the node graph of the page's example, "a desaturated rose": the
chain Read1, HueCorrect1 (its sat curve through 0 and 1.3 at 0, 2 and 4.4
at 1, and 5.1 at 0), Blur1 (Size 12, Invert Mask), Glow1 (default settings)
and ColorCorrect1 (master Gamma 0.9, Gain 1.1, Offset -0.01), and HueKeyer1
(default settings), which takes its Source from Read1 and masks Blur1 and
Glow1. It also writes a README.txt, and footage/README.txt.

The rose photograph of the page (public domain) is not included: Read1
reads footage/rose.jpg, and footage/README.txt says where to download it.
The project loads without it.

The OpenFX plug-ins of openfx-misc and the CImg plug-ins must be in the
plug-in path, and the Glow PyPlug, which Natron bundles, in the PyPlug path.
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

NAME = "keying-huekeyer-tutorial"
FORMAT = "HD"
PHOTO = "footage/rose.jpg"
README = """\
Hue Keyer: the Natron project
=============================

This is the project of the User Guide's tutorial "Hue Keyer":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-keying-huekeyer.html

Open keying-huekeyer-tutorial.ntp in Natron 2.6 or later. It holds the node
graph of the page's example, "a desaturated rose": Read1, HueCorrect1,
Blur1, Glow1 and ColorCorrect1 in a chain, and HueKeyer1, whose mask limits
Blur1 and Glow1.

The photograph of the page is not included: put it in the footage/ folder
first (footage/README.txt says where to download it). Read1 reads
footage/rose.jpg.

For the page's final image, which only uses HueCorrect, disable Blur1,
Glow1 and ColorCorrect1 (select them and press D).
"""
FOOTAGE_README = """\
The footage of the Hue Keyer tutorial
=====================================

Read1 reads rose.jpg in this folder. It is the photograph of the page,
"Rose, Hot Pink" by Angelos @ Ottawa, dedicated to the public domain
(Public Domain Mark 1.0). Download it from its Wikimedia Commons page:
https://commons.wikimedia.org/wiki/File:Rose,_Hot_Pink_(52127660426).jpg
and save it here as rose.jpg.
"""

READ = "Read1"
# The photograph is not there yet: the File Colorspace of Read1 is set.
SRGB = ("sRGB D65", "sRGB")
HUECORRECT = "HueCorrect1"
BLUR = "Blur1"
GLOW = "Glow1"
COLORCORRECT = "ColorCorrect1"
HUEKEYER = "HueKeyer1"
# The sat curve of HueCorrect1, the curve 1 of its hue parameter (hue 1 is
# red, 2 yellow, 3 green, 4 cyan, 5 blue, 0 or 6 magenta).
SAT_CURVE = 1
SAT_POINTS = ((0.0, 0.0), (1.3, 0.0), (2.0, 1.0), (4.4, 1.0), (5.1, 0.0))
BLUR_SETTINGS = {"size": 12.0, "maskInvert": True}
COLORCORRECT_SETTINGS = {
    "MasterGamma": 0.9,
    "MasterGain": 1.1,
    "MasterOffset": -0.01,
}


def build(app: Any) -> None:
    """Builds the node graph of the page's example.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    read = create(
        app,
        "fr.inria.built-in.Read",
        "Read1",
        READ,
        0,
        0,
        {"filename": "[Project]/" + PHOTO},
    )
    tutorial_project.set_colorspace(read, SRGB)
    huecorrect = create(
        app, "net.sf.openfx.HueCorrect", "HueCorrect1", HUECORRECT, 0, 150
    )
    tutorial_project.set_curve(huecorrect, "hue", SAT_CURVE, SAT_POINTS)
    connect(huecorrect, "Source", read)
    blur = create(
        app, "net.sf.cimg.CImgBlur", "Blur1", BLUR, 0, 300, BLUR_SETTINGS
    )
    connect(blur, "Source", huecorrect)
    glow = create(app, "fr.inria.Glow", "Glow1", GLOW, 0, 450)
    # the Glow PyPlug's inputs are "1" (the image) and "mask"
    connect(glow, "1", blur)
    colorcorrect = create(
        app,
        "net.sf.openfx.ColorCorrectPlugin",
        "ColorCorrect1",
        COLORCORRECT,
        0,
        600,
        COLORCORRECT_SETTINGS,
    )
    connect(colorcorrect, "Source", glow)
    huekeyer = create(
        app, "net.sf.openfx.HueKeyer", "HueKeyer1", HUEKEYER, 300, 150
    )
    connect(huekeyer, "Source", read)
    connect(blur, "Mask", huekeyer)
    connect(glow, "mask", huekeyer)


def check(app: Any, path: str) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, a node lost its settings or a
            connection.
    """
    loaded = tutorial_project.load_project(
        app,
        path,
        FORMAT,
        labels=[READ, HUECORRECT, BLUR, GLOW, COLORCORRECT, HUEKEYER],
    )
    tutorial_project.check_params(
        loaded, path, READ, {"filename": "[Project]/" + PHOTO}
    )
    tutorial_project.check_colorspace(loaded, path, READ, SRGB)
    tutorial_project.check_curve(
        loaded, path, HUECORRECT, "hue", SAT_CURVE, SAT_POINTS
    )
    tutorial_project.check_params(loaded, path, BLUR, BLUR_SETTINGS)
    tutorial_project.check_params(
        loaded, path, COLORCORRECT, COLORCORRECT_SETTINGS
    )
    huekeyer = tutorial_project.node_by_label(loaded, HUEKEYER)
    for label in (BLUR, GLOW):
        node = tutorial_project.node_by_label(loaded, label)
        masks = [
            node.getInput(i)
            for i in range(node.getMaxInputCount())
            if node.getInputLabel(i).lower() == "mask"
        ]
        if (
            not masks
            or masks[0] is None
            or (masks[0].getScriptName() != huekeyer.getScriptName())
        ):
            raise SystemExit(
                "%s: %s is not masked by %s" % (path, label, HUEKEYER)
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
