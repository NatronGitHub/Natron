"""Makes the Natron project of tutorials-ffmpeg-di.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_ffmpeg-di-tutorial.py </dev/null

It saves ffmpeg-di-tutorial.ntp there, in Natron's default (binary) format,
with one Backdrop per Natron section of the page ("Producing digital
intermediates"), and a README.txt:

- "Writing image sequences from Natron": the Write nodes (WriteOIIO, and
  WritePNG for the PNG files) of the page's image sequences, with the
  settings that the page gives: OpenEXR (scene-linear, RGBA, zip
  compression, the auto bit depth, 16-bit half), 10-bit DPX (log, RGB), and
  the two sequences that its ffmpeg commands read, 16-bit TIFF (Rec. 709,
  RGB) and 16-bit PNG with alpha (Rec. 709, RGBA);
- "Writing ProRes or DNxHR from Natron": three WriteFFmpeg nodes, ProRes 422
  HQ, ProRes 4444 with alpha and DNxHR HQX, in Rec. 709.

Everything is written to render/, which is empty in the zip. The page has
no footage: colour bars inside a soft round matte stand in for the reader's
comp, so that the project renders and the alpha channel shows. The README.txt
says to replace them with the reader's own comp.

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
from typing import Any, Optional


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

NAME = "ffmpeg-di-tutorial"
FORMAT = "HD"
FRAMES = (1, 24)
FOLDERS = ("render",)
README = """\
Digital intermediates tutorial: the Natron project
==================================================

This is the project of the User Guide's tutorial "Producing digital
intermediates":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-ffmpeg-di.html

Open ffmpeg-di-tutorial.ntp in Natron 2.6 or later. It holds the Write
nodes of the page, with its settings:

- "Writing image sequences from Natron": OpenEXR, 10-bit DPX, and the
  16-bit TIFF and 16-bit PNG (with alpha) sequences that the page's ffmpeg
  commands read (render.0001.tif..., render.0001.png...);
- "Writing ProRes or DNxHR from Natron": ProRes 422 HQ, ProRes 4444 with
  alpha and DNxHR HQX movies.

The node "Comp (stand-in)", colour bars inside a soft round matte, stands
in for your comp: connect your own comp to the Write nodes instead.

render/ is where all the Write nodes write. It is empty: render the Write
nodes, then run the page's ffmpeg commands in the render/ folder.

The File Colorspace of each Write node is set by its name in Natron's
default OpenColorIO config (natron): Linear sRGB / REC.709 D65 for OpenEXR,
Cineon Log Curve for DPX, Rec 709 Curve for the others. With another config,
choose the matching colour spaces again.
"""

# The colour spaces, by name in the natron config, then in the blender and
# nuke-default ones.
LINEAR = ("Linear sRGB / REC.709 D65", "Linear", "linear")
LOG = ("Cineon Log Curve", "Cineon")
REC709 = ("Rec 709 Curve", "nuke_rec709", "rec709")

SOURCE = "Comp (stand-in)"
SEQUENCES_SECTION = "Writing image sequences from Natron"
MOVIES_SECTION = "Writing ProRes or DNxHR from Natron"

# One tuple per Write node, as tutorial_project.check_writes takes them:
# label, file name, File Colorspace names, settings, and the pixel coding that
# WriteFFmpeg picks from the profile (and Alpha), as the page says.
Write = tuple[str, str, tuple[str, ...], dict[str, Any], Optional[str]]
SEQUENCE_WRITES: tuple[Write, ...] = (
    (
        "Write OpenEXR (WriteOIIO)",
        "render/shot_010.####.exr",
        LINEAR,
        {"outputComponents": "RGBA", "bitDepth": "auto", "compression": "zip"},
        None,
    ),
    (
        "Write DPX 10-bit (WriteOIIO)",
        "render/shot_010.####.dpx",
        LOG,
        {"outputComponents": "RGB", "bitDepth": "10i"},
        None,
    ),
    (
        "Write TIFF 16-bit for ffmpeg (WriteOIIO)",
        "render/render.####.tif",
        REC709,
        {"outputComponents": "RGB", "bitDepth": "16i"},
        None,
    ),
    (
        "Write PNG 16-bit with alpha for ffmpeg (WritePNG)",
        "render/render.####.png",
        REC709,
        {"outputComponents": "RGBA", "bitDepth": "16u"},
        None,
    ),
)
MOVIE_WRITES: tuple[Write, ...] = (
    (
        "Write ProRes 422 HQ (WriteFFmpeg)",
        "render/shot_010_prores422hq.mov",
        REC709,
        {"codec": "prores_ksapch", "enableAlpha": False},
        "YUV422/10",
    ),
    (
        "Write ProRes 4444 with alpha (WriteFFmpeg)",
        "render/shot_010_prores4444.mov",
        REC709,
        {
            "codec": "prores_ksap4h",
            "outputComponents": "RGBA",
            "enableAlpha": True,
        },
        "YUVA444/10",
    ),
    (
        "Write DNxHR HQX (WriteFFmpeg)",
        "render/shot_010_dnxhr_hqx.mov",
        REC709,
        {
            "codec": "dnxhd",
            "DNxHDCodecProfile": "dnxhrhqx",
            "DNxHDEncodeVideoRange": "video",
        },
        "YUV422/10",
    ),
)
WRITES = SEQUENCE_WRITES + MOVIE_WRITES
# the Backdrop of each section: title, left, width, its Write nodes
SECTIONS = (
    (SEQUENCES_SECTION, -100, 1000, SEQUENCE_WRITES),
    (MOVIES_SECTION, 950, 800, MOVIE_WRITES),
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
    for title, left, width, writes in SECTIONS:
        tutorial_project.section(app, None, title, left, 0, width, 300)
        for i, (label, filename, colorspaces, settings, _) in enumerate(writes):
            write = tutorial_project.create(
                app,
                "fr.inria.built-in.Write",
                None,
                label,
                left + 100 + 250 * i,
                150,
                {"filename": "[Project]/" + filename},
            )
            # the writer's parameters exist once the file name has chosen it
            tutorial_project.set_params(write, settings)
            tutorial_project.set_colorspace(write, colorspaces)
            tutorial_project.connect(write, "Source", source)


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
    frame_range = app.getProjectParam("frameRange")
    if frame_range is None:
        raise SystemExit("the project has no frameRange parameter")
    frame_range.setValue(FRAMES[0], 0)
    frame_range.setValue(FRAMES[1], 1)
    build(app)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
