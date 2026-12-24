"""Makes the Natron project of the HSVTool tutorial (tutorials-hsvtool.rst).

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_hsvtool-tutorial.py </dev/null

It saves hsvtool-tutorial.ntp there, in Natron's default (binary) format,
with one Backdrop per section of the page, and a README.txt:

- "Color replacement": an HSVTool whose Src Color is a pixel picked on the
  source and whose Dst Color is blue; picking the Src Color sets the ranges
  and their rolloffs, as the page says.
- "Using HSVTool as a keyer": a ChromaKeyer with the settings of the page's
  screenshot, an HSVTool keyer (Output Alpha min(all)) with those of its
  screenshot, the two HSVTool nodes that compare the Hue and
  min(Hue,Saturation) settings of Output Alpha, and the ColorLookup that the
  page's last screenshot puts after the Hue one to refine its matte.

The page's photographs have no published origin, so the project holds no
image: a ColorWheel stands in for the photograph, and a Constant of the key
colour with a Radial over it stands in for the green-screen plate. The
README.txt says to replace them with a Read node of the reader's footage.

The OpenFX plug-ins of openfx-misc must be in the plug-in path.
"""

from __future__ import annotations

import colorsys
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

NAME = "hsvtool-tutorial"
FORMAT = "HD"
README = """\
HSVTool tutorial: the Natron project
====================================

This is the project of the User Guide's tutorial "HSVTool":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-hsvtool.html

Open hsvtool-tutorial.ntp in Natron 2.6 or later. Its Backdrops are the
sections of the page.

The project holds no image: the photographs of the page are not included.
Nodes stand in for them:

- "Source (stand-in for the photograph)", a ColorWheel, in "Color
  replacement";
- "Green screen color", "Subject" and "Green screen (stand-in for the
  plate)", a Constant, a Radial and a Merge, in "Using HSVTool as a keyer".

To follow the tutorial on your own footage, put it next to the project, add
a Read node of it (choose "Relative to: Project" in the file dialog),
connect it in place of the stand-in, and pick the Src Color and the Key
Color again on your image.
"""

# Color replacement: the picked pixel (an orange of the colour wheel) and the
# blue that replaces it.
REPLACE_SRC = (0.8, 0.4, 0.05)
REPLACE_DST = (0.05, 0.2, 0.8)
# The green screen of the keyer section: the Src Color of the page's HSVTool
# screenshot (hsvtool_11.png), also the colour of the stand-in plate.
SCREEN = (0.01634, 0.18440, 0.03381)
SKIN = (0.6, 0.35, 0.25, 1.0)
# The ChromaKeyer of the page's screenshot (hsvtool_09.png).
CHROMAKEYER = {
    "keyColor": (0.014911, 0.17138, 0.030802),
    "acceptanceAngle": 120.0,
    "suppressionAngle": 42.6,
    "keyLift": 0.0,
    "keyGain": 0.519,
    "show": "premultiplied",
}
# The HSVTool keyer of the page's screenshot (hsvtool_11.png): picking the Src
# Color sets the ranges, and also a Brightness Adjustment (towards the black
# Dst Color), which the screenshot shows at 0; then the saturation and
# brightness rolloffs were widened.
HSV_KEYER = {
    "srcColor": SCREEN,
    "brightnessAdjustment": 0.0,
    "saturationRangeRolloff": 0.265,
    "brightnessRangeRolloff": 0.939,
}

COLOR_WHEEL = "Source (stand-in for the photograph)"
REPLACEMENT = "HSVTool (color replacement)"
PLATE = "Green screen (stand-in for the plate)"
CHROMA = "ChromaKeyer"
KEYER = "HSVTool (keyer, min(all))"
KEY_HUE = "HSVTool OutputAlpha: Hue"
KEY_HUE_SAT = "HSVTool OutputAlpha: min(Hue, Saturation)"
LOOKUP = "ColorLookup (refine the matte)"
KEYERS = ((KEYER, "min"), (KEY_HUE, "hue"), (KEY_HUE_SAT, "minhuesaturation"))


def build(app: Any) -> None:
    """Builds the graphs of the page's sections.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect

    tutorial_project.section(
        app, None, "Color replacement", -100, -100, 400, 450
    )
    wheel = create(app, "net.sf.openfx.ColorWheel", None, COLOR_WHEEL, 0, 0)
    replace = create(
        app,
        "net.sf.openfx.HSVToolPlugin",
        None,
        REPLACEMENT,
        0,
        200,
        {"srcColor": REPLACE_SRC, "dstColor": REPLACE_DST},
    )
    connect(replace, "Source", wheel)

    tutorial_project.section(
        app, None, "Using HSVTool as a keyer", 400, -100, 1000, 800
    )
    screen = create(
        app,
        "net.sf.openfx.ConstantPlugin",
        None,
        "Green screen color",
        500,
        0,
        {"color": SCREEN + (1.0,)},
    )
    subject = create(
        app,
        "net.sf.openfx.Radial",
        None,
        "Subject",
        700,
        0,
        {
            "bottomLeft": (660.0, 140.0),
            "size": (600.0, 800.0),
            "softness": 0.05,
            "color1": SKIN,
        },
    )
    plate = create(app, "net.sf.openfx.MergePlugin", None, PLATE, 600, 150)
    connect(plate, "B", screen)
    connect(plate, "A", subject)
    chroma = create(
        app,
        "net.sf.openfx.ChromaKeyerPlugin",
        None,
        CHROMA,
        500,
        350,
        CHROMAKEYER,
    )
    connect(chroma, "Source", plate)
    for (label, output_alpha), x in zip(KEYERS, (750, 1000, 1250)):
        key = create(
            app,
            "net.sf.openfx.HSVToolPlugin",
            None,
            label,
            x,
            350,
            dict(HSV_KEYER, outputAlpha=output_alpha),
        )
        connect(key, "Source", plate)
        if label == KEY_HUE:
            lookup = create(
                app, "net.sf.openfx.ColorLookupPlugin", None, LOOKUP, x, 500
            )
            connect(lookup, "Source", key)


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
        labels=[COLOR_WHEEL, REPLACEMENT, PLATE, CHROMA, LOOKUP]
        + [label for label, _ in KEYERS],
    )
    # Picking the Src Color centres the Hue Range on its hue (the default
    # range is 0 to 360).
    hue = colorsys.rgb_to_hsv(*REPLACE_SRC)[0] * 360
    replace = tutorial_project.node_by_label(loaded, REPLACEMENT)
    hue_range = tutorial_project.param(replace, "hueRange")
    got = (hue_range.getValue(0), hue_range.getValue(1))
    if any(abs(v - hue) > 0.01 for v in got):
        raise SystemExit("%s: the Hue Range is %s, not %.2f" % (path, got, hue))
    for label, output_alpha in KEYERS:
        key = tutorial_project.node_by_label(loaded, label)
        got_alpha = tutorial_project.param(key, "outputAlpha").getValueID()
        if got_alpha != output_alpha:
            raise SystemExit(
                "%s: %s has Output Alpha %s" % (path, label, got_alpha)
            )
        for name in ("brightnessAdjustment", "saturationRangeRolloff"):
            got_value = tutorial_project.param(key, name).getValue()
            if abs(got_value - HSV_KEYER[name]) > 1e-6:
                raise SystemExit(
                    "%s: %s.%s is %s" % (path, label, name, got_value)
                )


def main() -> None:
    """Builds the project, saves it in the current folder and checks it."""
    tutorial_project.write_text("README.txt", README)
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
