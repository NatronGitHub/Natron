"""Makes the Natron project of the Hugin tutorial (tutorials-hugin.rst).

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_hugin-tutorial.py </dev/null

The page rebuilds a Hugin panorama in Natron from the values of its
PanoTools project (a .pto file). The script does it for a sample project of
three rectilinear photos, project.pto, which it writes next to the Natron
project; its values are made up for this example (a 3000 by 1500 panorama of
100 degrees, three photos of 50 degrees, 35 degrees apart, sharing one
lens). The photos are not included: put your own in the images/ folder,
under the names of the .pto (IMG_0001.jpg...), and copy the values of your
own .pto into the nodes, as the page says.

It saves hugin-tutorial.ntp, in Natron's default (binary) format, with the
graph of the page's "Building the panorama in Natron" section, and a
README.txt that says where the reader's photos go:

- the output format is the size of the panorama (w and h of the p line);
- for each image (i line), a Read node (Output Components RGBA), a
  LensDistortion node (Model PanoTools, Direction Undistort, a to t from the
  i line), a Roto node, and a Card3D node (card Transform Order STR, card
  Rotation Order ZXY, card Rotate (p, -y, -r), Lens-In H.Aperture
  2*tan(v*pi/360));
- the camera is set in the first Card3D node (Enable Camera, Focal Length 1,
  Horiz. Aperture 2*tan(v*pi/360) with the v of the p line), and the other
  Card3D nodes link Enable Camera, Focal Length, Horiz. Aperture and Cam
  Rotate to it, as Copy Link and Paste Link do;
- a Merge node puts the first Card3D on B, the second on A, the third on A2.

The images share one lens (their i lines link a to t to image 0), so the
LensDistortion nodes of the second and third images link their a to t to
the first one, as clones would share them. The Roto nodes of the second and
third images have Premultiply checked and only A processed, as the page's
"Drawing the masks" section says; their shapes are left to draw, since they
depend on the photos.

The OpenFX plug-ins of openfx-misc and openfx-io must be in the plug-in path.
"""

from __future__ import annotations

import math
import os
import re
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

NAME = "hugin-tutorial"
FORMAT = "Panorama"
PTO = "project.pto"
IMAGES = "images"
# The sample PanoTools project: its values are made up for this example.
SAMPLE_PTO = """\
# A sample PanoTools project for Natron's Hugin tutorial: three rectilinear
# photos, 35 degrees apart, with one lens. The values are made up.
p f0 w3000 h1500 v100 E0 R0 n"TIFF_m c:LZW"
m i0
i w2000 h1500 f0 v50 Ra0 Rb0 Rc0 Rd0 Re0 Eev0 Er1 Eb1 r0.4 p-1.2 y-35 \
TrX0 TrY0 TrZ0 j0 a0 b-0.012 c0 d0 e0 g0 t0 Va1 Vb0 Vc0 Vd0 Vx0 Vy0 \
n"IMG_0001.jpg"
i w2000 h1500 f0 v=0 Ra=0 Rb=0 Rc=0 Rd=0 Re=0 Eev0 Er1 Eb1 r0 p0 y0 \
TrX0 TrY0 TrZ0 j0 a=0 b=0 c=0 d=0 e=0 g=0 t=0 Va=0 Vb=0 Vc=0 Vd=0 Vx=0 Vy=0 \
n"IMG_0002.jpg"
i w2000 h1500 f0 v=0 Ra=0 Rb=0 Rc=0 Rd=0 Re=0 Eev0 Er1 Eb1 r-0.6 p0.8 y35 \
TrX0 TrY0 TrZ0 j0 a=0 b=0 c=0 d=0 e=0 g=0 t=0 Va=0 Vb=0 Vc=0 Vd=0 Vx=0 Vy=0 \
n"IMG_0003.jpg"
"""
# The lens distortion parameters of an i line, and the LensDistortion
# parameters that take them.
LENS = ("a", "b", "c", "d", "e", "g", "t")
# The camera parameters that the other Card3D nodes link to the first one.
CAMERA = ("camEnable", "camfocal", "camhaperture", "camRotate")
TOKEN = re.compile(r'[A-Za-z]+(?:=\d+|"[^"]*"|\S*)')
VALUE = re.compile(r"([A-Za-z]+)(=?)(.*)")
MERGE = "Merge"
# The photographs are not there yet: their File Colorspace is set.
SRGB = ("sRGB D65", "sRGB")
README = """\
Hugin tutorial: the Natron project
==================================

This is the project of the User Guide's tutorial "Using Hugin (PanoTools)
projects in Natron":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-hugin.html

Open hugin-tutorial.ntp in Natron 2.6 or later.

- project.pto is a sample PanoTools project, made up for this example: three
  photos of 50 degrees, 35 degrees apart, in a panorama of 100 degrees. The
  Natron project holds its values, set as the page says.
- images/ is empty: the photos are not included. Put your own photos there,
  under the names of project.pto (IMG_0001.jpg, IMG_0002.jpg,
  IMG_0003.jpg), or choose your files in the Read nodes; then copy the
  values of your own .pto into the nodes, as the page says, and draw the
  masks in the Roto nodes.
"""


def parse_line(line: str) -> dict[str, str]:
    """Returns the values of a p or i line of a PanoTools project.

    Args:
        line: The line, without its first letter.

    Returns:
        The values by name, as written: a number, "=N" for a value linked to
        image N, or a quoted string.
    """
    values = {}
    for token in TOKEN.findall(line):
        match = VALUE.fullmatch(token)
        if match is not None:
            name, link, value = match.groups()
            values[name] = "=" + value if link else value.strip('"')
    return values


def parse_pto(text: str) -> tuple[dict[str, str], list[dict[str, Any]]]:
    """Reads the p line and the i lines of a PanoTools project.

    Args:
        text: The .pto file.

    Returns:
        The values of the p line, and those of each image, with the linked
        values ("v=0") replaced by those of the image they link to and
        marked in the "linked" entry (a set of names).

    Raises:
        SystemExit: The project has no p line, or a value links to an image
            that is not before it.
    """
    panorama = None
    images: list[dict[str, Any]] = []
    for line in text.splitlines():
        if line.startswith("p "):
            panorama = parse_line(line[2:])
        elif line.startswith("i "):
            raw = parse_line(line[2:])
            image: dict[str, Any] = {"linked": set()}
            for name, value in raw.items():
                if value.startswith("="):
                    source = int(value[1:])
                    if source >= len(images):
                        raise SystemExit(
                            "%s links to image %d" % (name, source)
                        )
                    image[name] = images[source][name]
                    image["linked"].add(name)
                else:
                    image[name] = value if name == "n" else float(value)
            images.append(image)
    if panorama is None:
        raise SystemExit("the PanoTools project has no p line")
    return panorama, images


def aperture(fov: float) -> float:
    """Returns the aperture of a field of view, for a focal length of 1.

    Args:
        fov: The horizontal field of view, in degrees.

    Returns:
        2*tan(v*pi/360), as the page gives it.
    """
    return 2 * math.tan(fov * math.pi / 360)


def build(
    app: Any, panorama: dict[str, str], images: list[dict[str, Any]]
) -> None:
    """Builds the graph of the page's "Building the panorama" section.

    Args:
        app: Natron's app.
        panorama: The values of the p line.
        images: The values of the i lines.

    Raises:
        SystemExit: A node can't be created, set, linked or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    param = tutorial_project.param
    tutorial_project.section(
        app,
        None,
        "Building the panorama in Natron",
        -100,
        -100,
        300 * len(images) + 100,
        1000,
    )
    merge = create(
        app,
        "net.sf.openfx.MergePlugin",
        None,
        MERGE,
        300 * (len(images) // 2),
        750,
    )
    first_lens = first_card = None
    for n, image in enumerate(images):
        x = 300 * n
        read = create(
            app,
            "fr.inria.built-in.Read",
            None,
            "Read %s" % image["n"],
            x,
            0,
            {"filename": "[Project]/%s/%s" % (IMAGES, image["n"])},
        )
        tutorial_project.set_params(read, {"outputComponents": "RGBA"})
        tutorial_project.set_colorspace(read, SRGB)
        lens = create(
            app,
            "net.sf.openfx.LensDistortion",
            None,
            "LensDistortion %d" % n,
            x,
            150,
            {"model": "panotools", "direction": "Undistort"},
        )
        connect(lens, "Source", read)
        for name in LENS:
            if first_lens is not None and name in image["linked"]:
                param(lens, "pt_" + name).slaveTo(
                    param(first_lens, "pt_" + name), 0, 0
                )
            else:
                param(lens, "pt_" + name).set(image[name])
        first_lens = first_lens or lens
        roto = create(
            app,
            "fr.inria.built-in.Roto",
            None,
            "Roto %d" % n,
            x,
            300,
            # No Clip: the undistorted image goes past its format, which Clip To Format would cut
            {"premultiply": n > 0, "clipType": "none"},
        )
        connect(roto, "Bg", lens)
        card = create(
            app,
            "net.sf.openfx.Card3D",
            None,
            "Card3D %d" % n,
            x,
            450,
            {
                "cardXformOrder": "str",
                "cardRotOrder": "zxy",
                "format": "project",
                "cardRotate": (image["p"], -image["y"], -image["r"]),
                "lensInHAperture": aperture(image["v"]),
            },
        )
        connect(card, "Source", roto)
        if first_card is None:
            first_card = card
            tutorial_project.set_params(
                card,
                {
                    "camEnable": True,
                    "camfocal": 1.0,
                    "camhaperture": aperture(float(panorama["v"])),
                },
            )
        else:
            for name in CAMERA:
                link, master = param(card, name), param(first_card, name)
                for dimension in range(link.getNumDimensions()):
                    link.slaveTo(master, dimension, dimension)
        connect(merge, "B" if n == 0 else "A" if n == 1 else "A%d" % n, card)


def check(app: Any, path: str, images: list[dict[str, Any]]) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.
        images: The values of the i lines.

    Raises:
        SystemExit: The project does not load, or a node lost its settings
            or its links.
    """
    labels = [MERGE]
    for n, image in enumerate(images):
        labels += ["Read %s" % image["n"], "LensDistortion %d" % n]
        labels += ["Roto %d" % n, "Card3D %d" % n]
    loaded = tutorial_project.load_project(app, path, FORMAT, labels=labels)
    first = tutorial_project.node_by_label(loaded, "Card3D 0")
    # a change of the first camera reaches the linked ones
    tutorial_project.param(first, "camfocal").set(2.0)
    for n, image in enumerate(images):
        card = tutorial_project.node_by_label(loaded, "Card3D %d" % n)
        if tutorial_project.param(card, "camfocal").getValue() != 2.0:
            raise SystemExit("%s: Card3D %d lost its camera link" % (path, n))
        rotate = tutorial_project.param(card, "cardRotate")
        got = tuple(round(rotate.getValue(i), 6) for i in range(3))
        want = tuple(
            round(v, 6) for v in (image["p"], -image["y"], -image["r"])
        )
        if got != want:
            raise SystemExit("%s: Card3D %d Rotate is %s" % (path, n, got))
        tutorial_project.check_colorspace(
            loaded, path, "Read %s" % image["n"], SRGB
        )
        roto = tutorial_project.node_by_label(loaded, "Roto %d" % n)
        if tutorial_project.param(roto, "clipType").getValue() != 0:
            raise SystemExit("%s: Roto %d clips its output" % (path, n))
        lens = tutorial_project.node_by_label(loaded, "LensDistortion %d" % n)
        got_b = tutorial_project.param(lens, "pt_b").getValue()
        if round(got_b, 6) != round(image["b"], 6):
            raise SystemExit("%s: LensDistortion %d b is %s" % (path, n, got_b))
    # a change of the first lens reaches the linked ones
    first_lens = tutorial_project.node_by_label(loaded, "LensDistortion 0")
    tutorial_project.param(first_lens, "pt_b").set(-0.5)
    for n, image in enumerate(images):
        lens = tutorial_project.node_by_label(loaded, "LensDistortion %d" % n)
        got_b = tutorial_project.param(lens, "pt_b").getValue()
        if ("b" in image["linked"] or n == 0) != (got_b == -0.5):
            raise SystemExit("%s: LensDistortion %d lost its link" % (path, n))


def main() -> None:
    """Writes the sample .pto, builds the project, saves it and checks it."""
    panorama, images = parse_pto(SAMPLE_PTO)
    tutorial_project.write_text("README.txt", README)
    tutorial_project.write_text(PTO, SAMPLE_PTO)
    os.makedirs(IMAGES, exist_ok=True)
    app = tutorial_project.natron_app()
    target = os.path.join(os.getcwd(), NAME + ".ntp")
    had_backup = tutorial_project.start_project(app, target)
    tutorial_project.set_format(
        app, FORMAT, (int(panorama["w"]), int(panorama["h"]))
    )
    build(app, panorama, images)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target, images)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
