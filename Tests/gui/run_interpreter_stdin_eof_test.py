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

"""Headless test of the end of the interpreter mode on a stdin that is not a console.

Usage: run_interpreter_stdin_eof_test.py /path/to/NatronRenderer

NatronRenderer -t script.py runs the script, then the Python prompt on stdin. With stdin
redirected from the null device, the prompt must exit at once with status 0. On Windows the
null device passes isatty(), so Python 3.13 and later started its console prompt (pyrepl) on
it: every read failed, the error was printed and the read retried forever, so the process
never exited and its output grew without bound.

With a pipe on stdin, the prompt must run the commands of the pipe, then exit with status 0.

A script that raises an exception, or that doesn't exist, makes the exit status 1: the error is printed and
the prompt still starts. A raising --onload script does the same, and a missing one exits with status 1 at once.
Before, the status was 0, so a test script that raised before natron.quit() passed. natron.quit(0) at the prompt
still exits with status 0.

The arguments that follow the script were refused (status 1). They are now accepted, and the script reads them in
sys.argv, which stays the command line of NatronRenderer, as in 2.5.0, after the script's path. Natron's own
options there (--onload) stay Natron's; after a "--", all the arguments are the script's.

Exit status: 0 on success, 1 on failure.
"""

import ast
import os
import subprocess
import sys
import tempfile
import time

import natronrunner

TIMEOUT = 120  # seconds, for a run that takes a few seconds
MAX_OUTPUT = 1 << 20  # bytes: the failure printed megabytes of tracebacks per second

SCRIPT = """
import os, sys
if sys.platform == "win32":
    # pyrepl needs _ctypes, whose libffi is next to Natron in an installed build, but only in PATH
    # in a build tree, where Python does not look for the dependencies of its extension modules
    for d in os.environ.get("PATH", "").split(os.pathsep):
        if os.path.isdir(d):
            os.add_dll_directory(d)
sys.stdout.write("SCRIPT_DONE\\n"); sys.stdout.flush()
"""

# (SCRIPT first: the prompt that follows needs it on Windows)
ARGV_SCRIPT = SCRIPT + """
sys.stdout.write("ARGV=%r\\n" % (sys.argv,)); sys.stdout.flush()
"""

ONLOAD_SCRIPT = """
import sys
sys.stdout.write("ONLOAD_" + "DONE\\n"); sys.stdout.flush()
"""

RAISING_SCRIPT = """
import sys
sys.stdout.write("SCRIPT_" + "STARTED\\n"); sys.stdout.flush()
raise ValueError("natron test error")
"""


def run(renderer, script, out_path, stdin, stdin_data=None, extra_args=()):
    """Runs NatronRenderer -t script [extra_args] with the given stdin, returns (status, output).

    The output goes to a file, not a pipe, and the process is killed when the file grows past
    MAX_OUTPUT or after TIMEOUT: status is then None.
    """
    with open(out_path, "wb") as out:
        # FP traps on, as before (the other drivers disable them, as Natron --test does)
        env = natronrunner.natron_env(os.path.dirname(out_path),
                                      NATRON_NO_FP_TRAPS=os.environ.get("NATRON_NO_FP_TRAPS"))
        command = [renderer, "--no-settings", "-t", script] + list(extra_args)
        p = subprocess.Popen(natronrunner.with_cache_dir(command, env), env=env,
                             stdin=stdin, stdout=out, stderr=subprocess.STDOUT)
        if stdin_data is not None:
            p.stdin.write(stdin_data)
            p.stdin.close()
        start = time.monotonic()
        killed = None
        while p.poll() is None:
            time.sleep(0.2)
            if os.path.getsize(out_path) > MAX_OUTPUT:
                killed = "its output grew past %d bytes" % MAX_OUTPUT
            elif time.monotonic() - start > TIMEOUT:
                killed = "it was still running after %d s" % TIMEOUT
            if killed:
                p.kill()
                p.wait()
                break
    with open(out_path, "rb") as f:
        output = f.read(MAX_OUTPUT).decode("utf-8", "replace")
    if killed:
        sys.stdout.write("FAIL: NatronRenderer -t did not exit: %s\n" % killed)
        sys.stdout.write(output[:4000] + "\n")
        return None, output
    return p.returncode, output


def main():
    if len(sys.argv) != 2:
        sys.stderr.write(__doc__)
        return 2
    renderer = sys.argv[1]
    failed = False
    with tempfile.TemporaryDirectory() as tmp:
        script = os.path.join(tmp, "script.py")
        with open(script, "w") as f:
            f.write(SCRIPT)

        # 1. stdin is the null device: the prompt exits at once
        with open(os.devnull, "rb") as devnull:
            status, output = run(renderer, script, os.path.join(tmp, "null.log"), devnull)
        if status != 0 or "SCRIPT_DONE" not in output or "Traceback" in output:
            sys.stdout.write("FAIL: null stdin: status %s\n%s\n" % (status, output[-4000:]))
            failed = True

        # 2. stdin is a pipe: the prompt runs its commands, then exits
        status, output = run(renderer, script, os.path.join(tmp, "pipe.log"), subprocess.PIPE,
                             b'import sys\nsys.stdout.write("PIPED_" + "COMMAND\\n")\n')
        if status != 0 or "SCRIPT_DONE" not in output or "PIPED_COMMAND" not in output or "Traceback" in output:
            sys.stdout.write("FAIL: piped stdin: status %s\n%s\n" % (status, output[-4000:]))
            failed = True

        # 3. the script raises: status 1, after the prompt; natron.quit(0) at the prompt gives 0
        raising = os.path.join(tmp, "raising.py")
        with open(raising, "w") as f:
            f.write(RAISING_SCRIPT)
        with open(os.devnull, "rb") as devnull:
            status, output = run(renderer, raising, os.path.join(tmp, "raising.log"), devnull)
        if status != 1 or "SCRIPT_STARTED" not in output or "natron test error" not in output:
            sys.stdout.write("FAIL: raising script: status %s (expected 1)\n%s\n" % (status, output[-4000:]))
            failed = True
        status, output = run(renderer, raising, os.path.join(tmp, "raising-quit.log"), subprocess.PIPE,
                             b'import sys\nfrom NatronEngine import natron\nsys.stdout.write("PIPED_" + "COMMAND\\n")\n'
                             b'natron.quit(0)\n')
        if status != 0 or "PIPED_COMMAND" not in output:
            sys.stdout.write("FAIL: raising script, then natron.quit(0) at the prompt: status %s (expected 0)\n%s\n"
                             % (status, output[-4000:]))
            failed = True

        # 4. the script doesn't exist: status 1, with an error
        missing = os.path.join(tmp, "missing.py")
        with open(os.devnull, "rb") as devnull:
            status, output = run(renderer, missing, os.path.join(tmp, "missing.log"), devnull)
        if status != 1 or "No such file" not in output:
            sys.stdout.write("FAIL: missing script: status %s (expected 1)\n%s\n" % (status, output[-4000:]))
            failed = True

        # 5. the --onload script raises, or doesn't exist: status 1
        with open(os.devnull, "rb") as devnull:
            status, output = run(renderer, script, os.path.join(tmp, "onload-raising.log"), devnull,
                                 extra_args=("--onload", raising))
        if status != 1 or "SCRIPT_DONE" not in output or "natron test error" not in output:
            sys.stdout.write("FAIL: raising --onload script: status %s (expected 1)\n%s\n" % (status, output[-4000:]))
            failed = True
        with open(os.devnull, "rb") as devnull:
            status, output = run(renderer, script, os.path.join(tmp, "onload-missing.log"), devnull,
                                 extra_args=("--onload", missing))
        if status != 1:
            sys.stdout.write("FAIL: missing --onload script: status %s (expected 1)\n%s\n" % (status, output[-4000:]))
            failed = True

        # 6. arguments after the script: they were refused; sys.argv is still the command line of Natron, as in 2.5.0,
        # with the script's arguments after its path; --onload there is Natron's; after "--", all are the script's
        # (2026-out contains -o, which was taken as the -o option)
        argv_script = os.path.join(tmp, "argv.py")
        with open(argv_script, "w") as f:
            f.write(ARGV_SCRIPT)
        onload = os.path.join(tmp, "onload.py")
        with open(onload, "w") as f:
            f.write(ONLOAD_SCRIPT)
        extra = ("out", "2026-out", "--onload", onload, "--", "-c", "a b", "--")
        with open(os.devnull, "rb") as devnull:
            status, output = run(renderer, argv_script, os.path.join(tmp, "argv.log"), devnull,
                                 extra_args=extra)
        argv = None
        for line in output.splitlines():
            if line.startswith("ARGV="):
                argv = ast.literal_eval(line[len("ARGV="):])
        expected = [argv_script] + list(extra)
        ok = (argv is not None and argv_script in argv
              and argv[argv.index(argv_script):] == expected
              and os.path.basename(argv[0]).lower().startswith("natron"))
        if status != 0 or not ok or "ONLOAD_DONE" not in output:
            sys.stdout.write("FAIL: script arguments: status %s (expected 0), sys.argv %r, expected Natron's command"
                             " line, ending with %r\n%s\n" % (status, argv, expected, output[-4000:]))
            failed = True

    if not failed:
        sys.stdout.write("interpreter stdin EOF test passed\n")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
