"""Makes the Natron project of the vector graphics tutorial (svgworkflow).

NatronRenderer runs it headless, in the folder where the project goes:

    NatronRenderer -t <path to>/make_svgworkflow-tutorial.py </dev/null

The page (tutorials-svgworkflow.rst) uses two versions of one drawing, the
words "SVG GONE WILD" in white on red. The script writes both, with simple
block letters (each letter one path made of squares), a 640 by 360 px
document and a red background rectangle, which, not being a path, gets no
image layer of its own. Their ids are those of the page's layer menus
(svgworkflow_05.png and svgworkflow_06.png):

- SVG_Gone_Wild.svg: one Inkscape layer per word, layer1 (SVG), layer2
  (GONE) and layer3 (WILD); the letters are paths without ids, so each word
  is one image layer;
- SVG_Gone_Wild-Paths.svg: the same layers, with the letters of SVG in a
  group, SVG_Grp, and named Letter_S, Letter_V and Letter_G, so that each
  of them is an image layer too.

It saves svgworkflow-tutorial.ntp, in Natron's default (binary) format, with
the node graph of the page's last screenshot (svgworkflow_10.png), and a
README.txt:

- Read1 reads SVG_Gone_Wild.svg; three Shuffle nodes (SVG Layer, GONE Layer,
  WILD Layer) each copy the image layer of one word to the Color layer;
  each is followed by a Transform node (left at its defaults, to animate the
  word), and two Merge nodes (over) put them together.
- Read2 reads SVG_Gone_Wild-Paths.svg, and a Merge node (over) puts its
  Letter_S, Letter_V and Letter_G layers, chosen by the A, A2 and A3 Layer
  menus, over a Solid node.

Once the project is saved and loaded again, the script renders Merge2 and
Merge3 to scratch PNG files outside the project's folder and checks the
pixels of a few letter cells, of the gaps between them and of the
background, so that it fails if the plug-ins can't read the drawings (as
ReadSVG did under Natron's default colour configuration, when it chose a
colour space that the configuration doesn't have) or the image layers are
not those that the nodes choose.

Two differences with the screenshot: the Shuffle nodes take Read1 on their
B input, not A, because the Shuffle of Natron 2.6 fails to render while its
B input is not connected; and the two Viewer nodes are left out, since
NatronRenderer makes no viewer.

The OpenFX plug-ins of openfx-misc and openfx-arena (ReadSVG) must be in the
plug-in path.
"""

from __future__ import annotations

import os
import struct
import sys
import tempfile
import zlib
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

NAME = "svgworkflow-tutorial"
FORMAT = "SVG_Gone_Wild"
SIZE = (640, 360)
GROUPED = "SVG_Gone_Wild.svg"
PATHS = "SVG_Gone_Wild-Paths.svg"
WORDS = ("SVG", "GONE", "WILD")
# The letters of the words, 5 by 7 cells each, "#" for a filled cell.
FONT = {
    "S": (" ####", "#    ", "#    ", " ### ", "    #", "    #", "#### "),
    "V": ("#   #", "#   #", "#   #", "#   #", "#   #", " # # ", "  #  "),
    "G": (" ####", "#    ", "#    ", "# ###", "#   #", "#   #", " ####"),
    "O": (" ### ", "#   #", "#   #", "#   #", "#   #", "#   #", " ### "),
    "N": ("#   #", "##  #", "# # #", "#  ##", "#   #", "#   #", "#   #"),
    "E": ("#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#####"),
    "W": ("#   #", "#   #", "#   #", "# # #", "# # #", "## ##", "#   #"),
    "I": ("#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "#####"),
    "L": ("#    ", "#    ", "#    ", "#    ", "#    ", "#    ", "#####"),
    "D": ("#### ", "#   #", "#   #", "#   #", "#   #", "#   #", "#### "),
}
CELL = 10  # the size of a cell, in px
LETTER_STEP = 7 * CELL  # from one letter to the next
WORD_LEFT = 40
WORD_TOP = (40, 140, 240)  # one line per word
# In the per-path file, the group and the paths of the first word.
GROUP = "SVG_Grp"
LETTERS = ("Letter_S", "Letter_V", "Letter_G")
README = """\
Vector graphics tutorial: the Natron project
============================================

This is the project of the User Guide's tutorial "Vector graphics
workflow":
https://natron.readthedocs.io/en/rb-2.6/guide/tutorials-svgworkflow.html

Open svgworkflow-tutorial.ntp in Natron 2.6 or later.

SVG_Gone_Wild.svg and SVG_Gone_Wild-Paths.svg are the two drawings of the
page, made for this project: in the first, each word is an Inkscape layer
(layer1, layer2, layer3); in the second, the letters of "SVG" are also paths
named Letter_S, Letter_V and Letter_G, in a group named SVG_Grp. Open them
in Inkscape (Edit > XML Editor) to see how the ids become image layers in
Natron.

To use your own drawing, save it next to the project and choose it in the
File parameter of Read1 or Read2, then choose its layers in the Shuffle and
Merge nodes.
"""

# The rendered pixels may differ from 255 and 0 by this much, in 8 bits.
TOLERANCE = 2
WHITE = (255, 255, 255, 255)

READ_GROUPED = "Read1"
READ_PATHS = "Read2"
SOLID = "Solid1"
MERGE_PATHS = "Merge3"


def letter_path(letter: str, left: int, top: int) -> str:
    """Returns the path data of a letter: one square per filled cell.

    Args:
        letter: The letter, a key of FONT.
        left: The left of the letter, in px.
        top: The top of the letter, in px.

    Returns:
        The d attribute of the path.
    """
    squares = []
    for row, line in enumerate(FONT[letter]):
        for column, cell in enumerate(line):
            if cell == "#":
                x, y = left + column * CELL, top + row * CELL
                squares.append("M%d %dh%dv%dh-%dz" % (x, y, CELL, CELL, CELL))
    return "".join(squares)


def drawing(per_letter: bool) -> str:
    """Returns one of the two SVG files of the page.

    Args:
        per_letter: True for the file where the letters of the first word
            are paths named after their letter, in a group; False for the
            one where no path has an id.

    Returns:
        The SVG document.
    """
    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        '<svg xmlns="http://www.w3.org/2000/svg"'
        ' xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape"'
        ' width="%dpx" height="%dpx" viewBox="0 0 %d %d">' % (SIZE + SIZE),
        '  <rect x="0" y="0" width="%d" height="%d" fill="#c01010"/>' % SIZE,
    ]
    for n, (word, top) in enumerate(zip(WORDS, WORD_TOP)):
        lines.append(
            '  <g id="layer%d" inkscape:groupmode="layer"'
            ' inkscape:label="%s" fill="#ffffff">' % (n + 1, word)
        )
        named = per_letter and n == 0
        if named:
            lines.append('    <g id="%s">' % GROUP)
        for m, letter in enumerate(word):
            d = letter_path(letter, WORD_LEFT + m * LETTER_STEP, top)
            if named:
                lines.append('      <path id="%s" d="%s"/>' % (LETTERS[m], d))
            else:
                lines.append('    <path d="%s"/>' % d)
        if named:
            lines.append("    </g>")
        lines.append("  </g>")
    lines += ["</svg>", ""]
    return "\n".join(lines)


def shuffle_layer(node: Any, layer: str) -> None:
    """Sets a Shuffle node to copy a layer of its B input to its output.

    Args:
        node: The Shuffle node, its B input connected.
        layer: The image layer.

    Raises:
        SystemExit: The input has no such layer.
    """
    tutorial_project.set_params(
        node,
        {
            "output" + channel: "B.%s.%s" % (layer, channel)
            for channel in "RGBA"
        },
    )


def build(app: Any) -> None:
    """Builds the graph of the page's last screenshot.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node can't be created, set or connected.
    """
    create = tutorial_project.create
    connect = tutorial_project.connect
    tutorial_project.section(
        app, None, "Using the image layers", -150, -100, 1450, 700
    )
    read1 = create(
        app,
        "fr.inria.built-in.Read",
        None,
        READ_GROUPED,
        200,
        0,
        {"filename": "[Project]/" + GROUPED},
    )
    merge = None
    for n, word in enumerate(WORDS):
        x = n * 250
        shuffle = create(
            app, "net.sf.openfx.ShufflePlugin", None, word + " Layer", x, 150
        )
        connect(shuffle, "B", read1)
        shuffle_layer(shuffle, "layer%d" % (n + 1))
        transform = create(
            app,
            "net.sf.openfx.TransformPlugin",
            None,
            word + " Transform",
            x,
            250,
        )
        connect(transform, "Source", shuffle)
        if merge is None:
            merge = transform
            continue
        over = create(
            app, "net.sf.openfx.MergePlugin", None, "Merge%d" % n, x, 380
        )
        connect(over, "B", merge)
        connect(over, "A", transform)
        merge = over

    read2 = create(
        app,
        "fr.inria.built-in.Read",
        None,
        READ_PATHS,
        850,
        0,
        {"filename": "[Project]/" + PATHS},
    )
    solid = create(app, "net.sf.openfx.Solid", None, SOLID, 1100, 150)
    merge3 = create(
        app, "net.sf.openfx.MergePlugin", None, MERGE_PATHS, 1050, 300
    )
    connect(merge3, "B", solid)
    for label, letter in zip(("A", "A2", "A3"), LETTERS):
        connect(merge3, label, read2)
        tutorial_project.set_params(merge3, {label + "_channels": letter})


def cell_centre(word: int, letter: int, filled: bool) -> tuple[int, int]:
    """Returns the centre of the first filled, or empty, cell of a letter.

    Args:
        word: The index of the word in WORDS.
        letter: The index of the letter in the word.
        filled: True for a filled cell, False for an empty one.

    Returns:
        Its column and row in the drawing, from the top left, in px.
    """
    rows = FONT[WORDS[word][letter]]
    row, column = next(
        (r, c)
        for r, line in enumerate(rows)
        for c, cell in enumerate(line)
        if (cell == "#") == filled
    )
    return (
        WORD_LEFT + letter * LETTER_STEP + column * CELL + CELL // 2,
        WORD_TOP[word] + row * CELL + CELL // 2,
    )


def unfilter(kind: int, line: bytearray, prev: bytes, step: int) -> None:
    """Undoes the PNG filter of one row of pixels, in place.

    Args:
        kind: The filter type, 0 to 4.
        line: The filtered row.
        prev: The previous row, unfiltered (zeros for the first one).
        step: The number of bytes per pixel.

    Raises:
        SystemExit: The filter type is not one of PNG's.
    """
    if kind not in range(5):
        raise SystemExit("unknown PNG filter type %d" % kind)
    for i in range(len(line) if kind else 0):
        a = line[i - step] if i >= step else 0
        b = prev[i]
        c = prev[i - step] if i >= step else 0
        if kind == 1:
            pred = a
        elif kind == 2:
            pred = b
        elif kind == 3:
            pred = (a + b) // 2
        else:
            pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
            pred = a if pa <= pb and pa <= pc else b if pb <= pc else c
        line[i] = (line[i] + pred) & 0xFF


def read_png(path: str) -> tuple[int, int, list[bytes]]:
    """Reads an 8-bit RGBA PNG file, as WritePNG writes it.

    Args:
        path: The file.

    Returns:
        Its width, its height and its rows of pixels, from the top, with
        four bytes per pixel.

    Raises:
        SystemExit: The file is missing, or is not an 8-bit, non-interlaced
            RGBA PNG file.
    """
    if not os.path.isfile(path):
        raise SystemExit("%s was not rendered" % path)
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit("%s is not a PNG file" % path)
    header, chunks, pos = None, [], 8
    while pos + 8 <= len(data):
        length, kind = struct.unpack(">I4s", data[pos : pos + 8])
        body = data[pos + 8 : pos + 8 + length]
        pos += length + 12
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            chunks.append(body)
    if header is None or header[2:5] != (8, 6, 0) or header[6] != 0:
        raise SystemExit("%s is not an 8-bit RGBA PNG file" % path)
    width, height = header[0], header[1]
    stride = 4 * width
    raw = zlib.decompress(b"".join(chunks))
    if len(raw) != height * (stride + 1):
        raise SystemExit("%s has %d bytes of pixels" % (path, len(raw)))
    rows: list[bytes] = []
    prev = bytes(stride)
    for y in range(height):
        start = y * (stride + 1)
        line = bytearray(raw[start + 1 : start + 1 + stride])
        unfilter(raw[start], line, prev, 4)
        prev = bytes(line)
        rows.append(prev)
    return width, height, rows


def render_node(project: Any, label: str, folder: str) -> list[bytes]:
    """Renders frame 1 of a node to an 8-bit RGBA PNG file and reads it.

    The Write node is destroyed after the render; the project is not saved
    again, so its absolute file name stays out of the published project.

    Args:
        project: The app that holds the loaded project.
        label: The node's label.
        folder: The scratch folder of the PNG file.

    Returns:
        The rows of pixels, from the top, four bytes per pixel.

    Raises:
        SystemExit: The node does not render, or the image does not have
            the project's size.
    """
    target = os.path.join(folder, label + ".png")
    write = tutorial_project.create(
        project,
        "fr.inria.built-in.Write",
        None,
        "",
        0,
        800,
        {"filename": target, "outputComponents": "RGBA", "bitDepth": "8u"},
    )
    tutorial_project.connect(
        write, "Source", tutorial_project.node_by_label(project, label)
    )
    project.render(write, 1, 1)
    write.destroy()
    width, height, rows = read_png(target)
    if (width, height) != SIZE:
        raise SystemExit("%s renders %dx%d px" % (label, width, height))
    return rows


def check_pixels(
    label: str, rows: list[bytes], expected: dict[tuple[int, int], Any]
) -> None:
    """Compares rendered pixels with the expected ones.

    Args:
        label: The node that was rendered, for the messages.
        rows: Its pixels, from render_node.
        expected: For each pixel (column, row from the top), its 8-bit RGBA
            value, or None for any value with an alpha of 0.

    Raises:
        SystemExit: A pixel is not the expected one.
    """
    for (x, y), want in expected.items():
        got = tuple(rows[y][4 * x : 4 * x + 4])
        if want is None:
            ok = got[3] <= TOLERANCE
        else:
            ok = all(abs(g - w) <= TOLERANCE for g, w in zip(got, want))
        if not ok:
            raise SystemExit(
                "%s: the pixel at (%d, %d) is %s, not %s"
                % (label, x, y, got, "transparent" if want is None else want)
            )


def check_renders(project: Any) -> None:
    """Renders Merge2 and Merge3 and checks a few of their pixels.

    Merge2 holds the three words, white on a transparent background (the
    red rectangle is in no layer). Merge3 holds the letters S, V and G of
    the first word over the Solid node, whose colour shows everywhere else,
    the other words included.

    Args:
        project: The app that holds the loaded project.

    Raises:
        SystemExit: A node does not render, or a pixel is not as expected.
    """
    with tempfile.TemporaryDirectory() as folder:
        rows = render_node(project, "Merge2", folder)
        expected: dict[tuple[int, int], Any] = {(5, 5): None}
        for word in range(len(WORDS)):
            expected[cell_centre(word, 0, True)] = WHITE
            expected[cell_centre(word, 0, False)] = None
        check_pixels("Merge2", rows, expected)

        rows = render_node(project, MERGE_PATHS, folder)
        solid = tuple(rows[5][20:24])
        if solid[3] != 255 or solid == WHITE:
            raise SystemExit("%s: the Solid shows as %s" % (MERGE_PATHS, solid))
        expected = {}
        for letter in range(len(LETTERS)):
            expected[cell_centre(0, letter, True)] = WHITE
            expected[cell_centre(0, letter, False)] = solid
        for word in range(1, len(WORDS)):
            expected[cell_centre(word, 0, True)] = solid
        check_pixels(MERGE_PATHS, rows, expected)


def check(app: Any, path: str) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, a node lost its settings, or
            Merge2 or Merge3 does not render the expected image.
    """
    labels = [READ_GROUPED, READ_PATHS, SOLID, MERGE_PATHS, "Merge1", "Merge2"]
    labels += [w + " Layer" for w in WORDS] + [w + " Transform" for w in WORDS]
    loaded = tutorial_project.load_project(app, path, FORMAT, labels=labels)
    for n, word in enumerate(WORDS):
        node = tutorial_project.node_by_label(loaded, word + " Layer")
        got = tutorial_project.param(node, "outputA").getValueID()
        if got != "B.layer%d.A" % (n + 1):
            raise SystemExit("%s: %s Layer copies %s" % (path, word, got))
    merge3 = tutorial_project.node_by_label(loaded, MERGE_PATHS)
    for label, letter in zip(("A", "A2", "A3"), LETTERS):
        got = tutorial_project.param(merge3, label + "_channels").getValueID()
        if got != letter:
            raise SystemExit("%s: Merge3 %s Layer is %s" % (path, label, got))
    check_renders(loaded)


def main() -> None:
    """Writes the drawings, builds the project, saves it and checks it."""
    tutorial_project.write_text("README.txt", README)
    tutorial_project.write_text(GROUPED, drawing(per_letter=False))
    tutorial_project.write_text(PATHS, drawing(per_letter=True))
    app = tutorial_project.natron_app()
    target = os.path.join(os.getcwd(), NAME + ".ntp")
    had_backup = tutorial_project.start_project(app, target)
    tutorial_project.set_format(app, FORMAT, SIZE)
    build(app)
    tutorial_project.finish_project(app, target, had_backup)
    check(app, target)
    print("saved %s" % target)


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
