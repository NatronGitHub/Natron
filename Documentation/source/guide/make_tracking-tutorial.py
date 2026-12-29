"""Makes the Natron projects of tutorials-tracking.rst.

NatronRenderer runs it headless, in the folder where the projects go:

    NatronRenderer -t <path to>/make_tracking-tutorial.py </dev/null

It saves two projects there, in Natron's default (binary) format:

- tracking-tutorial-start.ntp, the state of "Setting up the Tracker": Read1
  reads the plate, footage/plate.###.jpg, and Tracker1 has no track yet,
  with Motion Type None.
- tracking-tutorial-end.ntp, the state at the end of the page: the four
  tracks of "Placing the tracks", tracked over the 48 frames; Motion Type
  Match-Move, Transform Type CornerPin, Reference Frame 1; Read2 (the poster,
  footage/rose.jpg), PlacePoster, the CornerPin exported with Link, and
  Merge1, as in the page's node graph of the match-move.

Both have a "Make the plate" section, which makes the page's 48-frame plate
from the photograph of the page: ReadPhoto reads
footage/Building_Facade_in_Hong_Kong.jpg, the CornerPin CameraMove moves it as
a hand-held camera would, PlateCrop crops it to the 960x540 format, and
WritePlate renders footage/plate.###.jpg. Render WritePlate once, press
Read1's Reload button (Read1 reads the new frames only then), and follow the
page from Read1.

The tracks of the end project are not tracked here (the photograph is not
included): their positions are computed from the camera move, from the
page's positions at frame 1, so that they follow the facade exactly. It also
writes a README.txt and footage/README.txt.

The OpenFX plug-ins of openfx-misc must be in the plug-in path.
"""

from __future__ import annotations

import os
import sys
from typing import Any, Callable, Sequence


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

START = "tracking-tutorial-start"
END = "tracking-tutorial-end"
FORMAT = "Tracking"
SIZE = (960, 540)
FRAMES = (1, 48)
PHOTO = "footage/Building_Facade_in_Hong_Kong.jpg"
PHOTO_SIZE = (2000, 1273)
PLATE = "footage/plate.###.jpg"
POSTER = "footage/rose.jpg"
POSTER_SIZE = (5591, 3728)
README = """\
Tracking, stabilizing and match-moving: the Natron projects
===========================================================

These are the projects of the User Guide's tutorial "Tracking, stabilizing
and match-moving":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-tracking.html

- tracking-tutorial-start.ntp: the start of the page. Read1 reads the plate
  and Tracker1 has no track yet.
- tracking-tutorial-end.ntp: the end of the page. Tracker1 has the four
  tracks, set to Match-Move with a CornerPin, and the exported CornerPin1
  moves the poster (Read2, PlacePoster) over the plate in Merge1.

Open them in Natron 2.6 or later. The photographs are not included: put
them in the footage/ folder first (footage/README.txt says where to download
them). Then make the plate: in the "Make the plate" section, render
WritePlate (select it and press F7, or Render in its properties). It writes
the 48 frames footage/plate.001.jpg to footage/plate.048.jpg. Then press
the Reload button next to Read1's File parameter (or use File > Reload
Project): Read1 was made before the plate existed, and it reads the 48
frames only once it is reloaded.

The tracks of the end project were not tracked: their positions were
computed from the camera move of the plate (the CornerPin CameraMove), so
they follow the facade exactly. Track them again in Natron to see the
tracker at work: clear their animation and press Track Forward.
"""
FOOTAGE_README = """\
The footage of the tracking tutorial
====================================

The projects read two photographs, which are not included. Download them
from Wikimedia Commons and save them in this folder, under these names:

- Building_Facade_in_Hong_Kong.jpg: "Building Facade in Hong Kong" by
  Wilfredor, dedicated to the public domain (CC0 1.0), the original file
  (2000 x 1273 pixels):
  https://commons.wikimedia.org/wiki/File:Building_Facade_in_Hong_Kong.jpg
- rose.jpg: "Rose, Hot Pink" by Angelos @ Ottawa, dedicated to the public
  domain (Public Domain Mark 1.0), the original file (5591 x 3728 pixels):
  https://commons.wikimedia.org/wiki/File:Rose,_Hot_Pink_(52127660426).jpg

With a file of another size, select the node that reads it (ReadPhoto or
Read2), then the CornerPin after it (CameraMove or PlacePoster), and press
"Set to input rod" in its From tab.

WritePlate, in the "Make the plate" section of the projects, renders the
plate from the first photograph into this folder: plate.001.jpg to
plate.048.jpg. Read1 reads them.
"""

PHOTO_READ = "ReadPhoto"
CAMERA = "CameraMove"
CROP = "PlateCrop"
PLATE_WRITE = "WritePlate"
READ = "Read1"
TRACKER = "Tracker1"
POSTER_READ = "Read2"
PLACE = "PlacePoster"
EXPORTED = "CornerPin1"
MERGE = "Merge1"

# The camera move of the plate: the to points of CameraMove (bottom left,
# bottom right, top right, top left) at frames 1, 24 and 48, for the corners
# of the photograph. They were measured on the page's figure of frames 1, 24
# and 48: at frame 1, the photograph is resized to about half its size and
# framed on the facade; then the camera drifts, rolls and its perspective
# changes.
CAMERA_KEYS = (
    (1, ((-36.4, -67.1), (1021.4, -64.9), (1013.9, 611.5), (-34.0, 604.3))),
    (24, ((-56.0, -92.3), (1030.9, -73.9), (1005.0, 621.2), (-56.6, 596.7))),
    (48, ((-84.1, -62.9), (1039.1, -98.7), (1048.8, 622.3), (-57.8, 636.8))),
)
# The tracks at frame 1, in pixels from the bottom-left corner of the frame:
# a corner of each of three air conditioners and the bracket of the awning.
TRACKS = ((140.0, 362.0), (488.0, 373.0), (473.0, 62.0), (720.0, 110.0))
# The to points of PlacePoster at frame 1: the poster between the two lines
# of laundry, where the page's figure of the match-move shows it.
POSTER_CORNERS = (
    (461.0, 156.0),
    (612.0, 158.0),
    (612.0, 257.0),
    (461.0, 255.0),
)
# The photographs and the plate are JPEG files that are not there yet: the
# File Colorspace of the Read nodes, and of WritePlate, is set.
SRGB = ("sRGB D65", "sRGB")
# Read1's frame range is set: made while the plate is missing, it would read
# one frame, and keep that range once the plate is rendered.
PLATE_READ = {
    "filename": "[Project]/" + PLATE,
    "firstFrame": FRAMES[0],
    "lastFrame": FRAMES[1],
}
MATCH_MOVE = {
    "motionType": "Match-Move",
    "transformType": "CornerPin",
    "referenceFrame": 1,
    "exportLink": True,
}


def camera_keys(n: int) -> list[tuple[int, tuple[float, float]]]:
    """Returns the keys of a to point of the camera move.

    Args:
        n: The number of the point, 1 to 4.

    Returns:
        Its (frame, (x, y)) keys, as tutorial_project.set_keys takes them.
    """
    return [(frame, points[n - 1]) for frame, points in CAMERA_KEYS]


def corners(width: float, height: float) -> list[tuple[float, float]]:
    """Returns the corners of an image, in the order of the CornerPin.

    Args:
        width: The width of the image.
        height: Its height.

    Returns:
        The bottom-left, bottom-right, top-right and top-left corners.
    """
    return [(0.0, 0.0), (width, 0.0), (width, height), (0.0, height)]


def homography(
    src: Sequence[tuple[float, float]], dst: Sequence[tuple[float, float]]
) -> list[float]:
    """Returns the perspective transform that maps four points to four others.

    Args:
        src: The four points.
        dst: The four points where they go.

    Returns:
        The 3x3 matrix, by rows, with 1 as its last coefficient.

    Raises:
        SystemExit: Three of the points are aligned.
    """
    rows = []
    for (x, y), (u, v) in zip(src, dst):
        rows.append([x, y, 1.0, 0.0, 0.0, 0.0, -u * x, -u * y, u])
        rows.append([0.0, 0.0, 0.0, x, y, 1.0, -v * x, -v * y, v])
    # Gauss-Jordan elimination with partial pivoting.
    for col in range(8):
        pivot = max(range(col, 8), key=lambda r: abs(rows[r][col]))
        if abs(rows[pivot][col]) < 1e-12:
            raise SystemExit("the CornerPin points are aligned")
        rows[col], rows[pivot] = rows[pivot], rows[col]
        for r in range(8):
            if r != col:
                f = rows[r][col] / rows[col][col]
                rows[r] = [a - f * b for a, b in zip(rows[r], rows[col])]
    return [rows[i][8] / rows[i][i] for i in range(8)] + [1.0]


def invert(m: Sequence[float]) -> list[float]:
    """Returns the inverse of a 3x3 matrix, up to a scale.

    Args:
        m: The matrix, by rows.

    Returns:
        Its adjugate, by rows, which is its inverse times its determinant.
    """
    a, b, c, d, e, f, g, h, i = m
    return [
        e * i - f * h,
        c * h - b * i,
        b * f - c * e,
        f * g - d * i,
        a * i - c * g,
        c * d - a * f,
        d * h - e * g,
        b * g - a * h,
        a * e - b * d,
    ]


def apply(
    m: Sequence[float], point: tuple[float, float]
) -> tuple[float, float]:
    """Applies a perspective transform to a point.

    Args:
        m: The 3x3 matrix, by rows.
        point: The point.

    Returns:
        The transformed point.
    """
    x, y = point
    w = m[6] * x + m[7] * y + m[8]
    return ((m[0] * x + m[1] * y + m[2]) / w, (m[3] * x + m[4] * y + m[5]) / w)


def camera_to(camera: Any, frame: int) -> list[tuple[float, float]]:
    """Returns the to points of the camera move at a frame.

    Args:
        camera: The CornerPin CameraMove.
        frame: The frame.

    Returns:
        Its four to points, interpolated between its keys as Natron does.
    """
    points = []
    for n in range(1, 5):
        p = tutorial_project.param(camera, "to%d" % n)
        points.append((p.getValueAtTime(frame, 0), p.getValueAtTime(frame, 1)))
    return points


def make_plate(app: Any) -> Any:
    """Builds the "Make the plate" section.

    Args:
        app: Natron's app.

    Returns:
        The CornerPin CameraMove.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(app, None, "Make the plate", -400, -150, 300, 650)
    photo = create(
        app,
        "fr.inria.built-in.Read",
        PHOTO_READ,
        PHOTO_READ,
        -300,
        -50,
        {"filename": "[Project]/" + PHOTO},
    )
    tutorial_project.set_colorspace(photo, SRGB)
    camera = create(
        app, "net.sf.openfx.CornerPinPlugin", CAMERA, CAMERA, -300, 100
    )
    for n, point in enumerate(corners(*PHOTO_SIZE), 1):
        tutorial_project.set_params(camera, {"from%d" % n: point})
    for n in range(1, 5):
        tutorial_project.set_keys(camera, "to%d" % n, camera_keys(n))
    connect(camera, "Source", photo)
    crop = create(
        app,
        "net.sf.openfx.CropPlugin",
        CROP,
        CROP,
        -300,
        250,
        {"bottomLeft": (0.0, 0.0), "size": SIZE},
    )
    connect(crop, "Source", camera)
    write = create(
        app,
        "fr.inria.built-in.Write",
        PLATE_WRITE,
        PLATE_WRITE,
        -300,
        400,
        {"filename": "[Project]/" + PLATE},
    )
    tutorial_project.set_colorspace(write, SRGB)
    connect(write, "Source", crop)
    return camera


def build_start(app: Any) -> Any:
    """Builds the graph of "Setting up the Tracker": Read1 and Tracker1.

    Args:
        app: Natron's app.

    Returns:
        Read1.

    Raises:
        SystemExit: A node can't be created or connected.
    """
    read = tutorial_project.create(
        app, "fr.inria.built-in.Read", READ, READ, 0, 0, PLATE_READ
    )
    tutorial_project.set_colorspace(read, SRGB)
    tracker = tutorial_project.create(
        app, "fr.inria.built-in.Tracker", TRACKER, TRACKER, 0, 200
    )
    tutorial_project.connect(tracker, "Source", read)
    return read


def track_positions(camera: Any) -> list[list[tuple[float, float]]]:
    """Computes where the tracks are at every frame, from the camera move.

    A point of the facade at p at frame 1 is at H_f(H_1^-1(p)) at frame f,
    where H_f maps the photograph to the frame at frame f.

    Args:
        camera: The CornerPin CameraMove.

    Returns:
        For each track, its position at each frame of FRAMES.
    """
    src = corners(*PHOTO_SIZE)
    first = invert(homography(src, camera_to(camera, FRAMES[0])))
    photo_points = [apply(first, p) for p in TRACKS]
    positions: list[list[tuple[float, float]]] = [[] for _ in TRACKS]
    for frame in range(FRAMES[0], FRAMES[1] + 1):
        h = homography(src, camera_to(camera, frame))
        for track, point in zip(positions, photo_points):
            track.append(apply(h, point))
    return positions


def build_end(app: Any, camera: Any, read: Any) -> None:
    """Adds the tracks, the match-move and the poster of the end of the page.

    Args:
        app: Natron's app.
        camera: The CornerPin CameraMove.
        read: Read1.

    Raises:
        SystemExit: A node can't be created, set or connected, or the
            Tracker exports no CornerPin.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tracker = app.getNode(TRACKER)
    context = tracker.getTrackerContext()
    for positions in track_positions(camera):
        tutorial_project.set_keys(
            context.createTrack(),
            "centerPoint",
            list(enumerate(positions, FRAMES[0])),
        )
    tutorial_project.set_params(tracker, MATCH_MOVE)
    poster = create(
        app,
        "fr.inria.built-in.Read",
        POSTER_READ,
        POSTER_READ,
        250,
        0,
        {"filename": "[Project]/" + POSTER},
    )
    tutorial_project.set_colorspace(poster, SRGB)
    place = create(app, "net.sf.openfx.CornerPinPlugin", PLACE, PLACE, 250, 100)
    for n, (point, target) in enumerate(
        zip(corners(*POSTER_SIZE), POSTER_CORNERS), 1
    ):
        tutorial_project.set_params(
            place, {"from%d" % n: point, "to%d" % n: target}
        )
    connect(place, "Source", poster)
    before = {n.getScriptName() for n in app.getChildren()}
    tutorial_project.param(tracker, "export").trigger()
    new = [n for n in app.getChildren() if n.getScriptName() not in before]
    if len(new) != 1 or not new[0].setScriptName(EXPORTED):
        raise SystemExit("the Tracker exported %d nodes" % len(new))
    exported = new[0]
    exported.setPosition(250, 200)
    connect(exported, "Source", place)
    merge = create(app, "net.sf.openfx.MergePlugin", MERGE, MERGE, 0, 350)
    connect(merge, "A", exported)
    connect(merge, "B", read)


def save(app: Any, name: str, build: Callable[[], None]) -> str:
    """Saves the project, after building more of it.

    Args:
        app: Natron's app.
        name: The name of the .ntp file, without its extension.
        build: A function of no argument that builds the graph, called once
            [Project] is set.

    Returns:
        The path of the .ntp file.

    Raises:
        SystemExit: The project can't be built or saved.
    """
    target = os.path.join(os.getcwd(), name + ".ntp")
    had_backup = tutorial_project.start_project(app, target)
    build()
    tutorial_project.finish_project(app, target, had_backup)
    return target


def check_plate(loaded: Any, path: str) -> None:
    """Checks the "Make the plate" section and Read1 of a loaded project.

    Args:
        loaded: The app that holds the loaded project.
        path: The .ntp file, for the messages.

    Raises:
        SystemExit: A node lost its settings.
    """
    check = tutorial_project.check_params
    check(loaded, path, PHOTO_READ, {"filename": "[Project]/" + PHOTO})
    for n in range(1, 5):
        tutorial_project.check_keys(
            loaded, path, CAMERA, "to%d" % n, camera_keys(n)
        )
    check(loaded, path, CROP, {"bottomLeft": (0.0, 0.0), "size": SIZE})
    check(loaded, path, PLATE_WRITE, {"filename": "[Project]/" + PLATE})
    check(loaded, path, READ, PLATE_READ)
    for label in (PHOTO_READ, PLATE_WRITE, READ):
        tutorial_project.check_colorspace(loaded, path, label, SRGB)


def check_link(loaded: Any, path: str) -> None:
    """Checks that the exported CornerPin follows the Tracker.

    A link is not an expression, and Python can't read it: the check sets a
    to point of the Tracker at a frame and reads it in the CornerPin.

    Args:
        loaded: The app that holds the loaded project.
        path: The .ntp file, for the messages.

    Raises:
        SystemExit: The CornerPin does not follow the Tracker.
    """
    tracker = tutorial_project.node_by_label(loaded, TRACKER)
    exported = tutorial_project.node_by_label(loaded, EXPORTED)
    for n in range(1, 5):
        theirs = tutorial_project.param(tracker, "to%d" % n)
        ours = tutorial_project.param(exported, "to%d" % n)
        frame = FRAMES[1]
        theirs.setValueAtTime(12345.0 + n, frame, 0)
        if ours.getValueAtTime(frame, 0) != 12345.0 + n:
            raise SystemExit(
                "%s: to%d of %s is not linked to %s"
                % (path, n, EXPORTED, TRACKER)
            )


def check(app: Any, start: str, end: str) -> None:
    """Loads the saved projects again and checks them.

    Args:
        app: Natron's app.
        start: The start .ntp file.
        end: The end .ntp file.

    Raises:
        SystemExit: A project does not load, a node lost its settings, the
            tracks don't follow the facade, or the exported CornerPin is not
            linked to the Tracker.
    """
    plate = [PHOTO_READ, CAMERA, CROP, PLATE_WRITE, READ, TRACKER]
    loaded = tutorial_project.load_project(
        app, start, FORMAT, FRAMES, labels=plate
    )
    check_plate(loaded, start)
    tracker = tutorial_project.node_by_label(loaded, TRACKER)
    if tracker.getTrackerContext().getAllTracks():
        raise SystemExit("%s: %s has tracks" % (start, TRACKER))
    tutorial_project.check_params(
        loaded, start, TRACKER, {"motionType": "None"}
    )
    loaded = tutorial_project.load_project(
        app,
        end,
        FORMAT,
        FRAMES,
        labels=plate + [POSTER_READ, PLACE, EXPORTED, MERGE],
    )
    check_plate(loaded, end)
    tracker = tutorial_project.node_by_label(loaded, TRACKER)
    tracks = tracker.getTrackerContext().getAllTracks()
    if len(tracks) != len(TRACKS):
        raise SystemExit("%s: %s has %d tracks" % (end, TRACKER, len(tracks)))
    expected = track_positions(tutorial_project.node_by_label(loaded, CAMERA))
    for track, positions in zip(tracks, expected):
        center = tutorial_project.param(track, "centerPoint")
        for frame, (x, y) in enumerate(positions, FRAMES[0]):
            got = (
                center.getValueAtTime(frame, 0),
                center.getValueAtTime(frame, 1),
            )
            if abs(got[0] - x) > 1e-3 or abs(got[1] - y) > 1e-3:
                raise SystemExit(
                    "%s: a track is at %s at frame %d" % (end, got, frame)
                )
    tutorial_project.check_params(loaded, end, TRACKER, MATCH_MOVE)
    # The tracks follow one perspective transform: the fitted CornerPin
    # leaves them where they are.
    error = tutorial_project.param(tracker, "fittingError")
    worst = max(
        error.getValueAtTime(f) for f in range(FRAMES[0], FRAMES[1] + 1)
    )
    if worst > 0.05:
        raise SystemExit("%s: the fitting error reaches %g px" % (end, worst))
    check_link(loaded, end)
    for n, (point, target) in enumerate(
        zip(corners(*POSTER_SIZE), POSTER_CORNERS), 1
    ):
        tutorial_project.check_params(
            loaded, end, PLACE, {"from%d" % n: point, "to%d" % n: target}
        )
    tutorial_project.check_params(
        loaded, end, POSTER_READ, {"filename": "[Project]/" + POSTER}
    )
    tutorial_project.check_colorspace(loaded, end, POSTER_READ, SRGB)


def main() -> None:
    """Builds both projects, saves them in the current folder, checks them."""
    tutorial_project.write_text("README.txt", README)
    os.makedirs("footage", exist_ok=True)
    tutorial_project.write_text(
        os.path.join("footage", "README.txt"), FOOTAGE_README
    )
    app = tutorial_project.natron_app()
    print(
        "Read1 reads the plate that WritePlate renders, which this generator"
        " doesn't render: Read1's \"Cannot load frame\" messages are expected.",
        flush=True,
    )
    state: dict[str, Any] = {}

    def first() -> None:
        tutorial_project.set_format(app, FORMAT, SIZE)
        tutorial_project.set_frame_range(app, FRAMES)
        state["camera"] = make_plate(app)
        state["read"] = build_start(app)

    start = save(app, START, first)
    end = save(app, END, lambda: build_end(app, state["camera"], state["read"]))
    check(app, start, end)
    print("saved %s and %s" % (start, end))


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
