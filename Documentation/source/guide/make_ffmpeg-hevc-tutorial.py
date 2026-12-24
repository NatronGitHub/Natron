"""Makes the Natron project of tutorials-ffmpeg-hevc.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_ffmpeg-hevc-tutorial.py </dev/null

It saves ffmpeg-hevc-tutorial.ntp there, in Natron's default (binary)
format, with one Backdrop per Natron section of the page ("Encoding HEVC"),
and a README.txt:

- "Writing HEVC from Natron": two WriteFFmpeg nodes with the x265 encoder,
  in Rec. 709: the delivery settings that the page lists (Alpha unchecked,
  Pref. Pixel Coding YUV420, Bit Depth 10, Output Quality High Quality,
  Encoding Speed Slow, the preset of the page's ffmpeg command), in an MP4
  file, and the lossless settings (Output Quality Lossless with
  x265-params=lossless=1 in Codec Options, YUV444, 10 bits, as the page's
  lossless ffmpeg command), in a Matroska file;
- "Encoding an image sequence with ffmpeg": the Write node (WriteOIIO) of
  the 16-bit TIFF sequence, in Rec. 709, that the page's ffmpeg commands
  read.

Everything is written to render/, which is empty in the zip. The page has
no footage: colour bars stand in for the reader's comp, so that the project
renders. The README.txt says to replace them with the reader's own comp.

The File Colorspace names depend on the OpenColorIO config: the script sets
the names of the config in use (Natron's natron config in the workflow that
publishes the zip; those of the blender and nuke-default configs are
accepted too).

The check loads the project again, checks the settings, the pixel coding
that WriteFFmpeg selects (YUV420/10 and YUV444/10, so the build's x265 must
have 10-bit support, as Natron 2.6's builds do) and renders frame 1 of every
Write node, then removes the rendered files.

The OpenFX plug-ins of openfx-misc and openfx-io must be in the plug-in path,
with an openfx-io built with x265 (not a COMMERCIAL build).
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

NAME = "ffmpeg-hevc-tutorial"
FORMAT = "HD"
FRAMES = (1, 24)
FOLDERS = ("render",)
README = """\
HEVC tutorial: the Natron project
=================================

This is the project of the User Guide's tutorial "Encoding HEVC":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-ffmpeg-hevc.html

Open ffmpeg-hevc-tutorial.ntp in Natron 2.6 or later. It holds the Write
nodes of the page, with its settings:

- "Writing HEVC from Natron": a 10-bit HEVC movie for delivery
  (output.mp4), and a lossless one (output_lossless.mkv);
- "Encoding an image sequence with ffmpeg": the 16-bit TIFF sequence that
  the page's ffmpeg commands read (render.0001.tif...).

The node "Comp (stand-in)", colour bars, stands in for your comp: connect
your own comp to the Write nodes instead.

render/ is where all the Write nodes write. It is empty: render the Write
nodes, then run the page's ffmpeg commands in the render/ folder.

The HEVC Write nodes need a Natron build with x265 (not a COMMERCIAL build).
Their File Colorspace is set by its name in Natron's default OpenColorIO
config (natron), Rec 709 Curve. With another config, choose the matching
colour space again.
"""

# The colour space, by name in the natron config, then in the blender and
# nuke-default ones.
REC709 = ("Rec 709 Curve", "nuke_rec709", "rec709")

SOURCE = "Comp (stand-in)"
HEVC_SECTION = "Writing HEVC from Natron"
FFMPEG_SECTION = "Encoding an image sequence with ffmpeg"

# One tuple per Write node, as tutorial_project.check_writes takes them:
# label, file name, File Colorspace names, settings, and the pixel coding that
# WriteFFmpeg selects (or None).
Write = tuple[str, str, tuple[str, ...], dict[str, Any], Optional[str]]
HEVC_WRITES: tuple[Write, ...] = (
    (
        "Write HEVC 10-bit (WriteFFmpeg)",
        "render/output.mp4",
        REC709,
        {
            "codec": "libx265",
            "enableAlpha": False,
            "prefPixelCoding": "yuv420",
            "prefBitDepth": "10",
            "crf": "crf20",
            "x26xSpeed": "slow",
        },
        "YUV420/10",
    ),
    (
        "Write HEVC lossless (WriteFFmpeg)",
        "render/output_lossless.mkv",
        REC709,
        {
            "codec": "libx265",
            "enableAlpha": False,
            "prefPixelCoding": "yuv444",
            "prefBitDepth": "10",
            "crf": "crf0",
            "codecOptions": "x265-params=lossless=1",
        },
        "YUV444/10",
    ),
)
FFMPEG_WRITES: tuple[Write, ...] = (
    (
        "Write TIFF 16-bit for ffmpeg (WriteOIIO)",
        "render/render.####.tif",
        REC709,
        {"outputComponents": "RGB", "bitDepth": "16i"},
        None,
    ),
)
WRITES = HEVC_WRITES + FFMPEG_WRITES
# the Backdrop of each section: title, left, width, its Write nodes
SECTIONS = (
    (HEVC_SECTION, -100, 550, HEVC_WRITES),
    (FFMPEG_SECTION, 500, 350, FFMPEG_WRITES),
)


def build(app: Any) -> None:
    """Builds the graph of the page's Natron sections.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected, or the config
            lacks the colour space.
    """
    source = tutorial_project.create(
        app, "net.sf.openfx.ColorBars", None, SOURCE, 350, -150
    )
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
        SystemExit: The project does not load, a node lost its settings,
            WriteFFmpeg selects another pixel coding, or a Write node renders
            no file.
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
