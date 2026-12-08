#!/bin/bash
# Run a Natron binary (Natron, NatronRenderer, Tests, natron-python...) under lldb in batch mode.
# On a crash, lldb catches it before macOS ReportCrash does, so no "quit unexpectedly" dialog is
# shown. It prints the backtrace of all threads, kills the process and exits with status 139.
# Otherwise the exit status is the program's own.
# target.inherit-tcc: the program inherits the terminal's privacy (TCC) permissions instead of
# becoming "responsible" itself, so macOS does not ask "Natron would like to access files in your
# Documents folder" for every new build.
# SIGTERM/SIGINT are passed to the program (tests that signal Natron), not treated as a stop.
# stop-on-exec false: launchers that exec another binary (MacPorts python3.11) are not crashes.
# stdin of the program is /dev/null, so `NatronRenderer -t script.py` doesn't wait for interactive input, or the
# file given by NATRON_LLDB_STDIN (e.g. the commands for the -t prompt).
# NATRON_LLDB_ENV="NAME=value ..." sets environment variables of the program through lldb
# (target.env-vars): SIP-protected /usr/bin/lldb strips DYLD_* variables (e.g. DYLD_INSERT_LIBRARIES
# for the sanitizer runtimes) from its own environment. Values can't contain spaces.
# NATRON_LLDB_PASSTHROUGH=1: the program keeps the caller's stdin, stdout and stderr, byte for byte,
# and this script's own output (lldb's messages, a backtrace) goes to stderr. For tests that pipe
# to a child or compare its output. NATRON_LLDB_STDIN is ignored then.
# Arguments are passed to the program as they are (process launch -X false): lldb does no shell
# expansion of braces, $, || or spaces.
# Usage: natron-lldb.sh [-o backtrace.txt] /path/to/NatronRenderer args...
set -u
out=""
if [ "${1:-}" = "-o" ]; then out="$2"; shift 2; fi
prog="$1"; shift
# Sanitizer builds: report and exit instead of abort() (abort would also trigger ReportCrash).
export ASAN_OPTIONS="${ASAN_OPTIONS:-abort_on_error=0:detect_leaks=0}"
export UBSAN_OPTIONS="${UBSAN_OPTIONS:-abort_on_error=0:print_stacktrace=1}"
export TSAN_OPTIONS="${TSAN_OPTIONS:-abort_on_error=0}"
log=$(mktemp -t natron-lldb)
envopt=()
if [ -n "${NATRON_LLDB_ENV:-}" ]; then
  envopt=(-o "settings set target.env-vars $NATRON_LLDB_ENV")
fi
passthrough="${NATRON_LLDB_PASSTHROUGH:-}"
if [ -n "$passthrough" ]; then
  # keep the caller's stdout and stderr on fds 3 and 4 for the program; lldb itself writes to the log
  exec 3>&1 4>&2
  ioopt=(-o "settings set target.input-path /dev/stdin"
         -o "settings set target.output-path /dev/fd/3"
         -o "settings set target.error-path /dev/fd/4")
  lldbin=/dev/stdin
else
  ioopt=(-o "settings set target.input-path ${NATRON_LLDB_STDIN:-/dev/null}")
  lldbin=/dev/null
fi
# this script's own messages: stdout as before, or stderr in pass-through mode
showlog() { if [ -n "$passthrough" ]; then cat "$log" >&2; else cat "$log"; fi; }

# lldb's inferior runs in its own process group, under debugserver: killing lldb, or its process
# group, leaves it running. On TERM/INT/HUP (e.g. a test timeout), kill the whole tree.
descendants() {
  local c
  for c in $(pgrep -P "$1"); do
    descendants "$c"
    echo "$c"
  done
}
child=""
# The inferior (the program itself) is a child of debugserver, which is a child of lldb. If lldb
# goes first (e.g. `timeout` signals the whole process group), debugserver exits and the inferior
# is reparented to launchd (ppid 1): a tree walk from lldb no longer finds it, and a hung program
# would survive. So record its pid as soon as debugserver has launched it, and kill it on every
# exit path.
inferior=""
progname=$(basename "$prog")
progreal=$(basename "$(realpath "$prog" 2>/dev/null || echo "$prog")")
# (a launcher Python, MacPorts python3.11, execs the framework interpreter: its name is then Python)
case "$progname" in python*) progexec=Python ;; *) progexec=$progname ;; esac
find_inferior() {
  local ds p
  for ds in $(pgrep -P "$child" 2>/dev/null); do
    for p in $(pgrep -P "$ds" 2>/dev/null); do
      echo "$p"
      return
    done
  done
}
# Kill the recorded inferior, if it is still running and is still our program (not a reused pid).
kill_inferior() {
  local p c
  for p in $inferior $(sed -n 's/^Process \([0-9]*\) launched.*/\1/p' "$log" 2>/dev/null); do
    c=$(ps -o comm= -p "$p" 2>/dev/null) || continue
    c=$(basename "$c")
    if [ "$c" = "$progname" ] || [ "$c" = "$progreal" ] || [ "$c" = "$progexec" ]; then
      # its own children first (e.g. a crash handler or a helper process)
      # shellcheck disable=SC2046
      kill -KILL $(descendants "$p") "$p" 2>/dev/null
    fi
  done
}
cleanup() {
  trap - TERM INT HUP
  if [ -n "$child" ]; then
    [ -z "$inferior" ] && inferior=$(find_inferior)
    pids="$(descendants "$child")"
    kill_inferior
    # shellcheck disable=SC2086
    kill -KILL $pids 2>/dev/null
    kill -KILL "$child" 2>/dev/null
    wait "$child" 2>/dev/null
    kill_inferior
  fi
  showlog 2>/dev/null
  rm -f "$log"
  echo "natron-lldb.sh: interrupted, killed $prog${inferior:+ (pid $inferior)}" >&2
  exit 143
}
trap cleanup TERM INT HUP

/usr/bin/lldb --batch --no-lldbinit \
  -o "settings set target.inherit-tcc true" \
  -o "settings set target.process.stop-on-exec false" \
  "${ioopt[@]}" \
  ${envopt[@]+"${envopt[@]}"} \
  -o "process handle SIGPIPE -n true -p true -s false" \
  -o "process handle SIGTERM SIGINT -n true -p true -s false" \
  -o "process launch -X false --" \
  -k "thread backtrace all" \
  -k "process kill" \
  -k "quit 139" \
  -- "$prog" "$@" > "$log" 2>&1 < "$lldbin" &
child=$!
# Record the inferior's pid once debugserver has launched it (stops if lldb exits first, e.g. when
# lldb can't attach). A TERM during this loop runs cleanup after the current short command.
while [ -z "$inferior" ] && kill -0 "$child" 2>/dev/null; do
  inferior=$(find_inferior)
  [ -n "$inferior" ] || sleep 0.1
done
# Guard against a SIGKILL of this script or of its process group (e.g. a tool timeout): no trap runs,
# debugserver dies, and the program keeps running with lldb's breakpoints still planted (dyld's
# lldb_image_notifier), so its next dlopen/dlclose (e.g. unloading the OFX plug-ins at exit) raises
# SIGTRAP and macOS shows a crash report. A watcher in its own process group survives the group
# kill and SIGKILLs the program as soon as lldb is gone.
if [ -n "$inferior" ]; then
  /usr/bin/perl -e 'setpgrp(0, 0); my ($lldb, $p, @names) = @ARGV;
    select(undef, undef, undef, 0.2) while kill(0, $lldb);
    my $c = `ps -o comm= -p $p`; chomp $c; $c =~ s{.*/}{};
    kill("KILL", $p) if grep { $_ eq $c } @names;' \
    "$child" "$inferior" "$progname" "$progreal" "$progexec" < /dev/null > /dev/null 2>&1 &
fi
wait "$child"
# lldb is gone: normally the inferior exited or was killed by lldb; make sure it is not left behind.
kill_inferior
if grep -q "attach failed (Not allowed to attach" "$log"; then
  # Hardened-runtime binaries without get-task-allow (e.g. a release Natron.app) can't be
  # debugged. Run them directly instead, with the same stdin. There is no backtrace on a crash,
  # and a GUI app may show the macOS crash dialog, so prefer a local (debuggable) build.
  rm -f "$log"
  echo "natron-lldb.sh: lldb may not attach to $prog (hardened runtime); running it directly" >&2
  # shellcheck disable=SC2086
  [ -n "${NATRON_LLDB_ENV:-}" ] && export ${NATRON_LLDB_ENV}
  if [ -n "$passthrough" ]; then "$prog" "$@" & else "$prog" "$@" < "${NATRON_LLDB_STDIN:-/dev/null}" & fi
  child=$!
  wait "$child"
  exit $?
fi
# lldb --batch doesn't propagate the inferior's status: derive it from the log.
if grep -q "stop reason = " "$log"; then
  rc=139
  [ -n "$out" ] && cp "$log" "$out"
else
  rc=$(sed -n 's/^Process [0-9]* exited with status = \([0-9]*\).*/\1/p' "$log" | tail -1)
  rc=${rc:-1}
fi
# pass-through mode: the program's stderr stays unchanged unless lldb stopped it or gave no status
if [ -z "$passthrough" ] || [ "$rc" = 139 ] || ! grep -q "^Process [0-9]* exited with status = " "$log"; then
  showlog
fi
rm -f "$log"
exit $rc
