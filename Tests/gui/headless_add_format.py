"""app.addFormat(): names with spaces were cut to their last word, invalid specs printed only the spec.

A valid spec ("name widthxheight [pixel aspect ratio]", also with spaces around the x, and with a name
that contains spaces, kept exactly, as the Python project exporter writes the formats made in the New
Format dialog) adds the format to the outputFormat menu, with its whole name; each invalid one prints a
message that names the spec, what is wrong, and the expected form. The messages go to the standard
output in background mode (the Script Editor in the GUI), so the test reads them from file
descriptor 1. The last check (the size of a node's region of definition) needs the Constant plug-in of
openfx-misc: without it, the test skips after the checks of the formats.
"""

import os
import tempfile

import natronheadless
from natronheadless import check

EXPECTED_FORM = 'expected "name widthxheight [pixel aspect ratio]"'


def add_format_output(app, spec):
    """Calls app.addFormat(spec) and returns what it printed on the standard output."""
    with tempfile.TemporaryFile() as captured:
        saved = os.dup(1)
        os.dup2(captured.fileno(), 1)
        try:
            app.addFormat(spec)
        finally:
            os.dup2(saved, 1)
            os.close(saved)
        captured.seek(0)
        return captured.read().decode("utf-8", "replace")


def options(app):
    """Returns the names of the formats of the outputFormat menu."""
    return app.getProjectParam("outputFormat").getOptions()


def main(app):
    before = len(options(app))
    for spec in ("Banner 1000x500 1", "Tall 500 x 1000", "Wide 1000x400 2.0", "My Format 100x50",
                 "Two  Spaces\tTab 120x60"):
        out = add_format_output(app, spec)
        check(out == "", "valid spec %r printed %r" % (spec, out))
    names = options(app)
    check(len(names) == before + 5, names)
    for name in ("Banner", "Tall", "Wide", "My Format", "Two  Spaces\tTab"):
        check(name in names, (name, names))

    invalid = [
        ("bad spec", 'no "x" between the width and the height'),
        ("", "the spec is empty"),
        ("Zero 0x500 1", 'the width "0" is not a positive integer'),
        ("Wide10 ax50", 'the width "a" is not a positive integer'),
        ("Box", 'no size "widthxheight"'),
        ("Max HD", 'no size "widthxheight"'),
        ("Flat 100x0", 'the height "0" is not a positive integer'),
        ("Odd 100x50 abc", 'the pixel aspect ratio "abc" is not a positive number'),
        ("Inf 100x50 inf", 'the pixel aspect ratio "inf" is not a positive number'),
        ("Extra 100x50 1 more", 'unexpected "more" after the pixel aspect ratio'),
        ("x50", "no width before the x"),
        ("NoWidth x50", 'the width "NoWidth" is not a positive integer'),
        ("NoHeight 100x", "no height after the x"),
    ]
    for spec, reason in invalid:
        out = add_format_output(app, spec)
        check('invalid format spec "%s"' % spec in out, (spec, out))
        check(reason in out, (spec, reason, out))
        check(EXPECTED_FORM in out, (spec, out))
    check(len(options(app)) == before + 5, options(app))
    # the format has the size and pixel aspect ratio of the spec
    fmt = app.getProjectParam("outputFormat")
    fmt.set("Wide")
    natronheadless.require_plugins("net.sf.openfx.ConstantPlugin")
    constant = app.createNode("net.sf.openfx.ConstantPlugin")
    rod = constant.getRegionOfDefinition(1, 0)
    # the region of definition is in canonical coordinates: the width times the pixel aspect ratio
    check((rod.x2, rod.y2) == (2000., 400.), (rod.x2, rod.y2))
    check(constant.getPixelAspectRatio() == 2.0, constant.getPixelAspectRatio())


natronheadless.run(main)
