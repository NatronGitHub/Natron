# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

"""Helpers shared by the headless tests (Tests/gui/headless_*.py).

Each test is run by "NatronRenderer --no-settings --cache-dir <folder> -t headless_<name>.py" (ctest test
headless.<name>, see Tests/CMakeLists.txt), which puts the directory of the script on sys.path. A test
defines main(app) and ends with run(main), which exits with natron.quit(status): 0 on success, SKIP (77) if main
raised Skipped (e.g. a plug-in it needs is not on OFX_PLUGIN_PATH), 1 on failure.

Engine only (NatronEngine): NatronRenderer has no GUI. The GUI tests use natrontest.py.
"""

import __main__  # app1
import os
import struct
import sys
import tempfile
import traceback

from NatronEngine import natron

SKIP = 77  # the exit status of a skipped test (SKIP_RETURN_CODE in Tests/CMakeLists.txt)
# The plug-ins of openfx-misc that a built-in Tracker (fr.inria.built-in.Tracker) needs: it makes its internal
# Transform and CornerPin nodes from them (Engine/TrackerContextPrivate.cpp), and can't be created or loaded without
# them. The Tracker itself is always in natron.getPluginIDs(), so a test that uses one requires these.
TRACKER_PLUGINS = ("net.sf.openfx.TransformPlugin", "net.sf.openfx.CornerPinPlugin")


class Skipped(Exception):
    """The test cannot run here; the message says why."""


def check(condition, message=""):
    """Like assert, but not removed by python -O."""
    if not condition:
        raise AssertionError(message)


def check_raises(error, call, what, contains=None):
    """Checks that call() raises error, with contains in its message if contains is given; what names the call."""
    try:
        call()
    except error as e:
        check(contains is None or contains in str(e),
              "%s raised %s without %r: %r" % (what, error.__name__, contains, str(e)))
        return
    raise AssertionError("%s did not raise %s" % (what, error.__name__))


def require_plugins(*plugin_ids):
    """Raises Skipped if one of plugin_ids is not available."""
    ids = natron.getPluginIDs()
    missing = [p for p in plugin_ids if p not in ids]
    if missing:
        raise Skipped("plug-ins %s not found (OFX_PLUGIN_PATH=%s, NATRON_PLUGIN_PATH=%s)"
                      % (", ".join(missing), os.environ.get("OFX_PLUGIN_PATH", ""),
                         os.environ.get("NATRON_PLUGIN_PATH", "")))


def set_option(node, name, option):
    """Sets the choice parameter name of node to option; fails if there is no such option."""
    param = node.getParam(name)
    check(param is not None, "%s has no parameter %s" % (node.getScriptName(), name))
    options = list(param.getOptions())
    check(option in options, "%s: no option %s in %s" % (name, option, options))
    param.set(options.index(option))


def output_of(function, *args):
    """Runs function(*args) and returns (its result, what was written to the standard output and error meanwhile).

    The file descriptors 1 and 2 are redirected, so that what Natron writes from C++ (std::cout, qDebug(): e.g. the
    Python errors that NatronRenderer prints in place of the Script Editor) is caught too.
    """
    sys.stdout.flush()
    sys.stderr.flush()
    saved = [os.dup(1), os.dup(2)]
    with tempfile.TemporaryFile(mode="w+b") as f:
        os.dup2(f.fileno(), 1)
        os.dup2(f.fileno(), 2)
        try:
            result = function(*args)
        except BaseException:
            # what Natron printed explains the exception: show it
            _restore(saved)
            f.seek(0)
            sys.stderr.write(f.read().decode("utf-8", "replace"))
            sys.stderr.flush()
            raise
        _restore(saved)
        f.seek(0)
        return result, f.read().decode("utf-8", "replace")


def _restore(saved):
    """Gives the file descriptors 1 and 2 back the files of saved (os.dup() of each), after output_of()."""
    sys.stdout.flush()
    sys.stderr.flush()
    os.dup2(saved[0], 1)
    os.dup2(saved[1], 2)
    os.close(saved[0])
    os.close(saved[1])


def check_no_python_error(output, what):
    """output, what Natron printed while it did what (output_of()), has no Python error."""
    for error in ("SyntaxError", "Traceback"):
        check(error not in output, "%s printed a Python error:\n%s" % (what, output))


def input_index(node, label):
    """The index of the input of node labelled label; fails if node has no such input."""
    for i in range(node.getMaxInputCount()):
        if node.getInputLabel(i) == label:
            return i
    raise AssertionError("%s has no input %s" % (node.getScriptName(), label))


def near(pixel, expected, tolerance=1e-4):
    """Whether pixel has the channels of expected, each within tolerance."""
    return len(pixel) == len(expected) and all(abs(a - b) < tolerance for a, b in zip(pixel, expected))


def check_rendered(path):
    """After app.render(): fails if nothing was written to path, or skips without OpenColorIO.

    The writers of openfx-io fail without an OpenColorIO configuration (set OCIO).
    """
    if not os.path.isfile(path) and not os.path.isfile(os.environ.get("OCIO", "")):
        raise Skipped("nothing was rendered and there is no OpenColorIO configuration: set OCIO")
    check(os.path.isfile(path), "nothing was rendered to " + path)


def read_pfm_pixels(path, points=None):
    """Returns the pixels at points ((x, y), y = 0 at the bottom) of a PFM image, as tuples of floats.

    Without points: the pixel in the middle of the image.
    """
    with open(path, "rb") as f:
        magic = f.readline().strip()
        check(magic in (b"PF", b"Pf"), "%s is not a PFM file" % path)
        channels = 3 if magic == b"PF" else 1
        width, height = (int(v) for v in f.readline().split())
        endian = "<" if float(f.readline()) < 0 else ">"
        start = f.tell()
        if points is None:
            points = [(width // 2, height // 2)]
        pixels = []
        for x, y in points:
            check(0 <= x < width and 0 <= y < height,
                  "%r is outside the %dx%d image %s" % ((x, y), width, height, path))
            f.seek(start + (y * width + x) * channels * 4)
            pixels.append(struct.unpack("%s%df" % (endian, channels), f.read(channels * 4)))
        return pixels


def other_app_object():
    """A new App object of app1's project, other than app1 (what "app" is after a script rebound it to one).

    natron.getInstance(0) returns app1 itself, unless app1 is not an object of the project: app1 is set to None
    meanwhile.
    """
    bound = __main__.app1
    __main__.app1 = None
    try:
        other = natron.getInstance(0)
    finally:
        __main__.app1 = bound
    check(other is not None and other is not bound, "natron.getInstance(0), with app1 rebound: %r" % (other,))
    return other


def run(main):
    """Runs main(app) and exits NatronRenderer with its status (see the module docstring)."""
    status = 1
    try:
        main(natron.getInstance(0))
        status = 0
    except Skipped as e:
        print("SKIP: %s" % e)
        status = SKIP
    except Exception:  # pylint: disable=broad-except
        traceback.print_exc()
    sys.stdout.flush()
    natron.quit(status)
