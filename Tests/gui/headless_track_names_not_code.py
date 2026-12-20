"""A track's script name, read from a project, is a Python identifier, never code (#3068).

Natron declares each track of a Tracker to Python as "app1.<node>.tracker.<name> = ...getTrackByName(...)", with the
name read from the project: a project whose track name was an expression ran it when it was opened. A saved name that
is not a Python identifier, or that an earlier track has, is now replaced with a new one, as for a new track; the other
names are kept. A keyword is kept, as Natron 2.5 kept it (#3070): it is not code, and Track.setScriptName() allows it,
in 2.5 too (Tests/data/Callbacks-2.5.ntp, saved by Natron 2.5.0, has a track named "if"), so that a name given in this
version is also kept once the project is saved and opened again. Skipped without openfx-misc's Transform and
CornerPin, which the Tracker creates inside it; needs NATRON_TEST_DATA (Tests/data, set by Tests/CMakeLists.txt).
"""

import builtins
import keyword
import os
import tempfile

import NatronEngine

import natronheadless

FORMATS = NatronEngine.Natron.ProjectFileFormatEnum
TRACKER_PLUGINS = ("net.sf.openfx.TransformPlugin", "net.sf.openfx.CornerPinPlugin")  # inside every Tracker
RAN = "natronTestTrackNameRan"  # the attribute of builtins that the hostile name sets
check = natronheadless.check


def chrs(text):
    """An expression that builds text without quotes, as chr(..)+chr(..)."""
    return "+".join("chr(%d)" % ord(c) for c in text)


def track_names(app):
    return [track.getScriptName() for track in app.getNode("Tracker1").getTrackerContext().getAllTracks()]


def load(app, path):
    """Loads the project path in app (NatronRenderer has a single App) and returns the App."""
    loaded = app.loadProject(path)
    check(loaded is not None, "could not load " + path)
    return loaded


def main(app):
    natronheadless.require_plugins(*TRACKER_PLUGINS)
    tracker_node = app.createNode("fr.inria.built-in.Tracker")
    tracker_node.setScriptName("Tracker1")
    tracker = tracker_node.getTrackerContext()
    for name in ("Kept", "Hostile", "Twin"):
        tracker.createTrack(False).setScriptName(name)
    check(track_names(app) == ["Kept", "Hostile", "Twin"], "the tracks are %r" % track_names(app))

    with tempfile.TemporaryDirectory() as root:
        path = os.path.join(root, "tracks.ntp")
        check(app.saveProjectAs(path, FORMATS.eProjectFileFormatText), "could not save " + path)
        with open(path) as f:
            text = f.read()
        for name in ("Kept", "Hostile", "Twin"):
            check(text.count("<ScriptName>%s</ScriptName>" % name) == 1, "no single %s track in %s" % (name, path))

        # positive control: the names are kept
        loaded = load(app, path)
        check(track_names(loaded) == ["Kept", "Hostile", "Twin"], "the reloaded tracks are %r" % track_names(loaded))

        # a copy whose Hostile name is code with a side effect, and whose Twin has Kept's name
        hostile_name = "a=__import__(%s).__dict__.setdefault(%s,[]).append(%s);b" % (chrs("builtins"), chrs(RAN),
                                                                                     chrs("track"))
        hostile = os.path.join(root, "hostile.ntp")
        with open(hostile, "w") as f:
            f.write(text.replace("<ScriptName>Hostile</ScriptName>", "<ScriptName>%s</ScriptName>" % hostile_name)
                    .replace("<ScriptName>Twin</ScriptName>", "<ScriptName>Kept</ScriptName>"))
        loaded = load(app, hostile)
        ran = getattr(builtins, RAN, [])
        check(not ran, "the track name ran as code: %r" % ran)
        names = track_names(loaded)
        check(len(names) == 3 and names[0] == "Kept", "the tracks loaded from the hostile copy are %r" % names)
        check(len(set(names)) == 3, "two tracks have the same name: %r" % names)
        for name in names:
            check(name.isidentifier() and not keyword.iskeyword(name), "the track name %r is not an identifier" % name)
        # the renamed tracks are still reachable, under their new names
        context = loaded.getNode("Tracker1").getTrackerContext()
        for name in names[1:]:
            check(context.getTrackByName(name) is not None, "no track named %r" % name)

        # a project of Natron 2.5 with a keyword name, which it allowed, kept when it is saved by this version
        data = os.environ.get("NATRON_TEST_DATA")
        if not data:
            raise natronheadless.Skipped("NATRON_TEST_DATA is not set")
        loaded = load(app, os.path.join(data, "Callbacks-2.5.ntp"))
        check(track_names(loaded) == ["track1", "if"], "the tracks of the Natron 2.5 project are %r" % track_names(loaded))
        check(loaded.getNode("Tracker1").getTrackerContext().getTrackByName("if") is not None, "no track named if")
        path = os.path.join(root, "natron25.ntp")
        check(loaded.saveProjectAs(path, FORMATS.eProjectFileFormatText), "could not save " + path)
        loaded = load(loaded, path)
        check(track_names(loaded) == ["track1", "if"], "the tracks saved again are %r" % track_names(loaded))

        # a keyword name given in this version, kept after a save and a reload
        loaded.getNode("Tracker1").getTrackerContext().createTrack(False).setScriptName("None")
        check(track_names(loaded) == ["track1", "if", "None"], "the tracks are %r" % track_names(loaded))
        path = os.path.join(root, "keyword.ntp")
        check(loaded.saveProjectAs(path, FORMATS.eProjectFileFormatText), "could not save " + path)
        loaded = load(loaded, path)
        check(track_names(loaded) == ["track1", "if", "None"], "the tracks saved by this version are %r" % track_names(loaded))
        check(loaded.getNode("Tracker1").getTrackerContext().getTrackByName("None") is not None, "no track named None")


natronheadless.run(main)
