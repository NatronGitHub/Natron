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
callback says that the render is in the middle. The render still holds the effect of ClipGetImage then, and drops its
last reference on a render thread: the effect is destroyed later, on the main thread (GPUContextPool::EffectDeleter). NatronRenderer runs no
event loop during and after a blocking render, so that destruction must still happen before the plug-ins are unloaded:
it crashed at exit when it came after (in ~AppManager(), on the plug-in cache already freed).
With NATRON_TEST_PLUGIN_ACTION_LOG set, the test plug-ins log their kOfxActionLoad and kOfxActionUnload, with the
number of live instances: each one must be unloaded once, with no instance left. Two runs: the script ends by itself,
and with sys.exit() (which unloads the plug-ins through another path, see run_renderer_exit_unload_test.py). The exit
status must be the one of the script.
A third run deletes the Write node itself (#2524): its deletion removes its Python variable (app.Write1) before its
render stops, and its next render callback failed ("Failed to run callback", an AttributeError). Its afterFrameRender
callback waits until the deletion is done, so that the next callbacks (afterFrameRender, then afterRender, which runs
when the render stops) always come after it. The render is aborted now: its callbacks don't run once the node is
deleted.

Exit status: 0 on success, 1 on failure (also when the test plug-in is not in /path/to/test/OfxPlugins).
--debugger runs NatronRenderer under natron-lldb.sh, or set NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner

CASE_TIMEOUT = 120  # seconds per NatronRenderer run: the 3 runs (plus 10 s grace each) must fit in the ctest TIMEOUT
FRAMES = 200

SCRIPT = """
import os
import sys
import threading
import __main__
from NatronEngine import natron
OUT = %(out)r
gen = app.createNode("net.natron.test.Generator")
fetch = app.createNode("net.natron.test.ClipGetImage")
fetch.connectInput(0, gen)
# the test writer, for its file extension
write = app.createWriter(os.path.join(OUT, "frame_####.natrontestversion"))
write.connectInput(0, fetch)
middle = threading.Event()
deleted_event = threading.Event()
def afterFrame(frame, thisNode, app):
    if frame == %(middle)d:
        middle.set()
        if %(wait)r:
            # the render goes on once the node is deleted, so that its next callback comes after the deletion
            deleted_event.wait(30)
__main__.afterFrame = afterFrame
write.getParam("afterFrameRender").set("afterFrame")
def afterRender(aborted, thisNode, app):
    pass
__main__.afterRender = afterRender
# it runs when the render stops, also after the deletion of the Write node
write.getParam("afterRender").set("afterRender")
# the render on a Python thread, so that the main thread deletes the node during the render, as the Natron GUI does
# (a node may only be deleted on the main thread)
render = threading.Thread(target=lambda: app.render(write, 1, %(frames)d))
render.start()
deleted = middle.wait(60)
if deleted:
    %(victim)s.destroy(True)
    deleted_event.set()
    sys.stdout.write("deleted during the render\\n"); sys.stdout.flush()
render.join()
sys.stdout.write("render returned, deleted: %%s\\n" %% deleted); sys.stdout.flush()
"""

CASES = [
    # (name, node deleted, its afterFrameRender callback waits for the deletion, script ending, expected exit status)
    ("the script ends", "fetch", False, "", 0),
    ("sys.exit() after the render", "fetch", False, "sys.exit(3)\n", 3),
    # sys.exit(): with the script's Write node gone, NatronRenderer would then fail to render the project's writers
    ("the Write node is deleted", "write", True, "sys.exit(0)\n", 0),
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
    name, victim, wait, ending, expected_status = case
    frames_dir = os.path.join(out_dir, "frames_%d" % index)
    os.makedirs(frames_dir)
    script = os.path.join(out_dir, "delete_during_render_%d.py" % index)
    with open(script, "w") as f:
        f.write(SCRIPT % {"out": frames_dir, "middle": FRAMES // 2, "frames": FRAMES, "victim": victim,
                             "wait": wait} + ending)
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
    if "deleted during the render" not in out or "render returned, deleted: True" not in out:
        print("FAILED (%s): the node was not deleted during the render" % name)
        ok = False
    if status != expected_status:
        print("FAILED (%s): the exit status should be %d" % (name, expected_status))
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
            if not run_case(renderer, cmd_wrapper, plugin_dir, out_dir, index, case):
                ok = False
        if ok:
            print("renderer delete during render test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
