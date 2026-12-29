"""Makes the Natron project of tutorials-delivery.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_delivery-tutorial.py </dev/null

It saves delivery-tutorial.ntp there, in Natron's default (binary) format,
with one Backdrop per section of the page that has Write nodes, and a
README.txt:

- "Render an image sequence first, encode second": the display-referred
  sequences that the page's ffmpeg commands read, a PNG sequence with
  alpha in sRGB (WritePNG) and a 16-bit TIFF sequence in Rec. 709
  (WriteOIIO), and the OpenEXR master (WriteOIIO: scene-linear, 16-bit
  half, zip compression);
- "Which format?": three WriteFFmpeg nodes for editing applications,
  ProRes 4444 with alpha, ProRes 422 HQ and DNxHR HQ, in Rec. 709;
- "H.264 for the web": WriteFFmpeg with the avc1 codec (libx264) and Pref.
  Pixel Coding YUV420, which only the builds of Natron made under the GPL
  have.

Everything is written to render/, which is empty in the zip; the image
sequences are named render_####, the names that the page's ffmpeg commands
read. The page has no footage: colour bars inside a soft round matte stand
in for the reader's comp, so that the project renders and the alpha
channel shows. The README.txt says to replace them with the reader's own
comp.

The File Colorspace names depend on the OpenColorIO config: the script sets
the names of the config in use (Natron's natron config in the workflow that
publishes the zip; those of the blender and nuke-default configs are
accepted too).

The check loads the project again, checks the settings and renders frame 1
of every Write node, then removes the rendered files.

The OpenFX plug-ins of openfx-misc and openfx-io must be in the plug-in path.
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

NAME = "delivery-tutorial"
FORMAT = "HD"
FRAMES = (1, 24)
FOLDERS = ("render",)
README = """\
Delivering your render: the Natron project
==========================================

This is the project of the User Guide's tutorial "Delivering your render":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-delivery.html

Open delivery-tutorial.ntp in Natron 2.6 or later. It holds the Write nodes
of the page, with its settings:

- "Render an image sequence first, encode second": a PNG sequence with
  alpha (sRGB) and a 16-bit TIFF sequence (Rec. 709), the
  render_0001.png... and render_0001.tif... files that the page's ffmpeg
  commands read, and an OpenEXR master (master_0001.exr...);
- "Which format?": ProRes 4444 with alpha, ProRes 422 HQ and DNxHR HQ
  movies, for editing and grading applications;
- "H.264 for the web": an H.264 .mp4 in Y'CbCr 4:2:0. Only the builds of
  Natron made under the GPL have its codec, libx264.

The node "Comp (stand-in)", colour bars inside a soft round matte, stands
in for your comp: connect your own comp to the Write nodes instead.

render/ is where all the Write nodes write. It is empty: render the Write
nodes, then run the page's ffmpeg commands in the render/ folder.

The File Colorspace of each Write node is set by its name in Natron's
default OpenColorIO config (natron): sRGB D65 for PNG, Linear sRGB /
REC.709 D65 for OpenEXR, Rec 709 Curve for the others. With another config,
choose the matching colour spaces again.
"""

# The colour spaces, by name in the natron config, then in the blender and
# nuke-default ones.
SRGB = ("sRGB D65", "sRGB")
LINEAR = ("Linear sRGB / REC.709 D65", "Linear", "linear")
REC709 = ("Rec 709 Curve", "nuke_rec709", "rec709")

SOURCE = "Comp (stand-in)"
SEQUENCES_SECTION = "Render an image sequence first, encode second"
FORMATS_SECTION = "Which format?"
WEB_SECTION = "H.264 for the web"

# One tutorial_project.WriteSpec per Write node; the pixel coding is the one
# that WriteFFmpeg picks from the codec, its profile, Alpha and Pref. Pixel
# Coding.
SEQUENCE_WRITES: tuple[tutorial_project.WriteSpec, ...] = (
    (
        "Write PNG with alpha for ffmpeg (WritePNG)",
        "render/render_####.png",
        SRGB,
        {"outputComponents": "RGBA"},
        None,
    ),
    (
        "Write TIFF 16-bit for ffmpeg (WriteOIIO)",
        "render/render_####.tif",
        REC709,
        {"bitDepth": "16i"},
        None,
    ),
    (
        "Write OpenEXR master (WriteOIIO)",
        "render/master_####.exr",
        LINEAR,
        {"outputComponents": "RGBA", "bitDepth": "16f", "compression": "zip"},
        None,
    ),
)
FORMAT_WRITES: tuple[tutorial_project.WriteSpec, ...] = (
    (
        "Write ProRes 4444 with alpha (WriteFFmpeg)",
        "render/delivery_prores4444.mov",
        REC709,
        {
            "codec": "prores_ksap4h",
            "outputComponents": "RGBA",
            "enableAlpha": True,
        },
        "YUVA444/10",
    ),
    (
        "Write ProRes 422 HQ (WriteFFmpeg)",
        "render/delivery_prores422hq.mov",
        REC709,
        {"codec": "prores_ksapch", "enableAlpha": False},
        "YUV422/10",
    ),
    (
        "Write DNxHR HQ (WriteFFmpeg)",
        "render/delivery_dnxhr_hq.mov",
        REC709,
        {"codec": "dnxhd", "DNxHDCodecProfile": "dnxhrhq"},
        "YUV422",
    ),
)
WEB_WRITES: tuple[tutorial_project.WriteSpec, ...] = (
    (
        "Write H.264 for the web (WriteFFmpeg)",
        "render/delivery_h264.mp4",
        REC709,
        {"codec": "libx264", "prefPixelCoding": "yuv420"},
        "YUV420",
    ),
)
WRITES = SEQUENCE_WRITES + FORMAT_WRITES + WEB_WRITES
# the Backdrop of each section: title, left, width, its Write nodes
SECTIONS = (
    (SEQUENCES_SECTION, -100, 800, SEQUENCE_WRITES),
    (FORMATS_SECTION, 750, 800, FORMAT_WRITES),
    (WEB_SECTION, 1600, 350, WEB_WRITES),
)


def build(app: Any) -> None:
    """Builds the graph of the page's Natron sections.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected, or the config
            lacks a colour space.
    """
    bars = tutorial_project.create(
        app, "net.sf.openfx.ColorBars", None, "Colour bars", 500, -300
    )
    matte = tutorial_project.create(
        app,
        "net.sf.openfx.Radial",
        None,
        "Round matte",
        700,
        -300,
        {"bottomLeft": (560.0, 140.0), "size": (800.0, 800.0)},
    )
    source = tutorial_project.create(
        app,
        "net.sf.openfx.MergePlugin",
        None,
        SOURCE,
        600,
        -150,
        {"operation": "in"},
    )
    tutorial_project.connect(source, "A", bars)
    tutorial_project.connect(source, "B", matte)
    tutorial_project.create_writes(app, source, SECTIONS)


def check(app: Any, path: str) -> None:
    """Loads the saved project again, checks it and renders each Write node.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, a node lost its settings, or
            a Write node renders no file.
    """
    loaded = tutorial_project.load_project(
        app,
        path,
        FORMAT,
        FRAMES,
        [SOURCE] + [label for label, _, _, _, _ in WRITES],
    )
    tutorial_project.check_writes(loaded, path, WRITES, FRAMES[0])
    folder = os.path.dirname(path)
    left = os.listdir(os.path.join(folder, "render"))
    if left:
        raise SystemExit("%s: render/ is not empty: %s" % (path, left))


def main() -> None:
    """Builds the project, saves it in the current folder and checks it."""
    tutorial_project.write_text("README.txt", README)
    app = tutorial_project.natron_app()
    for folder in FOLDERS:
        os.makedirs(folder, exist_ok=True)
    target = os.path.join(os.getcwd(), NAME + ".ntp")
    had_backup = tutorial_project.start_project(app, target)
    tutorial_project.set_format(app, FORMAT)
    tutorial_project.set_frame_range(app, FRAMES)
    build(app)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
