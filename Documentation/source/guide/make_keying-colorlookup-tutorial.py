"""Makes the Natron project of tutorials-keying-colorlookup.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_keying-colorlookup-tutorial.py </dev/null

It saves keying-colorlookup-tutorial.ntp there, in Natron's default (binary)
format, with the node graph of the page's example: Read1 (the photograph),
ChromaKeyer1 (Key Color 0.15, 0.33, 0.10, Acceptance Angle 60, Output Mode
Intermediate), ColorLookup1 (an alpha curve through (0, 0), (0.45, 0),
(0.85, 1) and (1, 1), Clamp Black and Clamp White on) and Premult1, merged
over a gray background as in the page's last figure. It also writes a
README.txt, and footage/README.txt.

The photograph of the page (Peter Alsop, CC BY 4.0) is not included: Read1
reads footage/Peter_Alsop.jpg, and footage/README.txt says where to download
it. The project loads without it.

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

NAME = "keying-colorlookup-tutorial"
FORMAT = "HD"
PHOTO = "footage/Peter_Alsop.jpg"
README = """\
Refining a matte with ColorLookup: the Natron project
=====================================================

This is the project of the User Guide's tutorial "Refining a Matte with
ColorLookup":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-keying-colorlookup.html

Open keying-colorlookup-tutorial.ntp in Natron 2.6 or later. It holds the
node graph of the page's example: Read1, ChromaKeyer1, ColorLookup1 and
Premult1, merged over a gray background.

The photograph of the page is not included: put it in the footage/ folder
first (footage/README.txt says where to download it). Read1 reads
footage/Peter_Alsop.jpg. With another image, point Read1 at it and pick the
Key Color of ChromaKeyer1 again on its screen.
"""
FOOTAGE_README = """\
The footage of the ColorLookup tutorial
=======================================

Read1 reads Peter_Alsop.jpg in this folder. It is the photograph of the
page, "Peter Alsop" by Moose School Productions, licensed under CC BY 4.0
(https://creativecommons.org/licenses/by/4.0/). Download it from its
Wikimedia Commons page:
https://commons.wikimedia.org/wiki/File:Peter_Alsop.jpg
and save it here as Peter_Alsop.jpg.

To practise on more footage, Hollywood Camera Work offers free green screen
plates on its page
https://www.hollywoodcamerawork.com/green-screen-plates.html
(follow their terms, given on that page). Download them from there, put
them in this folder, and point Read1 at them.
"""

READ = "Read1"
# The photograph is not there yet: the File Colorspace of Read1 is set.
SRGB = ("sRGB D65", "sRGB")
KEYER = "ChromaKeyer1"
LOOKUP = "ColorLookup1"
PREMULT = "Premult1"
BACKGROUND = "Gray background"
OVER = "Merge (over the gray background)"
CHROMAKEYER = {
    "keyColor": (0.15, 0.33, 0.10),
    "acceptanceAngle": 60.0,
    "show": "intermediate",
}
# The alpha curve of ColorLookup1, the curve 4 of its lookupTable.
ALPHA_CURVE = 4
ALPHA_POINTS = ((0.0, 0.0), (0.45, 0.0), (0.85, 1.0), (1.0, 1.0))
GRAY = (0.18, 0.18, 0.18, 1.0)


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
    keyer = create(
        app,
        "net.sf.openfx.ChromaKeyerPlugin",
        "ChromaKeyer1",
        KEYER,
        0,
        150,
        CHROMAKEYER,
    )
    connect(keyer, "Source", read)
    lookup = create(
        app,
        "net.sf.openfx.ColorLookupPlugin",
        "ColorLookup1",
        LOOKUP,
        0,
        300,
        {"clampBlack": True, "clampWhite": True},
    )
    tutorial_project.set_curve(lookup, "lookupTable", ALPHA_CURVE, ALPHA_POINTS)
    connect(lookup, "Source", keyer)
    premult = create(app, "net.sf.openfx.Premult", "Premult1", PREMULT, 0, 450)
    connect(premult, "Source", lookup)
    gray = create(
        app,
        "net.sf.openfx.ConstantPlugin",
        None,
        BACKGROUND,
        250,
        450,
        {"color": GRAY},
    )
    over = create(app, "net.sf.openfx.MergePlugin", None, OVER, 0, 600)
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
        app, path, FORMAT, labels=[READ, KEYER, LOOKUP, PREMULT, OVER]
    )
    tutorial_project.check_params(
        loaded, path, READ, {"filename": "[Project]/" + PHOTO}
    )
    tutorial_project.check_colorspace(loaded, path, READ, SRGB)
    tutorial_project.check_params(loaded, path, KEYER, CHROMAKEYER)
    tutorial_project.check_params(
        loaded, path, LOOKUP, {"clampBlack": True, "clampWhite": True}
    )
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
