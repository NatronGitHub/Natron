"""Makes the Natron project of tutorials-imagesequence.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_imagesequence-tutorial.py </dev/null

It saves imagesequence-tutorial.ntp there, in Natron's default (binary)
format, with the Natron part of the page, "Writing image sequences from
Natron": a Read node of the image sequence that FFmpeg made from the video
(frames/output_####.png, the name of the page's ffmpeg command), and the
two Write nodes that the page describes, with their settings:

- a TIFF sequence, render/shot_####.tif (WriteOIIO): Output Components RGB,
  Bit Depth 16i, the default (zip) Compression;
- a PNG sequence, render/shot_####.png (WritePNG): Output Components RGB,
  Depth 16-bit, Compression Level 6.

So that the project opens with images and renders, the script also writes a
short stand-in for the converted video, five frames of colour bars, as
frames/output_0001.png to output_0005.png; the README.txt says to replace
them with the frames that the page's ffmpeg command writes from the
reader's video. The render/ folder is empty.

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

NAME = "imagesequence-tutorial"
FORMAT = "HD"
FRAMES = (1, 5)
SEQUENCE = "[Project]/frames/output_####.png"
TIFF = "[Project]/render/shot_####.tif"
PNG = "[Project]/render/shot_####.png"
FOLDERS = ("frames", "render")
README = """\
Image sequences tutorial: the Natron project
============================================

This is the project of the User Guide's tutorial "Converting between videos
and image sequences":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-imagesequence.html

Open imagesequence-tutorial.ntp in Natron 2.6 or later.

- frames/ holds five frames of colour bars, output_0001.png to
  output_0005.png. They stand in for your video: replace them with the
  frames that the page's ffmpeg command writes (run it in the frames/
  folder), then set the project's frame range to the frames you have.
- render/ is where the two Write nodes write the TIFF and PNG sequences
  (shot_0001.tif..., shot_0001.png...). It is empty.
"""

READ = "Read (the converted video)"
WRITE_TIFF = "Write TIFF (WriteOIIO)"
WRITE_PNG = "Write PNG (WritePNG)"
TIFF_SETTINGS = {
    "outputComponents": "RGB",
    "bitDepth": "16i",
    "compression": "default",
}
PNG_SETTINGS = {
    "outputComponents": "RGB",
    "bitDepth": "16u",
    "compressionLevel": 6,
}


def make_frames(app: Any) -> None:
    """Writes the stand-in for the converted video, then removes its nodes.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created or set, or a frame is missing.
    """
    bars = tutorial_project.create(
        app, "net.sf.openfx.ColorBars", None, "", 0, 0
    )
    write = tutorial_project.create(
        app,
        "fr.inria.built-in.Write",
        None,
        "",
        0,
        100,
        {"filename": SEQUENCE, "outputComponents": "RGB"},
    )
    tutorial_project.connect(write, "Source", bars)
    app.render(write, *FRAMES)
    write.destroy()
    bars.destroy()
    for frame in range(FRAMES[0], FRAMES[1] + 1):
        path = os.path.join("frames", "output_%04d.png" % frame)
        if not os.path.isfile(path):
            raise SystemExit("the stand-in frame %s was not written" % path)


def build(app: Any) -> None:
    """Builds the graph of the page's Natron section.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    tutorial_project.section(
        app, None, "Writing image sequences from Natron", -100, -100, 600, 450
    )
    read = tutorial_project.create(
        app,
        "fr.inria.built-in.Read",
        None,
        READ,
        100,
        0,
        {"filename": SEQUENCE},
    )
    for label, filename, settings, x in (
        (WRITE_TIFF, TIFF, TIFF_SETTINGS, 0),
        (WRITE_PNG, PNG, PNG_SETTINGS, 250),
    ):
        write = tutorial_project.create(
            app,
            "fr.inria.built-in.Write",
            None,
            label,
            x,
            200,
            {"filename": filename},
        )
        # the writer's parameters exist once the file name has chosen it
        tutorial_project.set_params(write, settings)
        tutorial_project.connect(write, "Source", read)


def check(app: Any, path: str) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, or a node lost its settings.
    """
    loaded = tutorial_project.load_project(
        app, path, FORMAT, FRAMES, [READ, WRITE_TIFF, WRITE_PNG]
    )
    for label, filename, settings in (
        (READ, SEQUENCE, {}),
        (WRITE_TIFF, TIFF, TIFF_SETTINGS),
        (WRITE_PNG, PNG, PNG_SETTINGS),
    ):
        node = tutorial_project.node_by_label(loaded, label)
        got = tutorial_project.param(node, "filename").getValue()
        if got != filename:
            raise SystemExit("%s: %s reads or writes %s" % (path, label, got))
        for name, value in settings.items():
            p = tutorial_project.param(node, name)
            got = p.getValue() if isinstance(value, int) else p.getValueID()
            if got != value:
                raise SystemExit(
                    "%s: %s.%s is %s, not %s" % (path, label, name, got, value)
                )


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
    make_frames(app)
    build(app)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
