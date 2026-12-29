"""Makes the Natron project of tutorials-stmap.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_stmap-tutorial.py </dev/null

It saves stmap-tutorial.ntp there, in Natron's default (binary) format,
with one Backdrop per section of the page that has a node graph, and a
README.txt:

- "Wrapping a texture with STMap": the page's graph, Read1 (screen.exr),
  Shuffle1 (R, G and A from the ViewLayer.UV layer of Read1, B 0), STMap1
  (Premultiplied checked) on the texture (a CheckerBoard with a Text merged
  over it), Merge1 (multiply) with the render, then Merge2 over a
  background;
- "Small displacements with IDistort": a SeNoise (Colored Noise, Z Slope
  0.05) on the UV input of IDistort1 (UV Offset 0.5, UV Scale 6), the
  plate on its Source input;
- "2.5D parallax from a still": a depth map (a Ramp, white near the
  bottom) shuffled into the red channel of the UV input of IDistort2, the
  texture as the still, and UV Scale animated from 0 to 30 pixels;
- "Lens distortion with STMap": FrameHold1 and LensDistortion1 (Output
  Mode STMap, Direction Undistort), whose map a Write node writes to
  render/undistort_map.exr and STMap2 uses to undistort the plate, and
  LensDistortion2 (Direction Distort), whose map STMap3 uses to distort it
  again.

The page renders screen.exr with Blender, from the Python script it gives.
The script saves that script as make_uv_scene.py, taken from the page, and
also writes a stand-in screen.exr made in Natron, so that the project
renders without Blender: a flat screen seen in perspective, with its image
in the colour layer and its UV pass (U, V and A, 32-bit float, not
filtered) in the ViewLayer.UV layer, the layer names of the page. The
README.txt says how to replace it with Blender's render. render/ is empty.

The OpenFX plug-ins of openfx-misc, openfx-io and openfx-arena (Text) must
be in the plug-in path.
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

NAME = "stmap-tutorial"
FORMAT = "Screen"
SIZE = (960, 540)
FRAMES = (1, 24)
FOLDERS = ("render",)
SCREEN = "screen.exr"
SCENE_SCRIPT = "make_uv_scene.py"
README = """\
Retexturing with UV passes and STMap: the Natron project
========================================================

This is the project of the User Guide's tutorial "Retexturing with UV
passes and STMap":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-stmap.html

Open stmap-tutorial.ntp in Natron 2.6 or later. Its Backdrops are the
sections of the page that have a node graph.

screen.exr, which Read1 reads, is a stand-in made in Natron: a flat screen
seen in perspective, with the UV pass in its ViewLayer.UV layer. To use the
wavy screen of the page instead, render it with Blender, from this folder:

    blender -b --factory-startup --python make_uv_scene.py

make_uv_scene.py is the script of the page: it writes screen.exr here, in
place of the stand-in. Then reload Read1 (or reopen the project).

render/ is where the Write node of "Lens distortion with STMap" writes the
undistortion map. It is empty.
"""

WRAP = "Wrapping a texture with STMap"
IDISTORT = "Small displacements with IDistort"
PARALLAX = "2.5D parallax from a still"
LENS = "Lens distortion with STMap"
READ = "Read1"
SHUFFLE = "Shuffle1"
STMAP = "STMap1"
TEXTURE = "Texture"
MULTIPLY = "Merge1"
OVER = "Merge2"
NOISE = "SeNoise1"
IDISTORT1 = "IDistort1"
DEPTH = "Depth map (stand-in)"
IDISTORT2 = "IDistort2"
LENS_UNDISTORT = "LensDistortion1"
LENS_DISTORT = "LensDistortion2"
UNDISTORT = "STMap2"
REDISTORT = "STMap3"
PARALLAX_SHUFFLE_NODE = "Shuffle2"
HOLD = "FrameHold1"
WRITE_MAP = "Write the undistortion map (WriteOIIO)"

UV_LAYER = "ViewLayer.UV"
UV_CHANNELS = ("U", "V", "A")
COLOUR = "uk.co.thefoundry.OfxImagePlaneColour"
SHUFFLE_SETTINGS = {
    "outputR": "A.%s.U" % UV_LAYER,
    "outputG": "A.%s.V" % UV_LAYER,
    "outputB": "0",
    "outputA": "A.%s.A" % UV_LAYER,
}
STMAP_SETTINGS = {"unpremultUV": True}
IDISTORT1_SETTINGS = {"uvOffset": 0.5, "uvScale": 6.0}
NOISE_SETTINGS = {"noiseColored": True, "noiseZSlope": 0.05}
PARALLAX_KEYS = ((1, 0.0), (24, 30.0))
# Shuffle2 keeps the depth in R, the U displacement, and none in V.
PARALLAX_SHUFFLE = {"outputG": "0", "outputB": "0"}
LENS_K1 = -0.05
# The corners of the stand-in screen in the frame: bottom left, bottom
# right, top right, top left.
SCREEN_CORNERS = ((170.0, 80.0), (830.0, 30.0), (770.0, 480.0), (220.0, 440.0))
RAW = ("Utility - Raw Data", "Raw", "raw")


def scene_script() -> str:
    """Returns the Blender script of the page, make_uv_scene.py.

    Returns:
        The script, from the code block that follows its name in
        tutorials-stmap.rst, next to this generator.

    Raises:
        SystemExit: The page has no such code block.
    """
    page = os.path.join(_generator_folder(), "tutorials-stmap.rst")
    with open(page, encoding="utf-8") as f:
        lines = f.read().splitlines()
    named = False
    for i, line in enumerate(lines):
        named = named or "``%s``" % SCENE_SCRIPT in line
        if named and line.strip() == ".. code-block:: python":
            code = []
            for body in lines[i + 1 :]:
                if body and not body.startswith("   "):
                    break
                code.append(body[3:])
            text = "\n".join(code).strip("\n") + "\n"
            if "bpy" in text:
                return text
    raise SystemExit("%s has no code block for %s" % (page, SCENE_SCRIPT))


def pin(app: Any, source: Any, filter_id: str, y: float) -> Any:
    """Puts an image of the format onto the stand-in screen, in perspective.

    Args:
        app: Natron's app.
        source: The image.
        filter_id: The filter of the CornerPin.
        y: The vertical position in the node graph.

    Returns:
        The CornerPin.
    """
    width, height = SIZE
    corners = ((0.0, 0.0), (width, 0.0), (width, height), (0.0, height))
    values: dict[str, Any] = {"filter": filter_id}
    for i, (frm, to) in enumerate(zip(corners, SCREEN_CORNERS)):
        values["from%d" % (i + 1)] = frm
        values["to%d" % (i + 1)] = to
    corner_pin = tutorial_project.create(
        app, "net.sf.openfx.CornerPinPlugin", None, "", 0, y, values
    )
    tutorial_project.connect(corner_pin, "Source", source)
    return corner_pin


def make_screen(app: Any) -> None:
    """Writes the stand-in screen.exr, then removes its nodes.

    Its colour layer is the image of the screen, a white screen with a soft
    light; its ViewLayer.UV layer is the UV pass, U in U, V in V and the
    coverage in A, premultiplied by the coverage and not filtered (the
    CornerPin of the UV pass uses the Impulse filter).

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created or set, or the file is not
            written.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    width, height = SIZE
    u = create(
        app,
        "net.sf.openfx.Ramp",
        None,
        "",
        0,
        0,
        {
            "point0": (0.0, 0.0),
            "point1": (float(width), 0.0),
            "color0": (0.0, 0.0, 0.0, 1.0),
            "color1": (1.0, 0.0, 0.0, 1.0),
        },
    )
    v = create(
        app,
        "net.sf.openfx.Ramp",
        None,
        "",
        0,
        0,
        {
            "point0": (0.0, 0.0),
            "point1": (0.0, float(height)),
            "color0": (0.0, 0.0, 0.0, 0.0),
            "color1": (0.0, 1.0, 0.0, 0.0),
        },
    )
    uv = create(
        app, "net.sf.openfx.MergePlugin", None, "", 0, 0, {"operation": "plus"}
    )
    connect(uv, "B", u)
    connect(uv, "A", v)
    uv_pass = pin(app, uv, "impulse", 0)
    light = create(
        app,
        "net.sf.openfx.Ramp",
        None,
        "",
        0,
        0,
        {
            "point0": (0.0, 0.0),
            "point1": (float(width), float(height)),
            "color0": (0.55, 0.55, 0.55, 1.0),
            "color1": (0.95, 0.95, 0.95, 1.0),
        },
    )
    image = pin(app, light, "cubic", 0)
    # a node with the ViewLayer.UV layer, so that Shuffle can write it
    layer = create(app, "net.sf.openfx.GradePlugin", None, "", 0, 0)
    connect(layer, "Source", image)
    if not layer.addUserPlane(UV_LAYER, list(UV_CHANNELS)):
        raise SystemExit("cannot add the layer %s" % UV_LAYER)
    shuffle = create(app, "net.sf.openfx.ShufflePlugin", None, "", 0, 0)
    connect(shuffle, "B", layer)
    connect(shuffle, "A", uv_pass)
    tutorial_project.set_params(
        shuffle,
        {
            "outputLayer": UV_LAYER,
            "outputR": "A.%s.R" % COLOUR,
            "outputG": "A.%s.G" % COLOUR,
            "outputB": "A.%s.A" % COLOUR,
        },
    )
    write = create(
        app,
        "fr.inria.built-in.Write",
        None,
        "",
        0,
        0,
        {"filename": "[Project]/" + SCREEN},
    )
    connect(write, "Source", shuffle)
    tutorial_project.set_params(
        write,
        {
            "bitDepth": "32f",
            "compression": "zip",
            "processAllPlanes": True,
            # one part: the colour layer is the image, as in Blender's file
            "partSplitting": "single",
        },
    )
    app.render(write, FRAMES[0], FRAMES[0])
    for node in (write, shuffle, layer, image, light, uv_pass, uv, v, u):
        node.destroy()
    if not os.path.isfile(SCREEN):
        raise SystemExit("%s was not written" % SCREEN)


def build_wrap(app: Any) -> tuple[Any, Any]:
    """Builds the graph of "Wrapping a texture with STMap".

    Args:
        app: Natron's app.

    Returns:
        Read1 and the texture, which the other sections use.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, WRAP, -100, -100, 900, 750)
    read = create(
        app,
        "fr.inria.built-in.Read",
        "Read1",
        READ,
        0,
        0,
        {"filename": "[Project]/" + SCREEN},
    )
    shuffle = create(
        app, "net.sf.openfx.ShufflePlugin", "Shuffle1", SHUFFLE, 0, 150
    )
    connect(shuffle, "B", read)
    connect(shuffle, "A", read)
    # the options of the ViewLayer.UV layer exist once Read1 is connected
    tutorial_project.set_params(shuffle, SHUFFLE_SETTINGS)
    checker = create(
        app,
        "net.sf.openfx.CheckerBoardPlugin",
        "CheckerBoard1",
        "CheckerBoard1",
        300,
        0,
    )
    title = create(
        app,
        "net.fxarena.openfx.Text",
        "Text1",
        "Text1",
        500,
        0,
        # Center is the top left of the text, about 600 by 120 pixels
        {"text": "NATRON", "size": 120, "center": (180.0, 330.0)},
    )
    texture = create(
        app, "net.sf.openfx.MergePlugin", "Texture", TEXTURE, 400, 150
    )
    connect(texture, "B", checker)
    connect(texture, "A", title)
    stmap = create(
        app, "net.sf.openfx.STMap", "STMap1", STMAP, 200, 300, STMAP_SETTINGS
    )
    connect(stmap, "UV", shuffle)
    connect(stmap, "Source", texture)
    multiply = create(
        app,
        "net.sf.openfx.MergePlugin",
        "Merge1",
        MULTIPLY,
        100,
        450,
        {"operation": "multiply"},
    )
    connect(multiply, "A", stmap)
    connect(multiply, "B", read)
    background = create(
        app,
        "net.sf.openfx.ConstantPlugin",
        "Background",
        "Background of the shot",
        400,
        450,
        {"color": (0.05, 0.06, 0.08, 1.0)},
    )
    over = create(app, "net.sf.openfx.MergePlugin", "Merge2", OVER, 250, 580)
    connect(over, "A", multiply)
    connect(over, "B", background)
    return read, texture


def build_idistort(app: Any, read: Any, texture: Any) -> None:
    """Builds the graphs of "Small displacements with IDistort" and "2.5D
    parallax from a still".

    Args:
        app: Natron's app.
        read: Read1, the plate.
        texture: The texture, the still.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, IDISTORT, 850, -100, 500, 450)
    noise = create(
        app, "net.sf.openfx.SeNoise", "SeNoise1", NOISE, 950, 0, NOISE_SETTINGS
    )
    idistort = create(
        app,
        "net.sf.openfx.IDistort",
        "IDistort1",
        IDISTORT1,
        1050,
        200,
        IDISTORT1_SETTINGS,
    )
    connect(idistort, "UV", noise)
    connect(idistort, "Source", read)

    tutorial_project.section(app, None, PARALLAX, 850, 400, 500, 450)
    depth = create(
        app,
        "net.sf.openfx.Ramp",
        "DepthMap",
        DEPTH,
        950,
        500,
        {
            "point0": (480.0, 0.0),
            "point1": (480.0, float(SIZE[1])),
            "color0": (1.0, 1.0, 1.0, 1.0),
            "color1": (0.0, 0.0, 0.0, 1.0),
        },
    )
    shuffle = create(
        app,
        "net.sf.openfx.ShufflePlugin",
        "Shuffle2",
        PARALLAX_SHUFFLE_NODE,
        950,
        620,
        PARALLAX_SHUFFLE,
    )
    connect(shuffle, "B", depth)
    idistort2 = create(
        app, "net.sf.openfx.IDistort", "IDistort2", IDISTORT2, 1100, 740
    )
    connect(idistort2, "UV", shuffle)
    connect(idistort2, "Source", texture)
    tutorial_project.set_keys(idistort2, "uvScale", PARALLAX_KEYS)


def build_lens(app: Any, read: Any) -> None:
    """Builds the graph of "Lens distortion with STMap".

    Args:
        app: Natron's app.
        read: Read1, the plate.

    Raises:
        SystemExit: A node can't be created, set or connected, or the config
            lacks the raw colour space.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, LENS, 1400, -100, 800, 750)
    hold = create(
        app,
        "net.sf.openfx.FrameHold",
        "FrameHold1",
        HOLD,
        1500,
        0,
        {"firstFrame": FRAMES[0]},
    )
    connect(hold, "Source", read)
    maps = []
    for i, (label, direction) in enumerate(
        ((LENS_UNDISTORT, "Undistort"), (LENS_DISTORT, "Distort"))
    ):
        lens = create(
            app,
            "net.sf.openfx.LensDistortion",
            label,
            label,
            1500 + 300 * i,
            150,
            {"outputMode": "STMap", "direction": direction, "k1": LENS_K1},
        )
        connect(lens, "Source", hold)
        maps.append(lens)
    write = create(
        app,
        "fr.inria.built-in.Write",
        "WriteUndistortMap",
        WRITE_MAP,
        1500,
        300,
        {"filename": "[Project]/render/undistort_map.exr"},
    )
    tutorial_project.set_params(write, {"bitDepth": "32f"})
    tutorial_project.set_colorspace(write, RAW)
    connect(write, "Source", maps[0])
    undistort = create(
        app, "net.sf.openfx.STMap", "STMap2", UNDISTORT, 1700, 300
    )
    connect(undistort, "UV", maps[0])
    connect(undistort, "Source", read)
    redistort = create(
        app, "net.sf.openfx.STMap", "STMap3", REDISTORT, 1800, 450
    )
    connect(redistort, "UV", maps[1])
    connect(redistort, "Source", undistort)


def check(app: Any, path: str) -> None:
    """Loads the saved project again, checks it and renders its Write node.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, a node lost its settings, or
            the Write node renders no file.
    """
    loaded = tutorial_project.load_project(
        app,
        path,
        FORMAT,
        FRAMES,
        [
            READ,
            SHUFFLE,
            STMAP,
            TEXTURE,
            MULTIPLY,
            OVER,
            NOISE,
            IDISTORT1,
            DEPTH,
            PARALLAX_SHUFFLE_NODE,
            IDISTORT2,
            HOLD,
            LENS_UNDISTORT,
            LENS_DISTORT,
            UNDISTORT,
            REDISTORT,
            WRITE_MAP,
        ],
    )
    for label, values in (
        (READ, {"filename": "[Project]/" + SCREEN}),
        (SHUFFLE, SHUFFLE_SETTINGS),
        (STMAP, STMAP_SETTINGS),
        (MULTIPLY, {"operation": "multiply"}),
        (NOISE, NOISE_SETTINGS),
        (IDISTORT1, IDISTORT1_SETTINGS),
        (PARALLAX_SHUFFLE_NODE, PARALLAX_SHUFFLE),
        (HOLD, {"firstFrame": FRAMES[0]}),
        (
            LENS_UNDISTORT,
            {"outputMode": "STMap", "direction": "Undistort", "k1": LENS_K1},
        ),
        (
            LENS_DISTORT,
            {"outputMode": "STMap", "direction": "Distort", "k1": LENS_K1},
        ),
    ):
        tutorial_project.check_params(loaded, path, label, values)
    tutorial_project.check_keys(
        loaded, path, IDISTORT2, "uvScale", PARALLAX_KEYS
    )
    tutorial_project.check_writes(
        loaded,
        path,
        [
            (
                WRITE_MAP,
                "render/undistort_map.exr",
                RAW,
                {"bitDepth": "32f"},
                None,
            )
        ],
        FRAMES[0],
    )


def main() -> None:
    """Builds the project, saves it in the current folder and checks it."""
    tutorial_project.write_text("README.txt", README)
    tutorial_project.write_text(SCENE_SCRIPT, scene_script())
    for folder in FOLDERS:
        os.makedirs(folder, exist_ok=True)
    app = tutorial_project.natron_app()
    target = os.path.join(os.getcwd(), NAME + ".ntp")
    had_backup = tutorial_project.start_project(app, target)
    tutorial_project.set_format(app, FORMAT, SIZE)
    tutorial_project.set_frame_range(app, FRAMES)
    make_screen(app)
    read, texture = build_wrap(app)
    build_idistort(app, read, texture)
    build_lens(app, read)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
