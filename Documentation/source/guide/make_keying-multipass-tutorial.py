"""Makes the Natron project of tutorials-keying-multipass.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_keying-multipass-tutorial.py </dev/null

It saves keying-multipass-tutorial.ntp there, in Natron's default (binary)
format, with the node graph of the page's example, and a README.txt and
footage/README.txt: Read1 (the photograph), DenoiseSharpen1, then
ChromaKeyer1, ChromaKeyer2 and ChromaKeyer3 in a chain, with the Key Color,
Acceptance Angle and Key Gain of the page's table, Key Lift 0, Output Mode
Intermediate, and Source Alpha Ignore in the first one and Add to Inside
Mask in the others; then Shuffle1, which takes the colour channels from
Read1 (its B input) and the alpha from ChromaKeyer3 (its A input), and
Premult1, merged over a gray background as in the page's figure.

DenoiseSharpen1 keeps its default settings: its noise levels are analyzed
on the reader's image (Analyze Noise Levels), as the README.txt says.

The photograph of the page (CC BY 2.0) is not included: Read1 reads
footage/Girl_in_front_of_a_green_background.jpg, and footage/README.txt
says where to download it. The project loads without it.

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

NAME = "keying-multipass-tutorial"
FORMAT = "HD"
PHOTO = "footage/Girl_in_front_of_a_green_background.jpg"
README = """\
Multipass keying: the Natron project
====================================

This is the project of the User Guide's tutorial "Multipass Keying":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-keying-multipass.html

Open keying-multipass-tutorial.ntp in Natron 2.6 or later. It holds the
node graph of the page's example: Read1, DenoiseSharpen1, ChromaKeyer1 to
ChromaKeyer3 with the settings of the page's tables, Shuffle1 and Premult1,
merged over a gray background.

The photograph of the page is not included: put it in the footage/ folder
first (footage/README.txt says where to download it). Read1 reads
footage/Girl_in_front_of_a_green_background.jpg.

Then analyze the noise of the image in DenoiseSharpen1: place its Analysis
rectangle on a plain area of the screen and press Analyze Noise Levels.
With another image, pick the Key Color of each ChromaKeyer again.
"""
FOOTAGE_README = """\
The footage of the multipass keying tutorial
============================================

Read1 reads Girl_in_front_of_a_green_background.jpg in this folder. It is
the photograph of the page, "Girl in front of a green background" by
PictureYouth, licensed under CC BY 2.0
(https://creativecommons.org/licenses/by/2.0/). Download it from its
Wikimedia Commons page:
https://commons.wikimedia.org/wiki/File:Girl_in_front_of_a_green_background.jpg
and save it here as Girl_in_front_of_a_green_background.jpg.

To practise on more footage, Hollywood Camera Work offers free green screen
plates on its page
https://www.hollywoodcamerawork.com/green-screen-plates.html
(follow their terms, given on that page). Download them from there, put
them in this folder, and point Read1 at them.
"""

READ = "Read1"
# The photograph is not there yet: the File Colorspace of Read1 is set.
SRGB = ("sRGB D65", "sRGB")
DENOISE = "DenoiseSharpen1"
SHUFFLE = "Shuffle1"
PREMULT = "Premult1"
BACKGROUND = "Gray background"
OVER = "Merge (over the gray background)"
GRAY = (0.18, 0.18, 0.18, 1.0)
# The keyers of the page's tables: label, Key Color, Acceptance Angle, Key
# Gain, Source Alpha.
KEYERS = (
    ("ChromaKeyer1", (0.08, 0.65, 0.14), 70.0, 0.5, "ignore"),
    ("ChromaKeyer2", (0.01, 0.45, 0.07), 120.0, 0.6, "insidemask"),
    ("ChromaKeyer3", (0.11, 0.79, 0.18), 120.0, 0.8, "insidemask"),
)
# Shuffle1: the colours of Read1 (B), the alpha of ChromaKeyer3 (A).
COLOUR = "uk.co.thefoundry.OfxImagePlaneColour"
SHUFFLE_SETTINGS = {
    "outputR": "B.%s.R" % COLOUR,
    "outputG": "B.%s.G" % COLOUR,
    "outputB": "B.%s.B" % COLOUR,
    "outputA": "A.%s.A" % COLOUR,
}


def keyer_settings(
    key_color: tuple[float, float, float],
    angle: float,
    gain: float,
    source_alpha: str,
) -> dict[str, Any]:
    """Returns the settings of a ChromaKeyer of the chain.

    Args:
        key_color: The Key Color.
        angle: The Acceptance Angle.
        gain: The Key Gain.
        source_alpha: The option ID of Source Alpha.

    Returns:
        The settings, as set_params takes them.
    """
    return {
        "keyColor": key_color,
        "acceptanceAngle": angle,
        "keyGain": gain,
        "keyLift": 0.0,
        "show": "intermediate",
        "sourceAlphaHandling": source_alpha,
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
    previous = create(
        app, "net.sf.openfx.DenoiseSharpen", "DenoiseSharpen1", DENOISE, 0, 150
    )
    connect(previous, "Source", read)
    for i, (label, *settings) in enumerate(KEYERS):
        keyer = create(
            app,
            "net.sf.openfx.ChromaKeyerPlugin",
            label,
            label,
            0,
            300 + 150 * i,
            keyer_settings(*settings),
        )
        connect(keyer, "Source", previous)
        previous = keyer
    shuffle = create(
        app,
        "net.sf.openfx.ShufflePlugin",
        "Shuffle1",
        SHUFFLE,
        250,
        750,
    )
    connect(shuffle, "B", read)
    connect(shuffle, "A", previous)
    # the A options of Shuffle exist once its A input is connected
    tutorial_project.set_params(shuffle, SHUFFLE_SETTINGS)
    premult = create(
        app, "net.sf.openfx.Premult", "Premult1", PREMULT, 250, 900
    )
    connect(premult, "Source", shuffle)
    gray = create(
        app,
        "net.sf.openfx.ConstantPlugin",
        None,
        BACKGROUND,
        500,
        900,
        {"color": GRAY},
    )
    over = create(app, "net.sf.openfx.MergePlugin", None, OVER, 250, 1050)
    connect(over, "A", premult)
    connect(over, "B", gray)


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
        labels=[READ, DENOISE, SHUFFLE, PREMULT, OVER]
        + [label for label, *_ in KEYERS],
    )
    tutorial_project.check_params(
        loaded, path, READ, {"filename": "[Project]/" + PHOTO}
    )
    tutorial_project.check_colorspace(loaded, path, READ, SRGB)
    for label, *settings in KEYERS:
        tutorial_project.check_params(
            loaded, path, label, keyer_settings(*settings)
        )
    tutorial_project.check_params(loaded, path, SHUFFLE, SHUFFLE_SETTINGS)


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
