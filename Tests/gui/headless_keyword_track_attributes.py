"""A track named with a Python keyword has its Python attribute, and declaring it prints no error (#3182).

Natron declares each track of a Tracker to Python as an attribute of <node>.tracker, named after the track. A keyword
is a track name that Natron 2.5 allowed and that this version keeps (Tests/data/Callbacks-2.5.ntp, saved by Natron
2.5.0, has a track named "if"), but "app1.Tracker1.tracker.if = ..." is a SyntaxError: such a track had no
attribute, and each load printed the error. It is now set with setattr(), and read with getattr(tracker, "if"), as
are its parameters, and its attribute is deleted with delattr() when the track is renamed. Skipped without
openfx-misc's Transform and CornerPin, which the Tracker creates inside it; needs NATRON_TEST_DATA (Tests/data, set by
Tests/CMakeLists.txt).
"""

import __main__  # app1, whose attributes Natron declares (natron.getInstance(0) is another App object)
import os
import tempfile

import NatronEngine

import natronheadless

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum
TRACKER_PLUGINS = ("net.sf.openfx.TransformPlugin", "net.sf.openfx.CornerPinPlugin")  # inside every Tracker
check = natronheadless.check


def check_attribute(name):
    """The track name of Tracker1 is the attribute name of app1.Tracker1.tracker, with its parameters."""
    tracker = __main__.app1.Tracker1.tracker
    track = getattr(tracker, name, None)
    check(track is not None, "app1.Tracker1.tracker has no attribute %r: %r" % (name, dir(tracker)))
    check(track.getScriptName() == name, "the attribute %r is the track %r" % (name, track.getScriptName()))
    params = track.getParams()
    check(params, "the track %r has no parameters" % name)
    for param in params:
        check(hasattr(track, param.getScriptName()), "the track %r has no attribute %r" % (name, param.getScriptName()))


def main(app):
    data = os.environ.get("NATRON_TEST_DATA")
    if not data:
        raise natronheadless.Skipped("NATRON_TEST_DATA is not set")
    natronheadless.require_plugins(*TRACKER_PLUGINS)

    # a project of Natron 2.5 with a track named "if"
    loaded, output = natronheadless.output_of(app.loadProject, os.path.join(data, "Callbacks-2.5.ntp"))
    check(loaded is not None, "could not load Callbacks-2.5.ntp")
    natronheadless.check_no_python_error(output, "loading Callbacks-2.5.ntp")
    check_attribute("track1")
    check_attribute("if")

    # a keyword name given in this version, then a rename, which deletes the old attribute
    track = __main__.app1.Tracker1.tracker.createTrack(False)
    _, output = natronheadless.output_of(track.setScriptName, "None")
    natronheadless.check_no_python_error(output, "naming a track None")
    check_attribute("None")
    _, output = natronheadless.output_of(track.setScriptName, "renamed")
    natronheadless.check_no_python_error(output, "renaming the track None")
    check_attribute("renamed")
    check(not hasattr(__main__.app1.Tracker1.tracker, "None"), "the attribute of the old name None is still there")
    _, output = natronheadless.output_of(track.setScriptName, "while")
    natronheadless.check_no_python_error(output, "naming a track while")
    check(not hasattr(__main__.app1.Tracker1.tracker, "renamed"),
          "the attribute of the old name renamed is still there")

    # saved by this version and loaded again
    with tempfile.TemporaryDirectory() as root:
        path = os.path.join(root, "keyword.ntp")
        check(loaded.saveProjectAs(path, FORMATS.eProjectFileFormatText), "could not save " + path)
        loaded, output = natronheadless.output_of(loaded.loadProject, path)
        check(loaded is not None, "could not load " + path)
        natronheadless.check_no_python_error(output, "loading " + path)
        for name in ("track1", "if", "while"):
            check_attribute(name)


natronheadless.run(main)
