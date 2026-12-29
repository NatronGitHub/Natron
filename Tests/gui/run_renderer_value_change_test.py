#!/usr/bin/env python3
# -*- coding: utf-8 -*-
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

"""Headless test of a parameter value set during a NatronRenderer render of a Write node (#2480).

Usage: run_renderer_value_change_test.py /path/to/NatronRenderer [--debugger]

NatronRenderer -t runs a script that renders Constant -> Write with app.render(), frames 1 to 24, while the
afterFrameRender callback of the Write node sets the color of the Constant node:
- "once": the red, green and blue of the Constant go from 0.25 to 0.75 after frame 8, in one set() (a frame reads
  all the old ones or all the new ones, see OfxParamReadAsOne_Test.cpp); the frames from 16 on wait in their
  beforeFrameRender callback until that change is made (a bound of 30 s), and must read the new value, also with
  several frames at a time; the bottom left corner of the Constant is animated, so that its frames differ
  (frame-varying) and no frame reuses the cached image of an earlier one (the 20 ms below); the afterRender callback
  must say that the render was not aborted;
- "every": after each frame f, the red becomes 0.5 + f / 64;
- "movie": as "once", to a movie file (WriteFFmpeg), which can't restart in the middle of its file;
- "filename" and "components": after frame 8, the callback sets the file name (to other_###.pfm) or the channels
  (to RGBA) of the Write node itself;
- "afterrender": as "filename", and the afterRender callback then sets the file name to final_###.pfm, which wins;
- "queued": as "filename", and a Python thread then asks for another render of the Write node (frame 1) while it
  renders (the afterRender callback waits for the thread's request, and the output shows the order): that render
  starts once the new file name is set, which it writes. The thread's call has 0.2 s to reach the queue of the node
  before the first render ends, which makes it likely to wait there, but doesn't prove it: a request that comes
  later checks the same result without the queue. RenderThreadsTest.RenderAskedForDuringARenderStartsAfterItsEnd
  queues a render during a render deterministically;
- "alias_filename", "link_filename", "expr_filename" and the same with "_components": as "filename" and
  "components", through a parameter of a Group node that the parameter of the Write node is an alias of
  (Param.setAsAlias(), as a PyPlug exports it), is linked to (Param.slaveTo()) or reads in an expression.
The value change used to abort the render ("Render aborted", exit status 1, at most one more frame written), and a
change of the Write node itself made the next frames fail (exit status 1) or crashed NatronRenderer (an assertion on
the channels). Now the render goes on: every frame is written once, and the exit status is 0. The changes of the Write
node are set when its render ends: every frame is written with the settings that the render started with (the old
file name, RGB), app.render() returns with the new value, and a render after it uses it. "once", "every", "filename"
and "components" run twice:
- with nParallelRenders=1, the frames render one after the other, and a frame reads a value set before its own
  callback: the initial value or one set after an earlier frame (not always the frame just before: for up to 20 ms
  the node keeps its old hash, and its cached image may be reused), in the order they were set. In "once", the
  frames up to the change read the old value and the last frame the new one;
- with nParallelRenders=2, the frames that the other render thread renders at the change may read either value (or
  both, in different actions), and nothing bounds how far ahead that thread is: each frame reads one of the values
  set (or the initial one).

Exit status: 0 on success, 77 if skipped (without OCIO, or if the Constant and WritePFM plug-ins of openfx-misc and
openfx-io are not available: set OFX_PLUGIN_PATH; "movie" alone is skipped without WriteFFmpeg), 1 on failure.
--debugger runs NatronRenderer under natron-lldb.sh, or set NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import struct
import sys
import tempfile

import natronrunner

TIMEOUT = 120  # seconds per run (a few seconds)
FIRST, LAST = 1, 24
CHANGE_AFTER = 8  # "once" and "movie": the frame after which the value changes
WAIT = 16  # "once": the frames from this one on start after the change
OLD, NEW = 0.25, 0.75
# the modes that change the Write node itself, and the file name that it has after the render (None: unchanged)
WRITE_MODES = {"filename": "other", "components": None, "afterrender": "final", "queued": "other"}
# the same changes through a parameter of a Group node: an alias, a link or an expression
INDIRECT_MODES = [kind + "_" + change for kind in ("alias", "link", "expr") for change in ("filename", "components")]
WRITE_MODES.update((mode, WRITE_MODES[mode.split("_")[1]]) for mode in INDIRECT_MODES)

SCRIPT = """
import os, sys, threading, time
from NatronEngine import natron
OUT = os.environ["NATRON_VALUE_CHANGE_TEST_DIR"]
MODE = os.environ["NATRON_VALUE_CHANGE_TEST_MODE"]
FIRST, LAST, CHANGE_AFTER, WAIT, OLD, NEW = @FIRST@, @LAST@, @CHANGE_AFTER@, @WAIT@, @OLD@, @NEW@
WRITE_MODES = @WRITE_MODES@


seen = set()
changed = threading.Event()


def beforeFrame(frame, thisNode, app):
    # "once": the frames from WAIT on start after the change
    if frame >= WAIT and not changed.wait(30):
        sys.stdout.write("frame %d started before the change\\n" % frame); sys.stdout.flush()


def afterFrame(frame, thisNode, app):
    if MODE == "queued" and frame in seen:
        return  # the second render (its callback is a parameter of the Write node, which is held too)
    seen.add(frame)
    color = app.Constant1.getParam("color")
    if "_" in MODE:
        if frame == CHANGE_AFTER:
            if MODE.endswith("_filename"):
                app.Group1.getParam("file").set(os.path.join(OUT, "other_###.pfm"))
            else:
                comps = app.Group1.getParam("comps")
                comps.set(list(comps.getOptions()).index("RGBA"))
    elif MODE in ("filename", "afterrender", "queued"):
        if frame == CHANGE_AFTER:
            app.Write1.getParam("filename").set(os.path.join(OUT, "other_###.pfm"))
        if MODE == "queued" and frame == CHANGE_AFTER:
            second.start()
    elif MODE == "components":
        if frame == CHANGE_AFTER:
            components = app.Write1.getParam("outputComponents")
            components.set(list(components.getOptions()).index("RGBA"))
    elif MODE == "every":
        color.setValue(0.5 + frame / 64.0, 0)
    elif frame == CHANGE_AFTER:
        if MODE == "once":
            # the red, green and blue at once: a frame reads all the old ones or all the new ones
            color.set(NEW, NEW, NEW, 1.0)
        else:
            color.setValue(NEW, 0)
        changed.set()
    sys.stdout.write("afterFrameRender %d\\n" % frame); sys.stdout.flush()


requested = threading.Event()


def secondRender():
    # waits for the render that runs (OutputEffectInstance::renderFullSequence())
    sys.stdout.write("second render requested\\n"); sys.stdout.flush()
    requested.set()
    app.render(app.Write1, FIRST, FIRST)


second = threading.Thread(target=secondRender)


def afterRender(aborted, thisNode, app):
    if MODE == "once":
        sys.stdout.write("afterRender, aborted: %s\\n" % bool(aborted)); sys.stdout.flush()
        return
    if MODE == "queued":
        if "first" in seen:
            return  # the second render
        seen.add("first")
        # the first render ends after the thread's call to app.render(), and most likely after its request reached
        # the node's queue (a margin, not a proof)
        requested.wait(30)
        time.sleep(0.2)
        sys.stdout.write("afterRender after the request\\n"); sys.stdout.flush()
        return
    # set after the values set during the render: it wins
    app.Write1.getParam("filename").set(os.path.join(OUT, "final_###.pfm"))


import __main__
__main__.beforeFrame = beforeFrame
__main__.afterFrame = afterFrame
__main__.afterRender = afterRender
ids = natron.getPluginIDs()
writer = "fr.inria.openfx.WriteFFmpeg" if MODE == "movie" else "fr.inria.openfx.WritePFM"
if "net.sf.openfx.ConstantPlugin" not in ids or writer not in ids:
    sys.stdout.write("SKIP: no Constant or %s plug-in\\n" % writer); sys.stdout.flush()
    natron.quit(77)
else:
    constant = app.createNode("net.sf.openfx.ConstantPlugin")
    constant.setScriptName("Constant1")
    for dim, value in enumerate((OLD, OLD, OLD, 1.0) if MODE == "once" else (OLD, 0.5, 0.5, 1.0)):
        constant.getParam("color").setValue(value, dim)
    if MODE == "once":
        # frame-varying: each frame is its own image (the extent is the project's: the corner doesn't move the pixels)
        constant.getParam("extent").set("project")
        bottom_left = constant.getParam("bottomLeft")
        bottom_left.setValueAtTime(0., FIRST, 0)
        bottom_left.setValueAtTime(1., LAST, 0)
    write = app.createNode("fr.inria.built-in.Write")
    write.setScriptName("Write1")
    write.connectInput(0, constant)
    write.getParam("filename").set(os.path.join(OUT, "movie.mov" if MODE == "movie" else MODE + "_###.pfm"))
    encoder = write.getParam("encodingPluginChoice")
    encoder.set(list(encoder.getOptions()).index(writer))
    if MODE != "movie":
        components = write.getParam("outputComponents")
        components.set(list(components.getOptions()).index("RGB"))
    if "_" in MODE:
        # the parameter of the Write node follows one of a Group node
        group = app.createNode("fr.inria.built-in.Group")
        group.setScriptName("Group1")
        kind, change = MODE.split("_")
        if change == "filename":
            target = write.getParam("filename")
            source = group.createOutputFileParam("file", "File")
            source.set(target.get())
        else:
            target = write.getParam("outputComponents")
            source = group.createChoiceParam("comps", "Channels")
            source.setOptions([(option, "") for option in target.getOptions()])
            source.set(target.get())
        if kind == "alias":
            linked = source.setAsAlias(target)
        elif kind == "link":
            linked = target.slaveTo(source, 0, 0)
        else:
            linked = target.setExpression("Group1.getParam('%s').get()" % source.getScriptName(), False, 0)
        if not linked:
            sys.stdout.write("could not make the %s\\n" % kind); sys.stdout.flush()
            natron.quit(1)
    write.getParam("afterFrameRender").set("afterFrame")
    if MODE == "once":
        write.getParam("beforeFrameRender").set("beforeFrame")
    if MODE in ("once", "afterrender", "queued"):
        write.getParam("afterRender").set("afterRender")
    app.render(write, FIRST, LAST)
    sys.stdout.write("render returned\\n"); sys.stdout.flush()
    if MODE in WRITE_MODES:
        components = write.getParam("outputComponents")
        sys.stdout.write("after render: filename %s\\n" % os.path.basename(write.getParam("filename").get()))
        sys.stdout.write("after render: outputComponents %s\\n" % components.getOptions()[components.get()])
        # a render after it uses the new value (WritePFM writes RGBA as RGB: the file doesn't show the channels; the new
        # file name keeps the encoder chosen in the menu)
        write.getParam("afterFrameRender").set("")
        write.getParam("afterRender").set("")
        if MODE == "queued":
            second.join(60)
            if not second.is_alive():
                sys.stdout.write("second render returned\\n"); sys.stdout.flush()
        else:
            app.render(write, FIRST, FIRST)
            sys.stdout.write("second render returned\\n"); sys.stdout.flush()
""".replace("@WRITE_MODES@", repr(WRITE_MODES)).replace("@FIRST@", str(FIRST)).replace("@LAST@", str(LAST)).replace("@CHANGE_AFTER@", str(CHANGE_AFTER)) \
   .replace("@WAIT@", str(WAIT)) \
   .replace("@OLD@", repr(OLD)).replace("@NEW@", repr(NEW))


def pfm_pixel(path):
    """The channels of the pixel in the middle of the PFM image path."""
    with open(path, "rb") as f:
        magic = f.readline().strip()
        channels = 3 if magic == b"PF" else 1
        width, height = (int(v) for v in f.readline().split())
        endian = "<" if float(f.readline()) < 0 else ">"
        f.seek(f.tell() + ((height // 2) * width + width // 2) * channels * 4)
        return struct.unpack(endian + "f" * channels, f.read(4 * channels))


def pfm_red(path):
    """The red of the pixel in the middle of the PFM image path."""
    return pfm_pixel(path)[0]


def set_after(mode, frame):
    """The value of red set by the callback of frame (FIRST - 1: the initial value)."""
    if frame < FIRST:
        return OLD
    if mode == "every":
        return 0.5 + frame / 64.0
    return NEW if frame >= CHANGE_AFTER else OLD


def check_values(mode, reds, parallel_renders):
    """The failures of the reds of the frames (a dict frame -> red)."""
    failures = []
    # the frame whose callback set the value that each frame read (the first one, for a value set several times)
    setters = {}
    for frame in range(FIRST, LAST + 1):
        candidates = range(FIRST - 1, frame) if parallel_renders == 1 else range(FIRST - 1, LAST + 1)
        found = [f for f in candidates if abs(reds[frame] - set_after(mode, f)) < 1e-4]
        if not found:
            failures.append("frame %d has red %g, not a value set %s" % (
                frame, reds[frame], "before its callback" if parallel_renders == 1 else "by the callbacks"))
        else:
            setters[frame] = found[0]
    if parallel_renders == 1 and not failures:
        if mode == "every":
            order = [setters[f] for f in range(FIRST, LAST + 1)]
            if order != sorted(order):
                failures.append("the frames read the values out of the order they were set: %r" % order)
        else:
            news = [f for f in range(FIRST, LAST + 1) if abs(reds[f] - NEW) < 1e-4]
            if any(f <= CHANGE_AFTER for f in news):
                failures.append("a frame up to the change read the new value: %r" % reds)
            if not news or news != list(range(news[0], LAST + 1)):
                failures.append("the new value, once read, should stay, to the last frame: %r" % reds)
    if mode == "once":
        old = [f for f in range(WAIT, LAST + 1) if abs(reds[f] - NEW) >= 1e-4]
        if old:
            failures.append("the frames %r started after the change and didn't read the new value: %r" % (old, reds))
    return failures


def check_write_change(out_dir, mode, lines):
    """Checks a run that changed the Write node during its render: returns True on success."""
    ok = True
    old_name = mode + "_%03d.pfm"
    for frame in range(FIRST, LAST + 1):
        path = os.path.join(out_dir, old_name % frame)
        if not os.path.isfile(path):
            print("FAILED (%s): frame %d was not written to %s" % (mode, frame, old_name % frame))
            ok = False
        elif abs(pfm_red(path) - OLD) > 1e-4:
            print("FAILED (%s): frame %d has red %g, not %g" % (mode, frame, pfm_red(path), OLD))
            ok = False
    new_name = WRITE_MODES[mode]
    others = sorted(name for name in os.listdir(out_dir) if name.endswith(".pfm") and not name.startswith(mode + "_"))
    if new_name:
        expected = "after render: filename %s_###.pfm" % new_name
        # the second render, of frame FIRST, writes the new file name, the old file stays as the first render wrote it
        if others != ["%s_%03d.pfm" % (new_name, FIRST)]:
            print("FAILED (%s): the files of other names are %r, not only frame %d of the second render, to %s_###.pfm"
                  % (mode, others, FIRST, new_name))
            ok = False
    else:
        expected = "after render: outputComponents RGBA"
        if others:
            print("FAILED (%s): files written to another name: %r" % (mode, others))
            ok = False
    if expected not in lines:
        print("FAILED (%s): app.render() should return with the new value: %r expected" % (mode, expected))
        ok = False
    if "second render returned" not in lines:
        print("FAILED (%s): the render after the change did not return" % mode)
        ok = False
    if mode == "queued":
        markers = [line for line in lines if line in ("second render requested", "afterRender after the request")]
        if markers != ["second render requested", "afterRender after the request"]:
            print("FAILED (%s): the second render should be asked for before the first one ends: %r" % (mode, markers))
            ok = False
    return ok


def run_mode(renderer, cmd_wrapper, out_dir, script, mode, parallel_renders):
    """Runs the script with the given mode and number of parallel renders: returns True on success, SKIP if skipped,
    False on failure."""
    env = natronrunner.natron_env(out_dir, NATRON_VALUE_CHANGE_TEST_DIR=out_dir, NATRON_VALUE_CHANGE_TEST_MODE=mode)
    stdin_path = os.path.join(out_dir, "empty_stdin.py")  # the -t prompt reads its commands from stdin: none
    with open(stdin_path, "w") as f:
        f.write("")
    print("Mode %s, nParallelRenders=%d:" % (mode, parallel_renders))
    cmd = cmd_wrapper + [renderer, "--no-settings", "--setting", "nParallelRenders=%d" % parallel_renders, "-t", script]
    status, out = natronrunner.run(cmd, env, TIMEOUT, stdin=stdin_path)
    sys.stdout.write(out)
    if status is None:
        print("FAILED (%s): timeout after %d s" % (mode, TIMEOUT))
        return False
    if "SKIP:" in out:
        return natronrunner.SKIP
    print("NatronRenderer -t (%s) exited with status %d" % (mode, status))
    lines = [line.strip() for line in out.splitlines()]
    ok = True
    if status != 0:
        print("FAILED (%s): the exit status should be 0" % mode)
        ok = False
    if any("Render aborted" in line for line in lines):
        print("FAILED (%s): the value change aborted the render" % mode)
        ok = False
    if "render returned" not in lines:
        print("FAILED (%s): app.render() did not return" % mode)
        ok = False
    for frame in range(FIRST, LAST + 1):
        if lines.count("afterFrameRender %d" % frame) != 1:
            print("FAILED (%s): frame %d was rendered %d times, not once"
                  % (mode, frame, lines.count("afterFrameRender %d" % frame)))
            ok = False
    if mode in WRITE_MODES:
        return check_write_change(out_dir, mode, lines) and ok
    if mode == "once":
        if any(line.endswith("started before the change") for line in lines):
            print("FAILED (%s): a frame from %d on didn't wait for the change" % (mode, WAIT))
            ok = False
        if [line for line in lines if line.startswith("afterRender, aborted:")] != ["afterRender, aborted: False"]:
            print("FAILED (%s): afterRender should run once, not aborted" % mode)
            ok = False
    if mode == "movie":
        movie = os.path.join(out_dir, "movie.mov")
        if not os.path.isfile(movie) or os.path.getsize(movie) == 0:
            print("FAILED (%s): nothing written to %s" % (mode, movie))
            ok = False
        return ok
    reds = {}
    for frame in range(FIRST, LAST + 1):
        path = os.path.join(out_dir, "%s_%03d.pfm" % (mode, frame))
        if not os.path.isfile(path):
            print("FAILED (%s): frame %d was not written" % (mode, frame))
            ok = False
            continue
        pixel = pfm_pixel(path)
        reds[frame] = pixel[0]
        if mode == "once" and any(abs(c - pixel[0]) > 1e-4 for c in pixel):
            # the color set at once is read at once (KnobHelper::readDimensionsAsOne())
            print("FAILED (%s): frame %d read some channels of each color: %r" % (mode, frame, pixel))
            ok = False
    if len(reds) == LAST - FIRST + 1:
        for failure in check_values(mode, reds, parallel_renders):
            print("FAILED (%s, nParallelRenders=%d): %s" % (mode, parallel_renders, failure))
            ok = False
    return ok


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    if not os.environ.get("OCIO"):
        # the Write node fails without an OCIO config ("Invalid OCIO config")
        print("renderer value change test skipped: set OCIO to an OpenColorIO config")
        return natronrunner.SKIP
    cmd_wrapper = natronrunner.wrapper(argv[2:])
    out_dir = tempfile.mkdtemp(prefix="natron-value-change-test-")
    try:
        script = os.path.join(out_dir, "value_change_test.py")
        with open(script, "w") as f:
            f.write(SCRIPT)
        ok = True
        ran = 0
        for mode, parallel_renders in [("once", 1), ("every", 1), ("once", 2), ("every", 2), ("movie", 2),
                                       ("filename", 1), ("filename", 2), ("components", 1), ("components", 2),
                                       ("afterrender", 1), ("queued", 1)] + [(mode, 1) for mode in INDIRECT_MODES]:
            for name in os.listdir(out_dir):
                if name.endswith(".pfm") or name.endswith(".mov"):
                    os.remove(os.path.join(out_dir, name))
            ret = run_mode(argv[1], cmd_wrapper, out_dir, script, mode, parallel_renders)
            if ret == natronrunner.SKIP:
                print("mode %s skipped: a plug-in is missing (set OFX_PLUGIN_PATH to openfx-misc and openfx-io)" % mode)
                continue
            ran += 1
            if not ret:
                ok = False
        if ran == 0:
            return natronrunner.SKIP
        if ok:
            print("renderer value change test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
