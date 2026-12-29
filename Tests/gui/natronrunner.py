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

"""Helpers shared by the test drivers of Tests/gui (run_*.py), which ctest runs with the host Python.

write_png() is also used by GUI tests, inside Natron.

A driver starts Natron or NatronRenderer (the path is its first argument), checks the exit status
and the output, and exits with 0 (pass), SKIP (77, skipped) or 1 (fail). The option --debugger
runs Natron under natron-lldb.sh, which prints a backtrace on a crash; the environment variable
NATRON_TEST_WRAPPER gives another wrapper command (e.g. "valgrind -q").
"""

import os
import re
import shlex
import signal
import struct
import subprocess
import sys
import threading
import time
import zlib

SKIP = 77
HERE = os.path.dirname(os.path.abspath(__file__))


def wrapper(options):
    """The command that runs Natron, from the driver's options: natron-lldb.sh for --debugger."""
    if "--debugger" in options:
        return [os.path.join(HERE, "natron-lldb.sh")]
    if os.environ.get("NATRON_TEST_WRAPPER"):
        return shlex.split(os.environ["NATRON_TEST_WRAPPER"])
    return []


def natron_env(out_dir, **variables):
    """The environment of a Natron run: a copy of os.environ, with variables added (None: removed).

    The disk cache (and the OFX plug-in cache) is in out_dir unless NATRON_DISK_CACHE_PATH is set: the
    user's one is shared by every Natron of this version, e.g. a concurrent test run (#1569). Debug
    builds trap no floating point exception (#1537), as with Natron --test.
    """
    env = dict(os.environ)
    if not env.get("NATRON_DISK_CACHE_PATH"):
        env["NATRON_DISK_CACHE_PATH"] = os.path.join(out_dir, "cache")
    env["NATRON_NO_FP_TRAPS"] = "1"
    for name, value in variables.items():
        if value is None:
            env.pop(name, None)
        else:
            env[name] = value
    return env


# False for a Natron that has no --cache-dir option (the packages and commits before 2026-12-04, which the render soak
# test may run: see has_cache_dir_option()): with_cache_dir() then leaves the commands unchanged. Such a Natron still
# keeps its cache version in the user's preferences (#2276): harmless on the CI runners. Set once, by the driver.
CACHE_DIR_OPTION = True


def has_cache_dir_option(program, timeout=120):
    """Whether "program -h" lists the --cache-dir option.

    program is the command list of Natron or NatronRenderer, wrapper included (natron-lldb.sh passes its output
    through).

    The drivers that run a Natron package rather than the build tree's Natron (run_render_soak_test.py) call it
    and set CACHE_DIR_OPTION: an older Natron rejects the option, and every run would fail at once.
    """
    try:
        result = subprocess.run(program + ["-h"], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=timeout, check=False)
    except (OSError, subprocess.TimeoutExpired):
        return True  # the run itself will tell what is wrong
    return b"--cache-dir" in result.stdout


def with_cache_dir(cmd, env):
    """cmd with "--cache-dir <NATRON_DISK_CACHE_PATH of env>" after the Natron program (#2276).

    Each Natron run of a driver has a private disk cache folder (see natron_env()), given on the command line:
    Natron then keeps the cache version of that folder in it, never in the user's preferences, where it would
    make an installed Natron of another cache version clear its disk caches. The program is the first element
    whose name starts with "Natron" (Natron, NatronRenderer), after the wrapper if there is one. A command that
    already has --cache-dir, has no such program, or an environment without NATRON_DISK_CACHE_PATH (e.g. a test
    of the "Disk cache path" preference) is returned unchanged, and so is every command when CACHE_DIR_OPTION is
    False (NATRON_DISK_CACHE_PATH alone then gives the private folder).
    """
    folder = env.get("NATRON_DISK_CACHE_PATH")
    if not CACHE_DIR_OPTION or not folder or "--cache-dir" in cmd:
        return cmd
    for i, arg in enumerate(cmd):
        if os.path.basename(arg).startswith("Natron"):
            return cmd[:i + 1] + ["--cache-dir", folder] + cmd[i + 1:]
    return cmd


def descendants(pid):
    """The pids of all the descendants of pid (needs pgrep, else none)."""
    try:
        out = subprocess.check_output(["pgrep", "-P", str(pid)], stderr=subprocess.DEVNULL)
    except (OSError, subprocess.CalledProcessError):
        return []
    ret = []
    for child in out.split():
        child = int(child)
        ret += descendants(child) + [child]
    return ret


def _kill(proc, pids):
    """SIGKILLs proc, its process group and pids (its descendants, listed before it was terminated)."""
    if sys.platform == "win32":
        # no process groups nor SIGKILL: taskkill kills the whole tree
        subprocess.call(["taskkill", "/T", "/F", "/PID", str(proc.pid)],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            proc.kill()
        except OSError:
            pass
        return
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except OSError:
        pass
    for pid in pids + [proc.pid]:
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass


def kill_tree(proc):
    """Kills proc, its process group, and all its descendants (proc's output is not read).

    Under lldb, Natron runs in its own process group, below debugserver, so killing the group of
    the wrapper is not enough. A wrapper such as natron-lldb.sh gets 10 s to kill its inferior first.
    """
    pids = []
    if sys.platform != "win32":  # on Windows, terminate() kills proc at once: taskkill could not find its tree
        # before the wrapper exits: its children are then no longer its descendants
        pids = descendants(proc.pid)
        try:
            proc.terminate()
            proc.wait(timeout=10)
        except (OSError, subprocess.TimeoutExpired):
            pass
    _kill(proc, pids)
    proc.wait()


def run(cmd, env, timeout, stdin=None):
    """Runs cmd and returns (exit status, output), or (None, output) after a timeout.

    The output is stdout and stderr, decoded, with "\\n" line ends. stdin is the path of a file to read
    stdin from (natron-lldb.sh reads it from NATRON_LLDB_STDIN), or None for the null device. The
    command runs in its own process group: on a timeout, it is killed with its wrapper and its
    descendants, at most 10 s later. The private disk cache folder of env is given with --cache-dir
    (see with_cache_dir()).
    """
    cmd = with_cache_dir(cmd, env)
    print("Running: " + " ".join(cmd) + (" < " + stdin if stdin else ""))
    sys.stdout.flush()
    if stdin:
        env = dict(env, NATRON_LLDB_STDIN=stdin)
    with open(stdin, "rb") if stdin else open(os.devnull, "rb") as stdin_file:
        proc = subprocess.Popen(cmd, env=env, stdin=stdin_file, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                start_new_session=(sys.platform != "win32"))
        try:
            try:
                out, _ = proc.communicate(timeout=timeout)
                status = proc.returncode
            except subprocess.TimeoutExpired:
                print("timeout after %g s: killing the process and its wrapper" % timeout)
                out = None
                pids = []
                if sys.platform != "win32":  # on Windows, terminate() kills proc at once: taskkill needs its tree
                    pids = descendants(proc.pid)
                    # a wrapper such as natron-lldb.sh kills its inferior and prints its log: keep reading it
                    proc.terminate()
                    try:
                        out, _ = proc.communicate(timeout=10)
                    except subprocess.TimeoutExpired:
                        pass
                _kill(proc, pids)  # also the descendants that the wrapper left behind
                if out is None:
                    out, _ = proc.communicate()
                status = None
        except BaseException:  # e.g. KeyboardInterrupt, also during the kill: don't leave Natron running
            _kill(proc, descendants(proc.pid) if sys.platform != "win32" else [])
            proc.wait()
            raise
    return status, out.decode(errors="replace").replace("\r\n", "\n")


def run_with_progress(cmd, env, idle_timeout, progress):
    """Runs cmd as run() does, with no time limit while it makes progress.

    The command is stopped as after a timeout of run() when no output line for which progress(line) is true (line is
    a str without its line end) has come for idle_timeout seconds: a run of many steps that print one such line each
    is bounded by the time of one step, not by the time of all of them.

    The output read 10 s after the command ended is returned, and a line says when a descendant still held it then.

    Returns:
      (exit status, output), or (None, output) if the command was stopped.
    """
    cmd = with_cache_dir(cmd, env)
    print("Running: " + " ".join(cmd))
    sys.stdout.flush()
    chunks = []
    last_progress = [time.monotonic()]
    with open(os.devnull, "rb") as stdin_file:
        proc = subprocess.Popen(cmd, env=env, stdin=stdin_file, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                start_new_session=(sys.platform != "win32"))

        def read():
            for line in proc.stdout:
                chunks.append(line)
                if progress(line.decode(errors="replace").rstrip("\r\n")):
                    last_progress[0] = time.monotonic()

        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        status = None
        try:
            while status is None:
                try:
                    status = proc.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    if time.monotonic() - last_progress[0] > idle_timeout:
                        print("no progress for %g s: killing the process and its wrapper" % idle_timeout)
                        kill_tree(proc)  # a wrapper such as natron-lldb.sh gets 10 s to print its log
                        break
        except BaseException:  # e.g. KeyboardInterrupt: don't leave Natron running
            _kill(proc, descendants(proc.pid) if sys.platform != "win32" else [])
            proc.wait()
            raise
        # the pipe closes when the command and its descendants are gone
        reader.join(10)
        if reader.is_alive():
            chunks.append(b"\n(output cut: a process still held the output 10 s after the command ended)\n")
    return status, b"".join(list(chunks)).decode(errors="replace").replace("\r\n", "\n")


def run_ok(cmd, env, timeout):
    """Runs cmd with run(), prints its output, and checks that it exits with status 0.

    Returns:
      The output, or None (with the reason printed) after a timeout or another exit status.
    """
    status, output = run(cmd, env, timeout)
    sys.stdout.write(output)
    if status is None:
        print("FAILED: timeout")
        return None
    print("exit status %d" % status)
    if status != 0:
        print("FAILED: the exit status should be 0")
        return None
    return output


def write_png(path, width=320, height=240):
    """Writes an 8-bit RGB test image: a colour gradient with a white square."""
    rows = []
    for y in range(height):
        row = bytearray([0])  # filter type None
        for x in range(width):
            if width // 3 < x < width // 2 and height // 3 < y < height // 2:
                row += b"\xff\xff\xff"
            else:
                row += bytes((255 * x // width, 255 * y // height, 128))
        rows.append(bytes(row))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(b"".join(rows))))
        f.write(chunk(b"IEND", b""))


# The 2.5 text project of the ProjectFileFormat tests, and XML fragments of it that the drivers replace
TEST_PROJECT = os.path.join(os.path.dirname(HERE), "data", "ProjectFileFormat-2.5.ntp")
# Saved by the Natron GUI, with GUI data: node positions, sizes and colours, a Backdrop, a Group, a Viewer (see
# run_project_gui_data_test.py), and the same project saved as Python
GUI_TEST_PROJECT = os.path.join(os.path.dirname(HERE), "data", "ProjectGuiData.ntp")
GUI_TEST_PYTHON_PROJECT = os.path.join(os.path.dirname(HERE), "data", "ProjectGuiData.py")
# The nodes of the GUI test projects but their Viewer, by fully qualified name: [position, size, colour]
GUI_TEST_NODES = {
    "Dot1": [[100, 200], [16, 16], [0.8, 0.2, 0.1]],
    "Dot2": [[100, 320], [16, 16], [0.7, 0.7, 0.7]],
    "Backdrop1": [[40, 150], [300, 260], [0.2, 0.4, 0.6]],
    "Group1": [[420, 200], [104, 30], [0.5, 0.3, 0.7]],
    "Group1.Dot3": [[10, 20], [16, 16], [0.1, 0.9, 0.3]],
}
VIEWER_PLUGIN_ID = b"fr.inria.built-in.Viewer"
VIEWER_PLUGIN_TAG = b"<Plugin_id>" + VIEWER_PLUGIN_ID + b"</Plugin_id>"
BACKGROUND_TAG = b"<Background_project>1</Background_project>"
GUI_TAG = b"<Background_project>0</Background_project>"  # saved by the GUI
DOT_PLUGIN_TAG = b"<Plugin_id>fr.inria.built-in.Dot</Plugin_id>"
MISSING_PLUGIN_TAG = b"<Plugin_id>fr.inria.built-in.NoSuchPlugin</Plugin_id>"
# The first or second line of a Python project (NATRON_PROJECT_PYTHON_MAGIC, see Project::isPythonProjectFile())
PYTHON_PROJECT_MAGIC = b"# Natron Project"


def is_python_project(path):
    """True if path is a Python project (not a script that makes one): the magic line in its first two lines."""
    with open(path, "rb") as f:
        head = f.read(256)
    return PYTHON_PROJECT_MAGIC in [line.strip() for line in head.splitlines()[:2]]


def replace_first(data, old, new, after=None):
    """Replaces the first occurrence of old, or the first one after after.

    Args:
      data: the project file contents (bytes).
      old: the bytes to replace.
      new: the replacement.
      after: if given, only an occurrence of old after the first occurrence
        of after is replaced.

    Returns:
      The new contents.

    Raises:
      ValueError: old (or after) is not in data.
    """
    start = 0
    if after is not None:
        start = data.find(after)
        if start == -1:
            raise ValueError("%r not found in the test project" % after)
    index = data.find(old, start)
    if index == -1:
        raise ValueError("%r not found in the test project" % old)
    return data[:index] + new + data[index + len(old):]


# The first node of a project's archive, which has the version of the class NodeSerialization (Boost writes it once)
_NODE_CLASS_VERSION = re.compile(r'(<item class_id="[0-9]+" tracking_level="0" version=")[0-9]+(">\s*<Plugin_label>)')
# The fields of the node archive that Natron 2.6 added (versions 16 and later)
_NODE_FIELDS_26 = re.compile(r"<(ConvertedPyPlug[A-Za-z]*|SubGraphEditable)>[^<]*</\1>"
                             r"|<(ConvertedPyPlug[A-Za-z]*|SubGraphEditable)/>")


def saved_by_natron25(text):
    """The project text `text`, saved by this Natron, as Natron 2.5 saved it: its header and its nodes.

    The header gets the Natron version 2.5 (Project::isLoadingProjectOlderThan26()), and the nodes the archive
    version of Natron 2.5, 15, without the fields of the later versions (NodeSerialization::isSavedByNatron26OrLater()
    is false), as NatronTest::markSavedByNatron25() does in the C++ tests.

    Args:
      text: the contents of a project saved as text (str).

    Returns:
      The new contents.

    Raises:
      ValueError: the project has no node, or not exactly one Natron version.
    """
    text, count = _NODE_CLASS_VERSION.subn(r"\g<1>15\g<2>", text, count=1)
    if count != 1:
        raise ValueError("no node in the test project")
    text = _NODE_FIELDS_26.sub("", text)
    text, count = re.subn(r"<VersionMinor>[0-9]+</VersionMinor>", "<VersionMinor>5</VersionMinor>", text)
    if count != 1:
        raise ValueError("%d Natron versions in the test project" % count)
    return text


def viewer_lines(path):
    """The stripped lines of the Python project path that name Viewer1, the Viewer of the GUI test projects.

    Its line in the cache keys of the nodes is left out: each session gives it (the Viewer has a cache ID only with a
    GUI)."""
    with open(path, encoding="utf-8") as f:
        return [line.strip() for line in f if "Viewer1" in line and not line.strip().startswith('("Viewer1", ')]
