"""Makes the Natron project of tutorials-motiongraphics.rst.

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_motiongraphics-tutorial.py </dev/null

It saves motiongraphics-tutorial.ntp there, in Natron's default (binary)
format, with one Backdrop per section of the page, and a README.txt:

- "Revealing a title behind a line": the page's graph, Text1, Transform1
  (Translate animated from below the line at frame 1 to its place at frame
  20), Merge1 over a background, masked by Rectangle1 (everything above the
  line), and the line, an 8-pixel high Rectangle merged over it (Merge2);
- "A smooth wiggle and a slow flicker": a Text node, a Transform whose
  Translate has the page's snoise expressions, and a Grade whose Multiply
  has the page's flicker expression in all its dimensions;
- "Evolving clouds and smoke": SeNoise with a Z Slope of 0.02 and an
  animated Translate (the clouds drift), coloured by a Grade;
- "Squash and stretch": a Radial ball, a Transform that squashes and
  stretches it (its Center on the ground, Scale animated in x and y) and a
  second Transform for the bounce;
- "A zoom transition": two shots (ColorBars and a CheckerBoard), each
  through a Transform that zooms (Scale from 1 to 3 over the last 6 frames
  of the first shot, from 0.3 to 1 over the first 6 frames of the second),
  with Motion Blur 1, joined by a Dissolve whose Which goes from 0 to 1
  over 3 frames in the middle of the zoom.

The page has no footage: every image comes from generators. The project
is 48 frames long, in HD.

The OpenFX plug-ins of openfx-misc and openfx-arena (Text) must be in the
plug-in path.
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

NAME = "motiongraphics-tutorial"
FORMAT = "HD"
FRAMES = (1, 48)
README = """\
Motion graphics basics: the Natron project
==========================================

This is the project of the User Guide's tutorial "Motion graphics basics":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-motiongraphics.html

Open motiongraphics-tutorial.ntp in Natron 2.6 or later. Its Backdrops are
the sections of the page: "Revealing a title behind a line", "A smooth
wiggle and a slow flicker", "Evolving clouds and smoke", "Squash and
stretch" and "A zoom transition". Every image comes from generators: there
is no footage to download.

Connect the Viewer to the last node of a section and play the 48 frames.
The Curve Editor and the Dope Sheet only show the nodes whose properties
panel is open.
"""

REVEAL = "Revealing a title behind a line"
WIGGLE = "A smooth wiggle and a slow flicker"
CLOUDS = "Evolving clouds and smoke"
SQUASH = "Squash and stretch"
ZOOM = "A zoom transition"

# Revealing a title: the line is 8 pixels high, its bottom at LINE_Y; the
# title rises from below it to 20 pixels above it. The Center of a Text node
# is the top left of the text, which is about 1000 by 80 pixels here.
LINE_Y = 466.0
TITLE = {"text": "MOTION GRAPHICS", "size": 80, "center": (460.0, 600.0)}
TITLE_MOVE = ((1, -160.0), (20, 0.0))
BACKGROUND_COLOR = (0.02, 0.03, 0.06, 1.0)
# A smooth wiggle and a slow flicker: the expressions of the page.
WIGGLE_X = "30 * NatronEngine.ExprUtils.snoise((frame * 0.1, 0.0, 0.0))"
WIGGLE_Y = "30 * NatronEngine.ExprUtils.snoise((frame * 0.1, 7.0, 0.0))"
FLICKER = "1 + 0.4 * NatronEngine.ExprUtils.snoise((frame * 0.05, 3.0, 0.0))"
# Evolving clouds: a Z Slope for a slow evolution, a Translate for a drift.
CLOUD_NOISE = {"noiseZSlope": 0.02, "fbmOctaves": 8}
CLOUD_DRIFT = ((1, (0.0, 0.0)), (48, (240.0, 0.0)))
CLOUD_COLOR = {"white": (0.95, 0.97, 1.0, 1.0), "black": (0.2, 0.35, 0.6, 1.0)}
# Squash and stretch: the ball rests on y = GROUND, the Center of the
# squash; Scale (x, y) and the height of the bounce by frame.
GROUND = 100.0
BALL = {
    "bottomLeft": (860.0, GROUND),
    "size": (200.0, 200.0),
    "softness": 0.0,
    "color1": (0.9, 0.35, 0.1, 1.0),
}
SQUASH_KEYS = (
    (1, (1.0, 1.0)),
    (7, (0.9, 1.15)),
    (10, (1.3, 0.7)),
    (13, (0.9, 1.15)),
    (19, (1.0, 1.0)),
)
BOUNCE_KEYS = ((1, 500.0), (10, 0.0), (19, 500.0))
# A zoom transition: the first shot zooms in over frames 19 to 24, the
# second one over frames 25 to 30, the Dissolve goes from 0 to 1 over
# frames 23 to 26.
ZOOM_OUT_KEYS = ((19, 1.0), (24, 3.0))
ZOOM_IN_KEYS = ((25, 0.3), (30, 1.0))
DISSOLVE_KEYS = ((23, 0.0), (26, 1.0))

TEXT1 = "Text1"
TRANSFORM1 = "Transform1"
RECTANGLE1 = "Rectangle1"
MERGE1 = "Merge1"
LINE = "Line"
MERGE2 = "Merge2"
LOGO_MOVE = "Transform (wiggle)"
FLICKER_GRADE = "Grade (flicker)"
CLOUD_NODE = "SeNoise (clouds)"
SQUASH_NODE = "Transform (squash and stretch)"
BOUNCE_NODE = "Transform (bounce)"
ZOOM_OUT = "Transform (zoom, shot 1)"
ZOOM_IN = "Transform (zoom, shot 2)"
DISSOLVE = "Dissolve1"


def build_reveal(app: Any) -> None:
    """Builds the graph of "Revealing a title behind a line".

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, REVEAL, -100, -100, 700, 750)
    text = create(app, "net.fxarena.openfx.Text", "Text1", TEXT1, 0, 0, TITLE)
    move = create(
        app, "net.sf.openfx.TransformPlugin", "Transform1", TRANSFORM1, 0, 150
    )
    connect(move, "Source", text)
    tutorial_project.set_keys(
        move, "translate", [(f, (0.0, y)) for f, y in TITLE_MOVE]
    )
    background = create(
        app,
        "net.sf.openfx.ConstantPlugin",
        "Background",
        "Background",
        200,
        150,
        {"color": BACKGROUND_COLOR},
    )
    above = create(
        app,
        "net.sf.openfx.Rectangle",
        "Rectangle1",
        RECTANGLE1,
        400,
        150,
        {"bottomLeft": (0.0, LINE_Y + 8), "size": (1920.0, 1080.0 - LINE_Y)},
    )
    merge = create(app, "net.sf.openfx.MergePlugin", "Merge1", MERGE1, 100, 300)
    connect(merge, "A", move)
    connect(merge, "B", background)
    connect(merge, "Mask", above)
    line = create(
        app,
        "net.sf.openfx.Rectangle",
        "Line",
        LINE,
        350,
        300,
        {"bottomLeft": (0.0, LINE_Y), "size": (1920.0, 8.0)},
    )
    merge2 = create(
        app, "net.sf.openfx.MergePlugin", "Merge2", MERGE2, 100, 450
    )
    connect(merge2, "B", merge)
    connect(merge2, "A", line)


def build_wiggle(app: Any) -> None:
    """Builds the graph of "A smooth wiggle and a slow flicker".

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected, or an
            expression is refused.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, WIGGLE, 650, -100, 400, 600)
    logo = create(
        app,
        "net.fxarena.openfx.Text",
        "Logo",
        "Logo",
        750,
        0,
        {"text": "LOGO", "size": 160, "center": (700.0, 620.0)},
    )
    move = create(
        app,
        "net.sf.openfx.TransformPlugin",
        "TransformWiggle",
        LOGO_MOVE,
        750,
        150,
    )
    connect(move, "Source", logo)
    translate = tutorial_project.param(move, "translate")
    for dimension, expression in enumerate((WIGGLE_X, WIGGLE_Y)):
        if not translate.setExpression(expression, False, dimension):
            raise SystemExit("cannot set the expression %s" % expression)
    grade = create(
        app,
        "net.sf.openfx.GradePlugin",
        "GradeFlicker",
        FLICKER_GRADE,
        750,
        300,
    )
    connect(grade, "Source", move)
    multiply = tutorial_project.param(grade, "multiply")
    for dimension in range(multiply.getNumDimensions()):
        if not multiply.setExpression(FLICKER, False, dimension):
            raise SystemExit("cannot set the expression %s" % FLICKER)


def build_clouds(app: Any) -> None:
    """Builds the graph of "Evolving clouds and smoke".

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    tutorial_project.section(app, None, CLOUDS, 1100, -100, 400, 450)
    noise = create(
        app,
        "net.sf.openfx.SeNoise",
        "Clouds",
        CLOUD_NODE,
        1200,
        0,
        CLOUD_NOISE,
    )
    tutorial_project.set_keys(noise, "transformTranslate", CLOUD_DRIFT)
    grade = create(
        app,
        "net.sf.openfx.GradePlugin",
        "GradeClouds",
        "Grade (sky colour)",
        1200,
        150,
        CLOUD_COLOR,
    )
    tutorial_project.connect(grade, "Source", noise)


def build_squash(app: Any) -> None:
    """Builds the graph of "Squash and stretch".

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, SQUASH, 1550, -100, 400, 600)
    ball = create(app, "net.sf.openfx.Radial", "Ball", "Ball", 1650, 0, BALL)
    squash = create(
        app,
        "net.sf.openfx.TransformPlugin",
        "TransformSquash",
        SQUASH_NODE,
        1650,
        150,
        {"center": (960.0, GROUND), "uniform": False},
    )
    connect(squash, "Source", ball)
    tutorial_project.set_keys(squash, "scale", SQUASH_KEYS)
    bounce = create(
        app,
        "net.sf.openfx.TransformPlugin",
        "TransformBounce",
        BOUNCE_NODE,
        1650,
        300,
    )
    connect(bounce, "Source", squash)
    tutorial_project.set_keys(
        bounce, "translate", [(f, (0.0, y)) for f, y in BOUNCE_KEYS]
    )


def build_zoom(app: Any) -> None:
    """Builds the graph of "A zoom transition".

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, ZOOM, 2000, -100, 600, 600)
    shot1 = create(app, "net.sf.openfx.ColorBars", "Shot1", "Shot 1", 2100, 0)
    shot2 = create(
        app, "net.sf.openfx.CheckerBoardPlugin", "Shot2", "Shot 2", 2350, 0
    )
    dissolve = create(
        app, "net.sf.openfx.DissolvePlugin", "Dissolve1", DISSOLVE, 2225, 300
    )
    for i, (shot, name, label, keys) in enumerate(
        (
            (shot1, "TransformZoom1", ZOOM_OUT, ZOOM_OUT_KEYS),
            (shot2, "TransformZoom2", ZOOM_IN, ZOOM_IN_KEYS),
        )
    ):
        zoom = create(
            app,
            "net.sf.openfx.TransformPlugin",
            name,
            label,
            2100 + 250 * i,
            150,
            {"motionBlur": 1.0},
        )
        connect(zoom, "Source", shot)
        tutorial_project.set_keys(zoom, "scale", [(f, (s, s)) for f, s in keys])
        connect(dissolve, str(i), zoom)
    tutorial_project.set_keys(dissolve, "which", DISSOLVE_KEYS)


def check(app: Any, path: str) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, or a node lost its settings,
            its animation or its expressions.
    """
    loaded = tutorial_project.load_project(
        app,
        path,
        FORMAT,
        FRAMES,
        [
            TEXT1,
            TRANSFORM1,
            RECTANGLE1,
            MERGE1,
            LINE,
            MERGE2,
            LOGO_MOVE,
            FLICKER_GRADE,
            CLOUD_NODE,
            SQUASH_NODE,
            BOUNCE_NODE,
            ZOOM_OUT,
            ZOOM_IN,
            DISSOLVE,
        ],
    )
    tutorial_project.check_keys(
        loaded,
        path,
        TRANSFORM1,
        "translate",
        [(f, (0.0, y)) for f, y in TITLE_MOVE],
    )
    tutorial_project.check_keys(
        loaded, path, CLOUD_NODE, "transformTranslate", CLOUD_DRIFT
    )
    tutorial_project.check_keys(loaded, path, SQUASH_NODE, "scale", SQUASH_KEYS)
    tutorial_project.check_keys(
        loaded,
        path,
        BOUNCE_NODE,
        "translate",
        [(f, (0.0, y)) for f, y in BOUNCE_KEYS],
    )
    tutorial_project.check_keys(
        loaded, path, ZOOM_OUT, "scale", [(f, (s, s)) for f, s in ZOOM_OUT_KEYS]
    )
    tutorial_project.check_keys(
        loaded, path, ZOOM_IN, "scale", [(f, (s, s)) for f, s in ZOOM_IN_KEYS]
    )
    tutorial_project.check_keys(loaded, path, DISSOLVE, "which", DISSOLVE_KEYS)
    tutorial_project.check_params(loaded, path, CLOUD_NODE, CLOUD_NOISE)
    # without uniform off, the x and y Scale keys of the squash are one
    tutorial_project.check_params(loaded, path, SQUASH_NODE, {"uniform": False})
    # an expression per dimension, or one string for every dimension
    expressions = (
        (LOGO_MOVE, "translate", (WIGGLE_X, WIGGLE_Y)),
        (FLICKER_GRADE, "multiply", FLICKER),
    )
    for label, name, wanted in expressions:
        p = tutorial_project.param(
            tutorial_project.node_by_label(loaded, label), name
        )
        if isinstance(wanted, str):
            wanted = (wanted,) * p.getNumDimensions()
        for dimension, expression in enumerate(wanted):
            got = p.getExpression(dimension)[0]
            if got != expression:
                raise SystemExit(
                    "%s: %s.%s has the expression %r in dimension %d"
                    % (path, label, name, got, dimension)
                )


def main() -> None:
    """Builds the project, saves it in the current folder and checks it."""
    tutorial_project.write_text("README.txt", README)
    app = tutorial_project.natron_app()
    target = os.path.join(os.getcwd(), NAME + ".ntp")
    had_backup = tutorial_project.start_project(app, target)
    tutorial_project.set_format(app, FORMAT)
    tutorial_project.set_frame_range(app, FRAMES)
    build_reveal(app)
    build_wiggle(app)
    build_clouds(app)
    build_squash(app)
    build_zoom(app)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
