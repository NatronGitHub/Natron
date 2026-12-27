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

"""Headless test: a node deleted during a NatronRenderer render is destroyed before the plug-ins are unloaded (#2240).

Usage: run_renderer_delete_during_render_test.py /path/to/NatronRenderer /path/to/test/OfxPlugins [--debugger]

The script renders Generator -> ClipGetImage -> Write (the test writer of Tests/OfxTestPlugin, which writes nothing)
with app.render() on a Python thread, and the main thread deletes ClipGetImage when the Write's afterFrameRender
callback says that the render is in the middle. The callbacks of that frame and the later ones wait until the deletion
has returned, so that the render still runs then, also with the frames rendered in parallel (Number of parallel
renders), and the Write's afterRender callback says whether the deletion had returned when the render ended: the case
fails if it had not. The render still holds the effect of ClipGetImage then, and drops its last reference on a render
thread: the effect is destroyed later, on the main thread (GPUContextPool::EffectDeleter). NatronRenderer runs no event
loop during and after a blocking render, so that destruction must still happen before the plug-ins are unloaded: it
crashed at exit when it came after (in ~AppManager(), on the plug-in cache already freed). With
NATRON_TEST_PLUGIN_ACTION_LOG set, the test plug-ins log their kOfxActionLoad and kOfxActionUnload, with the number of
live instances: each one must be unloaded once, with no instance left. Two runs: the script ends by itself, and with
sys.exit() (which unloads the plug-ins through another path, see run_renderer_exit_unload_test.py). The exit status must
be the one of the script.
A third run deletes the Write node itself (#2524): its deletion removed its Python variable (app.Write1) before its
render stopped, and its next render callback failed ("Failed to run callback", an AttributeError). Its afterFrameRender
callback waits until the deletion has started, from the middle frame on, so that the deletion comes while the render
runs: the frames are rendered in parallel (Number of parallel renders), and the frames after the middle one, rendered by
the other render threads while the middle one waits, wait too. Otherwise those threads rendered the remaining frames
meanwhile, and the render could end before the deletion reached it. It must not wait for the deletion to end: in
NatronRenderer, Effect.destroy() quits the render of the node and waits for it before it destroys the node
(Node::destroyNode(), #2623), and that render is the one running the callback. The render is aborted then: its callbacks
don't run once the node is deleted, but its afterRender callback, which runs once its render threads have returned and
before the node is deleted, says whether it was aborted. The case fails if it was not: the render had ended by itself
before the deletion reached it, and the case tested nothing.
A fourth run puts the three nodes in a Group and deletes the Group while a second app.render() of the same Write, from
another Python thread, waits in the Write's queue (the case checks that it is still waiting before the deletion). The
deletion quits the Write's render without restarts (and fails as the third run does if the render was not aborted). The
end of the first render then launches the queued one (DefaultScheduler::endRender()), which the render engine refuses:
the refused render must release its app.render(), which waited forever before.
A fifth run calls natron.quit() from the afterFrameRender callback of the first render, while a second app.render() of
the Write waits in its queue. The quit stops the render without waiting, and allows restarts: the end of the first
render launches the queued one while the Write's thread stops, which accepts it, to run once the stop is over. The
afterRender callback, which runs after that launch, holds the stop until the script is about to call app.closeProject(),
and 3 s more (the case fails if the close doesn't come within 30 s). The close's blocking quit forbids restarts and
cancels that start: the cancelled render must release its app.render(), which waited forever before (and Python's
shutdown with it, since it waits for the script's threads). The exit's own
blocking quit can't test this: it comes after Python's shutdown, which waits for the second render, so the render
restarts and runs.

Exit status: 0 on success, 1 on failure (also when the test plug-in is not in /path/to/test/OfxPlugins).
--debugger runs NatronRenderer under natron-lldb.sh, or set NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile
import time

import natronrunner

CASE_TIMEOUT = 120  # seconds per NatronRenderer run: the 5 runs (plus 10 s grace each) must fit in the ctest TIMEOUT
FRAMES = 200

SCRIPT = """
import os
import sys
import threading
import time
import __main__
from NatronEngine import natron
OUT = %(out)r
group = app.createNode("fr.inria.built-in.Group") if %(in_group)r else None
gen = app.createNode("net.natron.test.Generator", -1, group)
fetch = app.createNode("net.natron.test.ClipGetImage", -1, group)
fetch.connectInput(0, gen)
# the test writer, for its file extension
write = app.createWriter(os.path.join(OUT, "frame_####.natrontestversion"), group)
write.connectInput(0, fetch)
middle = threading.Event()
deleted_event = threading.Event()
queued_event = threading.Event()
quit_event = threading.Event()
stopping_event = threading.Event()
closing_event = threading.Event()
gave_up_event = threading.Event()
def afterFrame(frame, thisNode, app):
    if frame == %(middle)d:
        middle.set()
    if frame >= %(middle)d and %(wait)r in ("destroyed", "deleted", "queued") and not gave_up_event.is_set():
        # the render goes on once the deletion of ClipGetImage has returned, or once the deletion of the Write or its
        # Group has started (in the case with a render queued, after the second render is queued), which then waits
        # for this render to stop: waiting for its end here would hold the deletion until this wait timed out. The
        # frames after the middle one wait too: the other render threads render them while the middle one waits, and
        # would end the render meanwhile.
        if not deleted_event.wait(30):
            # the later frames don't wait: the case fails before its timeout
            gave_up_event.set()
            if %(wait)r == "destroyed":
                sys.stdout.write("TIMEOUT: the deletion did not return\\n"); sys.stdout.flush()
            else:
                sys.stdout.write("TIMEOUT: the deletion did not start\\n"); sys.stdout.flush()
    if frame == %(middle)d and %(wait)r == "quit":
        # the render goes on once the second render is queued, so that the quit comes while it runs
        if not queued_event.wait(30):
            sys.stdout.write("TIMEOUT: the second render was not queued\\n"); sys.stdout.flush()
        natron.quit()
        quit_event.set()
__main__.afterFrame = afterFrame
write.getParam("afterFrameRender").set("afterFrame")
first_render_ended = threading.Event()
def afterRender(aborted, thisNode, app):
    if %(wait)r == "destroyed" and not first_render_ended.is_set():
        # once its render threads have returned: the deletion of ClipGetImage, which doesn't stop the render, must have
        # returned before
        first_render_ended.set()
        sys.stdout.write("first render ended, ClipGetImage deleted: %%s\\n" %% deleted_event.is_set())
        sys.stdout.flush()
    if %(wait)r in ("deleted", "queued") and not first_render_ended.is_set():
        # the first render's, once its render threads have returned: aborted by the deletion, or ended by itself
        # before the deletion reached it (then the case tested nothing)
        first_render_ended.set()
        sys.stdout.write("first render ended, aborted: %%s\\n" %% aborted); sys.stdout.flush()
    if %(wait)r == "quit" and quit_event.is_set() and not first_render_ended.is_set():
        # the first render's, after the quit: the next queued render is launched, and the Write's thread is stopping
        first_render_ended.set()
        stopping_event.set()
        # the stop lasts until the close's blocking quit has had the time to reach the Write's thread
        if closing_event.wait(30):
            time.sleep(3)
            sys.stdout.write("the close came while the render stopped\\n"); sys.stdout.flush()
__main__.afterRender = afterRender
# it runs when the render stops, before a deleted Write node is destroyed; no callback of the node runs after that
# (#2524)
write.getParam("afterRender").set("afterRender")
# the render on a Python thread, so that the main thread deletes the node during the render, as the Natron GUI does
# (a node may only be deleted on the main thread)
render = threading.Thread(target=lambda: app.render(write, 1, %(frames)d))
render.start()
deleted = middle.wait(60)
second = None
if deleted and %(wait)r in ("queued", "quit"):
    # a second render of the same Write, queued behind the first one (OutputEffectInstance::renderFullSequence())
    second = threading.Thread(target=lambda: app.render(write, 1, %(frames)d))
    second.start()
    # app.render() doesn't return before the render is done or refused: still alive, it waits in the queue
    second.join(1)
    if second.is_alive():
        sys.stdout.write("second render queued\\n"); sys.stdout.flush()
    queued_event.set()
if %(wait)r == "quit":
    if quit_event.wait(30):
        sys.stdout.write("quit requested\\n"); sys.stdout.flush()
    # while the Write's thread stops, with the next render accepted: the blocking quit of the close cancels it
    if stopping_event.wait(30):
        closing_event.set()
        app.closeProject()
        sys.stdout.write("project closed while the render stopped\\n"); sys.stdout.flush()
        if second is not None:
            second.join(30)
            if not second.is_alive():
                sys.stdout.write("second render returned\\n"); sys.stdout.flush()
elif deleted:
    if %(wait)r != "destroyed":
        deleted_event.set()
    %(victim)s.destroy(True)
    # ClipGetImage: its deletion returned without waiting for the render of the Write, which goes on now
    deleted_event.set()
    sys.stdout.write("deleted during the render\\n"); sys.stdout.flush()
if %(wait)r != "quit":
    render.join()
    sys.stdout.write("render returned, deleted: %%s\\n" %% deleted); sys.stdout.flush()
    if second is not None:
        second.join()
        sys.stdout.write("second render returned\\n"); sys.stdout.flush()
"""

CASES = [
    # (name, node deleted, the nodes are in a Group, what its afterFrameRender callback waits for from the middle frame
    #  on ("destroyed": the end of the deletion, "deleted": the start of the deletion, "queued": a second render queued,
    #  then the start of the deletion, "quit": at the middle frame only, a second render queued, then natron.quit() and
    #  app.closeProject()), script ending, expected exit status)
    ("the script ends", "fetch", False, "destroyed", "", 0),
    ("sys.exit() after the render", "fetch", False, "destroyed", "sys.exit(3)\n", 3),
    # sys.exit(): with the script's Write node gone, NatronRenderer would then fail to render the project's writers
    ("the Write node is deleted", "write", False, "deleted", "sys.exit(0)\n", 0),
    ("the Group of the Write is deleted with a render queued", "group", True, "queued", "sys.exit(0)\n", 0),
    ("natron.quit() then app.closeProject() with a render queued", None, False, "quit", "", 0),
]


def check_log(log_path):
    """Returns the error messages: each loaded plug-in must be unloaded once, with no live instance."""
    errors = []
    loads = {}
    unloads = {}
    try:
        with open(log_path) as f:
            lines = f.read().splitlines()
    except OSError:
        lines = []
    for line in lines:
        words = line.split()
        if len(words) >= 2 and words[0] == "load":
            loads[words[1]] = loads.get(words[1], 0) + 1
        elif len(words) >= 3 and words[0] == "unload":
            unloads[words[1]] = unloads.get(words[1], 0) + 1
            if words[2] != "live=0":
                errors.append("%s was unloaded with an instance left (%s)" % (words[1], words[2]))
    if not loads.get("ClipGetImage"):
        errors.append("ClipGetImage was never loaded")
    for pid in sorted(set(loads) | set(unloads)):
        if loads.get(pid, 0) != unloads.get(pid, 0):
            errors.append("%s: kOfxActionLoad %d time(s), kOfxActionUnload %d time(s)"
                          % (pid, loads.get(pid, 0), unloads.get(pid, 0)))
    return errors


def run_case(renderer, cmd_wrapper, plugin_dir, out_dir, index, case):
    name, victim, in_group, wait, ending, expected_status = case
    frames_dir = os.path.join(out_dir, "frames_%d" % index)
    os.makedirs(frames_dir)
    script = os.path.join(out_dir, "delete_during_render_%d.py" % index)
    with open(script, "w") as f:
        f.write(SCRIPT % {"out": frames_dir, "middle": FRAMES // 2, "frames": FRAMES, "victim": victim,
                             "wait": wait, "in_group": in_group} + ending)
    log_path = os.path.join(out_dir, "actions_%d.log" % index)
    env = natronrunner.natron_env(out_dir, OFX_PLUGIN_PATH=plugin_dir, NATRON_TEST_PLUGIN_ACTION_LOG=log_path,
                                  NATRON_DISK_CACHE_PATH=os.path.join(out_dir, "cache_%d" % index))
    cmd = cmd_wrapper + [renderer, "--no-settings", script]
    print("=== %s" % name)
    status, out = natronrunner.run(cmd, env, CASE_TIMEOUT)
    sys.stdout.write(out)
    if status is None:
        print("FAILED (%s): timeout after %d s" % (name, CASE_TIMEOUT))
        return False
    print("NatronRenderer exited with status %d" % status)
    ok = True
    if wait == "quit":
        if "quit requested" not in out:
            print("FAILED (%s): natron.quit() was not called during the render" % name)
            ok = False
        if "project closed while the render stopped" not in out or "the close came while the render stopped" not in out:
            print("FAILED (%s): the project was not closed while the render stopped" % name)
            ok = False
    elif "deleted during the render" not in out or "render returned, deleted: True" not in out:
        print("FAILED (%s): the node was not deleted during the render" % name)
        ok = False
    if victim == "fetch" and "first render ended, ClipGetImage deleted: True" not in out:
        # the deletion came after the render of the Write: the case tested a deletion outside a render
        print("FAILED (%s): the render of the Write ended before the deletion of ClipGetImage" % name)
        ok = False
    if victim in ("write", "group") and "first render ended, aborted: True" not in out:
        # the render of the Write was not aborted by the deletion: it ended by itself first, and the case tested nothing
        print("FAILED (%s): the render of the Write ended before its deletion" % name)
        ok = False
    if wait in ("queued", "quit") and "second render queued" not in out:
        # it returned at once: it was not queued, and the case tested nothing
        print("FAILED (%s): the second render was not waiting in the queue" % name)
        ok = False
    if wait in ("queued", "quit") and "second render returned" not in out:
        print("FAILED (%s): the queued render did not return" % name)
        ok = False
    if status != expected_status:
        print("FAILED (%s): the exit status should be %d" % (name, expected_status))
        ok = False
    # a wait of the script timed out: the case went on, but not in the order it tests
    if "TIMEOUT: " in out:
        print("FAILED (%s): a wait of the script timed out" % name)
        ok = False
    # a render that failed (a callback, the writer, an exception in a render thread): its abort is not the deletion's
    if "Error while rendering" in out or "Error caught while rendering" in out:
        print("FAILED (%s): the render failed" % name)
        ok = False
    # the callbacks of the deleted Write node don't run (#2524)
    if "Failed to run callback" in out:
        print("FAILED (%s): a render callback failed" % name)
        ok = False
    for error in check_log(log_path):
        print("FAILED (%s): %s" % (name, error))
        ok = False
    return ok


def main(argv):
    if len(argv) < 3:
        sys.stderr.write(__doc__)
        return 2
    renderer = argv[1]
    plugin_dir = argv[2]
    if not os.path.isdir(os.path.join(plugin_dir, "NatronTestPlugin.ofx.bundle")):
        # it is built with the Tests: missing, it is a broken build, not a reason to skip
        print("FAILED: the test plug-in is not in %s" % plugin_dir)
        return 1
    cmd_wrapper = natronrunner.wrapper(argv[3:])
    out_dir = tempfile.mkdtemp(prefix="natron-delete-during-render-test-")
    try:
        ok = True
        for index, case in enumerate(CASES):
            start = time.monotonic()
            if not run_case(renderer, cmd_wrapper, plugin_dir, out_dir, index, case):
                ok = False
            print("=== %s: %.1f s" % (case[0], time.monotonic() - start))
        if ok:
            print("renderer delete during render test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
