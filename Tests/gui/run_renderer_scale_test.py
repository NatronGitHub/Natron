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

"""Headless test of the renders at a render scale of NatronRenderer and app.render() (#2413).

Usage: run_renderer_scale_test.py /path/to/NatronRenderer /path/to/test/OfxPlugins [--debugger]

A script builds Generator -> writer in a 100x60 project, with a test writer of Tests/OfxTestPlugin
(NatronTestPluginScaledWriter.cpp), which writes the image it gets to a PGM file: its File ("filename") at scale 1, its
Proxy File ("proxy") at another scale, which the script sets to proxy-<name>.pgm next to <name>.pgm, with its Proxy
Scale ("proxyScale", the scale the Proxy File is for: 0.5 unless a case sets another). The test reads the
size of each file back:
- app.render(writer, 1, 1) in a script run with -t: 100x60, as before, also with the keyword frameStep=1 (as in
  Natron 2.5), and no Proxy File; app.render(writer, 1, 1, 1, 0.5): 50x30 in the Proxy File, also with the keyword
  renderScale=0.5, and no File; a task (writer, 1, 1, 1, 0.25) of app.render(tasks): 25x15;
  app.render(writer, 1, 1, 1, 0.3) raises ValueError, and so does a list of tasks of which one has the scale 0.3,
  which renders none of them; a task of 6 items, or whose scale is not a number, raises TypeError. None of the failed
  calls writes a file. Exit status 0.
- NatronRenderer -w TestWriter script.py 1: 100x60; with --render-scale 0.5: 50x30 in the Proxy File;
  --render-scale 0.3 is refused (exit status 1, no file).
- --proxy-file TestWriter <file> sets the Proxy File of the render at 0.5, instead of the script's; it is refused (exit
  status 1, no file) with a relative path, a node that doesn't exist, a writer without a Proxy File, or with -t.
- --render-scale 0.25 writes 25x15 when the Proxy Scale is 0.25, and fails when it is 0.5, as app.render() at 0.25
  does; --render-scale 0.5 fails when the Proxy Scale is 1 (it must be between 0 and 1, excluded).
- a Proxy File that is empty, has another extension or is the same as the File fails the render at 0.5 with the
  writer's message (exit status 1, no file).
- the writer that renders only at scale 1 (as openfx-io's did): --render-scale 0.5 fails with a message, exit status 1,
  no file; app.render(writer, 1, 1, 1, 0.5) fails the same way, and app.render(writer, 1, 1) after it writes 100x60.
- a writer that renders at any scale but has no Proxy File: --render-scale 0.5 fails with Natron's message, exit
  status 1, and its File is not written.
- -o with --render-scale 0.5 is an error of the command line (the Write nodes of -o have no Proxy File): exit status
  1, no file.

Exit status: 0 on success, 1 on failure (also when the test plug-in is not in /path/to/test/OfxPlugins).
--debugger runs NatronRenderer under natron-lldb.sh, or set NATRON_TEST_WRAPPER (see natronrunner.py).
"""

import os
import shutil
import sys
import tempfile

import natronrunner

CASE_TIMEOUT = 60  # seconds per NatronRenderer run: the 21 runs (plus 10 s grace each) fit in the ctest TIMEOUT
SCALE_ERROR = "cannot render at the render scale 0.5"
EMPTY_PROXY_ERROR = "The Proxy File is empty"
SAME_PROXY_ERROR = "The Proxy File is the same as the File"
EXTENSION_PROXY_ERROR = "The Proxy File has another extension than the File"
PROXY_SCALE_ERROR = "The render scale 0.25 is not the Proxy Scale 0.5"
NO_PROXY_ERROR = "its writer has no Proxy File"
PROXY_SCALE_RANGE_ERROR = "The Proxy Scale is 1: set it between 0 and 1 (excluded)"

# NATRON_SCALE_TEST_RENDER: the renders of the script itself, "name[@proxyScale]:call;...", where call is a Python
# call of app.render() whose writer is "writer", e.g. "half:app.render(writer, 1, 1, 1, 0.5)"; it writes <name>.pgm, or
# proxy-<name>.pgm at another scale than 1, for which the writer's Proxy Scale is proxyScale (0.5 if not given). None:
# NatronRenderer renders the writer given with -w, whose Proxy Scale is NATRON_SCALE_TEST_PROXY_SCALE (0.5 if not
# set). NATRON_SCALE_TEST_PROXY: "empty", "file" or "ext" sets the Proxy File to "", to the File or to
# proxy-<name>.ppm (another extension), instead of proxy-<name>.pgm.
SCRIPT = """
import os
import sys
from NatronEngine import natron
OUT = os.environ["NATRON_SCALE_TEST_DIR"]
app.addFormat("ScaleTest 100x60 1")
app.getProjectParam("outputFormat").set("ScaleTest")
gen = app.createNode("net.natron.test.Generator")
writer = app.createNode(os.environ["NATRON_SCALE_TEST_WRITER"])
writer.setScriptName("TestWriter")
writer.connectInput(0, gen)


def set_files(name, proxy_scale):
    writer.getParam("filename").set(os.path.join(OUT, name + ".pgm"))
    proxy = writer.getParam("proxy")  # None for a writer that renders only at scale 1
    if proxy is not None:
        mode = os.environ.get("NATRON_SCALE_TEST_PROXY", "")
        if mode == "empty":
            proxy.set("")
        elif mode == "file":
            proxy.set(os.path.join(OUT, name + ".pgm"))
        elif mode == "ext":
            proxy.set(os.path.join(OUT, "proxy-" + name + ".ppm"))
        else:
            proxy.set(os.path.join(OUT, "proxy-" + name + ".pgm"))
        writer.getParam("proxyScale").set(float(proxy_scale))


set_files("out", os.environ.get("NATRON_SCALE_TEST_PROXY_SCALE") or "0.5")
for render in filter(None, os.environ.get("NATRON_SCALE_TEST_RENDER", "").split(";")):
    name, call = render.split(":", 1)
    name, _, proxy_scale = name.partition("@")
    set_files(name, proxy_scale or "0.5")
    try:
        eval(call)
        sys.stdout.write("rendered %s\\n" % name)
    except (TypeError, ValueError) as e:
        sys.stdout.write("%s %s: %s\\n" % (type(e).__name__, name, e))
    sys.stdout.flush()
"""


def pgm_size(path):
    """The (width, height) in the header of the PGM file path, or None if there is no such file."""
    try:
        with open(path, "rb") as f:
            header = f.read(64).split(b"\n")
    except OSError:
        return None
    if len(header) < 2 or header[0] != b"P5":
        return None
    width, height = header[1].split()
    return int(width), int(height)


def run_case(command, plugin_dir, out_dir, index, case):
    """Runs one case of CASES with NatronRenderer and checks its exit status, files and output.

    Args:
        command: the NatronRenderer command line (with its wrapper, if any).
        plugin_dir: the directory of the test plug-in, for OFX_PLUGIN_PATH.
        out_dir: the directory where the case writes its files, in its own subdirectory.
        index: the index of the case, which names its subdirectory.
        case: (name, writer plug-in ID, NatronRenderer options, in which "{dir}" is the directory of the case,
            arguments after the script (the frame range), renders of the script (NATRON_SCALE_TEST_RENDER), the Proxy
            File (NATRON_SCALE_TEST_PROXY), optionally followed by "@" and the Proxy Scale of the writer rendered with
            -w (NATRON_SCALE_TEST_PROXY_SCALE), expected exit status, expected sizes {file name: (width, height) or
            None for no file}, texts expected in the output).

    Returns:
        True if the case passed.
    """
    name, writer, options, after, renders, proxy, expected_status, sizes, texts = case
    proxy, _, proxy_scale = proxy.partition("@")
    case_dir = os.path.join(out_dir, "case_%d" % index)
    os.makedirs(case_dir)
    script = os.path.join(case_dir, "scale_test.py")
    with open(script, "w") as f:
        f.write(SCRIPT)
    env = natronrunner.natron_env(case_dir, OFX_PLUGIN_PATH=plugin_dir, NATRON_SCALE_TEST_DIR=case_dir,
                                  NATRON_SCALE_TEST_WRITER=writer, NATRON_SCALE_TEST_RENDER=renders,
                                  NATRON_SCALE_TEST_PROXY=proxy, NATRON_SCALE_TEST_PROXY_SCALE=proxy_scale)
    options = [option.replace("{dir}", case_dir) for option in options]
    status, out = natronrunner.run(command + ["--no-settings"] + options + [script] + after, env, CASE_TIMEOUT)
    print("=== %s: exit status %s" % (name, status))
    problems = []
    if status != expected_status:
        problems.append("exit status %s instead of %d" % (status, expected_status))
    for file_name, size in sizes.items():
        got = pgm_size(os.path.join(case_dir, file_name))
        if got != size:
            problems.append("%s: size %s instead of %s" % (file_name, got, size))
    for text in texts:
        if text not in out:
            problems.append('"%s" is not in the output' % text)
    if problems:
        print("FAILED (%s): %s\n%s" % (name, ", ".join(problems), out[-3000:]))
    return not problems


# the scripts that render run with -t: NatronRenderer then renders no writer after them
SCALED = "net.natron.test.ScaledWriter"
FULL_SIZE = "net.natron.test.FullSizeWriter"
NO_PROXY = "net.natron.test.NoProxyWriter"
HALF = ["--render-scale", "0.5", "-w", "TestWriter"]
CASES = [
    ("app.render() at the scales 1 and 0.5, a task at 0.25, invalid scales and tasks", SCALED, ["-t"], [],
     ";".join(["full:app.render(writer, 1, 1)",
               "fullstep:app.render(writer, 1, 1, frameStep=1)",
               "half:app.render(writer, 1, 1, 1, 0.5)",
               "halfkw:app.render(writer, 1, 1, renderScale=0.5)",
               "quarter@0.25:app.render([(writer, 1, 1, 1, 0.25)])",
               "invalid:app.render(writer, 1, 1, 1, 0.3)",
               "invalidtask:app.render([(writer, 1, 1, 1, 1), (writer, 1, 1, 1, 0.3)])",
               "sixitems:app.render([(writer, 1, 1, 1, 1, 0)])",
               "textscale:app.render([(writer, 1, 1, 1, 'half')])"]), "", 0,
     {"full.pgm": (100, 60), "proxy-full.pgm": None, "fullstep.pgm": (100, 60), "proxy-fullstep.pgm": None,
      "half.pgm": None, "proxy-half.pgm": (50, 30), "halfkw.pgm": None, "proxy-halfkw.pgm": (50, 30),
      "quarter.pgm": None, "proxy-quarter.pgm": (25, 15), "invalid.pgm": None, "proxy-invalid.pgm": None,
      "invalidtask.pgm": None, "proxy-invalidtask.pgm": None, "sixitems.pgm": None, "proxy-sixitems.pgm": None,
      "textscale.pgm": None, "proxy-textscale.pgm": None},
     ["rendered full", "rendered fullstep", "rendered half", "rendered halfkw", "rendered quarter",
      "ValueError invalid: Invalid render scale 0.3: it must be 1, 0.5, 0.25, 0.125, 0.0625 or 0.03125",
      "ValueError invalidtask: Invalid render scale 0.3", "TypeError sixitems: a task must have 3, 4 or 5 items",
      "TypeError textscale: the frames and the render scale of a task must be numbers"]),
    ("-w", SCALED, ["-w", "TestWriter"], ["1"], "", "", 0, {"out.pgm": (100, 60), "proxy-out.pgm": None}, []),
    ("-w --render-scale 0.5", SCALED, HALF, ["1"], "", "", 0, {"out.pgm": None, "proxy-out.pgm": (50, 30)}, []),
    ("--render-scale 0.3", SCALED, ["--render-scale", "0.3", "-w", "TestWriter"], ["1"], "", "", 1,
     {"out.pgm": None, "proxy-out.pgm": None}, ["--render-scale must be followed by"]),
    ("--proxy-file, --render-scale 0.5", SCALED, HALF + ["--proxy-file", "TestWriter", "{dir}/cli.pgm"], ["1"], "", "",
     0, {"out.pgm": None, "proxy-out.pgm": None, "cli.pgm": (50, 30)}, []),
    ("--proxy-file, a relative path", SCALED, HALF + ["--proxy-file", "TestWriter", "cli.pgm"], ["1"], "", "", 1,
     {"out.pgm": None, "proxy-out.pgm": None}, ["The proxy file name of TestWriter must be an absolute file path"]),
    ("--proxy-file, a node that doesn't exist", SCALED, HALF + ["--proxy-file", "NoWriter", "{dir}/cli.pgm"], ["1"],
     "", "", 1, {"out.pgm": None, "proxy-out.pgm": None, "cli.pgm": None}, ["NoWriter does not belong to the project"]),
    ("--proxy-file, a writer without a Proxy File", FULL_SIZE, HALF + ["--proxy-file", "TestWriter", "{dir}/cli.pgm"],
     ["1"], "", "", 1, {"out.pgm": None, "cli.pgm": None}, ["TestWriter has no Proxy File parameter"]),
    ("--proxy-file with -t", SCALED, ["-t", "--proxy-file", "TestWriter", "{dir}/cli.pgm"], [], "", "", 1,
     {"cli.pgm": None}, ["You cannot use the --proxy-file option in interactive or interpreter mode"]),
    ("an empty Proxy File, --render-scale 0.5", SCALED, HALF, ["1"], "", "empty", 1, {"out.pgm": None},
     [EMPTY_PROXY_ERROR]),
    ("the Proxy File is the File, --render-scale 0.5", SCALED, HALF, ["1"], "", "file", 1, {"out.pgm": None},
     [SAME_PROXY_ERROR]),
    ("a Proxy File with another extension, --render-scale 0.5", SCALED, HALF, ["1"], "", "ext", 1,
     {"out.pgm": None, "proxy-out.ppm": None}, [EXTENSION_PROXY_ERROR]),
    ("--render-scale 0.25, the Proxy Scale 0.25", SCALED, ["--render-scale", "0.25", "-w", "TestWriter"], ["1"], "",
     "@0.25", 0, {"out.pgm": None, "proxy-out.pgm": (25, 15)}, []),
    ("--render-scale 0.25, the Proxy Scale 0.5", SCALED, ["--render-scale", "0.25", "-w", "TestWriter"], ["1"], "",
     "@0.5", 1, {"out.pgm": None, "proxy-out.pgm": None}, [PROXY_SCALE_ERROR]),
    ("--render-scale 0.5, the Proxy Scale 1", SCALED, HALF, ["1"], "", "@1", 1, {"out.pgm": None, "proxy-out.pgm": None},
     [PROXY_SCALE_RANGE_ERROR]),
    ("app.render() at 0.25, the Proxy Scale 0.5", SCALED, ["-t"], [], "quarter:app.render(writer, 1, 1, 1, 0.25)", "",
     1, {"quarter.pgm": None, "proxy-quarter.pgm": None}, [PROXY_SCALE_ERROR]),
    ("an empty Proxy File, app.render() at 0.5", SCALED, ["-t"], [], "half:app.render(writer, 1, 1, 1, 0.5)", "empty",
     1, {"half.pgm": None}, [EMPTY_PROXY_ERROR]),
    ("a writer that renders only at scale 1, --render-scale 0.5", FULL_SIZE, HALF, ["1"], "", "", 1, {"out.pgm": None},
     [SCALE_ERROR]),
    ("a writer that renders only at scale 1, app.render() at 0.5 then 1", FULL_SIZE, ["-t"], [],
     "half:app.render(writer, 1, 1, 1, 0.5);full:app.render(writer, 1, 1)", "", 1,
     {"half.pgm": None, "full.pgm": (100, 60)}, [SCALE_ERROR, "rendered full"]),
    ("a writer that renders at any scale without a Proxy File, --render-scale 0.5", NO_PROXY, HALF, ["1"], "", "", 1,
     {"out.pgm": None}, [SCALE_ERROR, NO_PROXY_ERROR]),
    ("-o with --render-scale 0.5", SCALED, ["-o", "{dir}/o.pgm", "--render-scale", "0.5"], ["1"], "", "", 1,
     {"o.pgm": None, "out.pgm": None},
     ["The -o option renders only at scale 1: for a render at a render scale, use -w with --proxy-file"]),
]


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
    command = natronrunner.wrapper(argv[3:]) + [renderer]
    out_dir = tempfile.mkdtemp(prefix="natron-renderer-scale-test-")
    try:
        ok = True
        for index, case in enumerate(CASES):
            if not run_case(command, plugin_dir, out_dir, index, case):
                ok = False
        if ok:
            print("renderer scale test passed")
        return 0 if ok else 1
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
