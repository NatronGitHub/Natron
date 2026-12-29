#!/bin/bash
# shellcheck disable=SC2031 # (false positives: the variables that the subshells of the sourced
# run-with-backtrace.sh set are not this script's)
# Test of run-with-backtrace.sh: a deliberately hung program (built here with cc) gets its backtrace
# printed by the debugger (gdb on Linux, lldb on macOS) before it is stopped, also when a script
# runs it, and two hung programs get one each; a command that ends in time keeps its exit status;
# without a debugger, or with one that can't attach, the command is still stopped at the limit; on
# macOS, a program signed with the hardened runtime gets its backtrace only with get-task-allow
# (that case is skipped where SIP is disabled). About 40 s. Linux, macOS and Windows
# (MSYS2). Needs a C compiler (cc or gcc), a GNU or uutils timeout (TIMEOUT, else gtimeout or
# timeout) and gdb (Linux, Windows x86-64) or lldb (macOS, Windows Arm64): the test fails without
# them, as the package jobs would print no backtrace.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
script=$here/run-with-backtrace.sh
tmp=$(mktemp -d "${TMPDIR:-/tmp}/run-with-backtrace_test.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
failed=0

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"; printf '  expected:\n%s\n  actual:\n%s\n' "$2" "$3"
        [ ! -s "$tmp/log" ] || { echo "  output of the last run:"; sed 's/^/    /' "$tmp/log"; }
        # the processes left (Windows: also those without a Cygwin PID)
        echo "  processes now:"
        if [ "$windows" = 1 ]; then ps -W; else ps -A -o pid= -o ppid= -o stat= -o command=; fi 2>&1 | sed 's/^/    /' || true
        failed=1
    fi
}
# has NAME PATTERN: the log has a line that matches PATTERN (grep -E)
has() { check "$1" yes "$(grep -qE -- "$2" "$tmp/log" && echo yes || echo no)"; }
hasnt() { check "$1" no "$(grep -qE -- "$2" "$tmp/log" && echo yes || echo no)"; }

windows=0
[ ! -r /proc/self/winpid ] || windows=1
case $(uname -s)/$(uname -m) in
Darwin/*) debugger=lldb ;;
*) debugger=gdb ;;
esac
# Windows Arm64 (MSYS2 CLANGARM64, whose MSYS runtime is x86-64: uname says x86_64): lldb, as
# build_installer.yml installs (gdb has no Arm64 port)
case ${MSYSTEM_CARCH:-} in aarch64) debugger=lldb ;; esac
command -v "$debugger" > /dev/null || { echo "FAIL $debugger is not installed"; exit 1; }
# the timeout that run-with-backtrace.sh takes: GNU's or uutils' (Ubuntu 25.10 and later), not
# macOS's own /usr/bin/timeout, which exits as soon as its child is stopped
# shellcheck source-path=SCRIPTDIR source=run-with-backtrace.sh
. "$script"
mkdir "$tmp/fake"
# timeout_for GTIMEOUT_VERSION TIMEOUT_VERSION: the one rwb_timeout takes, given what each prints
# for --version (none: not installed)
timeout_for() {
    rm -f "$tmp/fake/gtimeout" "$tmp/fake/timeout"
    [ "$1" = none ] || { printf '#!/bin/sh\necho "%s"\n' "$1" > "$tmp/fake/gtimeout"; chmod +x "$tmp/fake/gtimeout"; }
    [ "$2" = none ] || { printf '#!/bin/sh\necho "%s"\n' "$2" > "$tmp/fake/timeout"; chmod +x "$tmp/fake/timeout"; }
    PATH=$tmp/fake rwb_timeout
}
check "the timeout taken: GNU's" timeout "$(timeout_for none 'timeout (GNU coreutils) 9.7')"
check "the timeout taken: uutils'" timeout "$(timeout_for none 'timeout (uutils coreutils) 0.10.0')"
check "the timeout taken: gtimeout first" gtimeout "$(timeout_for 'timeout (GNU coreutils) 9.7' 'timeout (uutils coreutils) 0.10.0')"
check "the timeout taken: not another one (macOS's)" "" "$(timeout_for none 'usage: timeout [-f] [-k time] [-s sig] duration command')"
t=${TIMEOUT:-$(rwb_timeout)}
[ -n "$t" ] || { echo "FAIL no GNU or uutils timeout (on macOS: gtimeout, MacPorts' coreutils; or set TIMEOUT)"; exit 1; }
echo "timeout: $("$t" --version 2> /dev/null | head -n 1 || true)"
t=$(command -v "$t")

# the hung program: its own function in the backtrace (pause or Sleep: no CPU)
cat > "$tmp/hang.c" <<'EOF'
#ifdef _WIN32
#include <windows.h>
void natron_test_hang_here(void) { for (;;) Sleep(INFINITE); }
#else
#include <unistd.h>
void natron_test_hang_here(void) { for (;;) pause(); }
#endif
int main(void) { natron_test_hang_here(); return 0; }
EOF
cc=$(command -v cc || command -v gcc || command -v clang) || { echo "FAIL no C compiler"; exit 1; }
"$cc" -g -O0 -o "$tmp/hang" "$tmp/hang.c"

# run LIMIT COMMAND...: run-with-backtrace.sh; its exit status in $status, its output in $tmp/log,
# its time in $elapsed
run() {
    local start=$SECONDS
    status=0
    TIMEOUT=$t "$script" "$@" > "$tmp/log" 2>&1 || status=$?
    elapsed=$((SECONDS - start))
}
# soon NAME: it took less than 30 s (the limits are 2 s)
soon() { check "$1" yes "$([ "$elapsed" -lt 30 ] && echo yes || echo "no ($elapsed s)")"; }
# count PATTERN: the number of processes whose command line (Windows: program path) matches PATTERN
count() {
    if [ "$windows" = 1 ]; then
        # shellcheck disable=SC2009 # MSYS2 has no pgrep
        ps -W | grep -c -- "$1" || true
    else
        pgrep -f -- "$1" | grep -c . || true
    fi
}
# gone NAME: no process of the hung program is left (Windows: its path ends in <tmp dir>\hang.exe)
gone() { check "$1: the hung program no longer runs" 0 "$(count "${tmp##*/}[/\\]hang")"; }

run 30 sh -c 'exit 3'
check "a command that ends in time: its status" 3 "$status"
hasnt "a command that ends in time: no backtrace" 'Still running'

run 2 "$tmp/hang"
check "a hung program: status 124" 124 "$status"
has "a hung program: says so" '^\*\*\* Still running after 2 s'
has "a hung program: its backtrace" 'natron_test_hang_here'
soon "a hung program: stopped soon after the limit"
gone "a hung program"

# the messages and backtraces on stderr: the caller may discard the command's output
status=0
TIMEOUT=$t "$script" 2 "$tmp/hang" > "$tmp/log" 2> /dev/null || status=$?
check "a hung program, its stdout only: status 124" 124 "$status"
check "a hung program, its stdout only: no message, no backtrace" "" "$(cat "$tmp/log")"
gone "a hung program, its stdout only"

# as runTests.sh runs NatronRenderer: the program's backtrace, not the shell's, and the script
# doesn't go on to its next test
run 2 bash -c "\"$tmp/hang\"; echo next test"
check "a hung program under a script: status 124" 124 "$status"
has "a hung program under a script: its backtrace" 'natron_test_hang_here'
hasnt "a hung program under a script: the script is stopped too" '^next test'
gone "a hung program under a script"

# two hung programs: the backtraces of both, the first one's end doesn't stop the second one (on
# macOS, a program killed under lldb made the kernel send SIGHUP to their process group)
"$cc" -g -O0 -o "$tmp/hang-first" "$tmp/hang.c"
run 2 bash -c "\"$tmp/hang-first\" & \"$tmp/hang\"; echo next test"
check "two hung programs: status 124" 124 "$status"
# (the processes whose part of the log, from its "*** process" line, has the hung function)
check "two hung programs: both backtraces" 2 "$(awk '/^\*\*\* process/ { p++ } /natron_test_hang_here/ && p && !seen[p]++ { n++ } END { print n + 0 }' "$tmp/log")"
hasnt "two hung programs: the script is stopped too" '^next test'
gone "two hung programs"
check "two hung programs: the first one no longer runs" 0 "$(count "${tmp##*/}[/\\]hang-first")"

# a program that macOS doesn't let lldb attach to (tail, a system program, unless SIP is disabled,
# as on GitHub's runners), started first: the debugger goes on to the hung program
: > "$tmp/empty"
run 2 bash -c "tail -f \"$tmp/empty\" & \"$tmp/hang\""
check "two programs, the first one protected on macOS: status 124" 124 "$status"
has "two programs, the first one protected on macOS: the backtrace of the second one" 'natron_test_hang_here'
gone "two programs, the first one protected on macOS"
[ "$windows" = 1 ] || check "two programs, the first one protected on macOS: tail is stopped too" 0 "$(count "tail -f $tmp/empty")"

# a script run through its shebang (its name is the script's on Linux): a tool, not a program
printf '#!/bin/bash\n"%s"\necho next test\n' "$tmp/hang" > "$tmp/hang-test.sh"
chmod +x "$tmp/hang-test.sh"
run 2 "$tmp/hang-test.sh"
check "a hung program under a *.sh script: status 124" 124 "$status"
has "a hung program under a *.sh script: its backtrace" 'natron_test_hang_here'
check "a hung program under a *.sh script: one process debugged" 1 "$(grep -c '^\*\*\* process' "$tmp/log" || true)"
hasnt "a hung program under a *.sh script: the script is stopped too" '^next test'
gone "a hung program under a *.sh script"

# as runTests.sh runs each render, under a timeout of its own (in another process group)
run 2 bash -c "\"$t\" -s KILL 3600 \"$tmp/hang\"; echo next test"
check "a hung program under the script's own timeout: status 124" 124 "$status"
has "a hung program under the script's own timeout: its backtrace" 'natron_test_hang_here'
hasnt "a hung program under the script's own timeout: the script is stopped too" '^next test'
soon "a hung program under the script's own timeout: stopped soon after the limit"
gone "a hung program under the script's own timeout"

# Ubuntu 25.10 and later also have GNU's timeout as gnutimeout: a tool, not the hung program (gdb,
# which kills each program it has printed, would kill it first, and then could no longer attach to
# its child, no longer a descendant of gdb's: Yama)
if command -v gnutimeout > /dev/null; then
    run 2 bash -c "gnutimeout -s KILL 3600 \"$tmp/hang\"; echo next test"
    check "a hung program under gnutimeout: status 124" 124 "$status"
    has "a hung program under gnutimeout: its backtrace" 'natron_test_hang_here'
    check "a hung program under gnutimeout: one process debugged" 1 "$(grep -c '^\*\*\* process' "$tmp/log" || true)"
    hasnt "a hung program under gnutimeout: the script is stopped too" '^next test'
    soon "a hung program under gnutimeout: stopped soon after the limit"
    gone "a hung program under gnutimeout"
else
    echo "SKIP a hung program under gnutimeout (not installed: Ubuntu 25.10 and later have it)"
fi

RUN_WITH_BACKTRACE_DEBUGGERS=none run 2 bash -c "\"$t\" -s KILL 3600 \"$tmp/hang\"; echo next test"
check "no debugger, under the script's own timeout: status 124" 124 "$status"
hasnt "no debugger, under the script's own timeout: the script is stopped too" '^next test'
soon "no debugger, under the script's own timeout: stopped at the limit"
gone "no debugger, under the script's own timeout"

RUN_WITH_BACKTRACE_DEBUGGERS=none run 2 "$tmp/hang"
check "no debugger: status 124" 124 "$status"
has "no debugger: says so" 'No backtraces: no debugger'
soon "no debugger: stopped at the limit"
gone "no debugger"

# a debugger that fails at once (as one that can't attach)
mkdir "$tmp/bin"
printf '#!/bin/sh\necho "cannot attach" >&2\nexit 1\n' > "$tmp/bin/$debugger"
chmod +x "$tmp/bin/$debugger"
PATH="$tmp/bin:$PATH" run 2 "$tmp/hang"
check "a debugger that can't attach: status 124" 124 "$status"
soon "a debugger that can't attach: stopped at the limit"
gone "a debugger that can't attach"

# macOS: lldb can't attach to a program signed with the hardened runtime, unless it has the
# get-task-allow entitlement (as build-OSX-installer.sh re-signs Tests for its run), or SIP is
# disabled (GitHub's macOS runners): then it attaches to any program
if [ "$(uname -s)" = Darwin ]; then
    cp "$tmp/hang" "$tmp/hang-hardened"
    codesign -f -s - --options runtime "$tmp/hang-hardened" 2> /dev/null
    run 2 "$tmp/hang-hardened"
    check "hardened runtime: status 124" 124 "$status"
    # (also a custom SIP configuration without its debugging restrictions)
    # (no pipe: grep -q may end first, and csrutil's SIGPIPE fail the test under pipefail)
    if grep -qE 'status: disabled|Debugging Restrictions: disabled' <<< "$(csrutil status 2> /dev/null || true)"; then
        echo "SKIP hardened runtime: no backtrace (SIP is disabled: lldb may attach to any program)"
    else
        hasnt "hardened runtime: no backtrace" 'natron_test_hang_here'
    fi
    soon "hardened runtime: stopped soon after the limit"
    check "hardened runtime: the hung program no longer runs" 0 "$(count "$tmp/hang-hardened")"
    cat > "$tmp/get-task-allow.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>com.apple.security.get-task-allow</key><true/></dict></plist>
EOF
    codesign -f -s - --options runtime --entitlements "$tmp/get-task-allow.plist" "$tmp/hang-hardened" 2> /dev/null
    run 2 "$tmp/hang-hardened"
    check "hardened runtime with get-task-allow: status 124" 124 "$status"
    has "hardened runtime with get-task-allow: its backtrace" 'natron_test_hang_here'
    check "hardened runtime with get-task-allow: the hung program no longer runs" 0 "$(count "$tmp/hang-hardened")"
fi

# Windows: a native program (cmd.exe, which has a Cygwin PID) runs the hung one (which has none,
# so the debugger doesn't see it): taskkill /T stops it with cmd, the SIGTERM of cmd alone wouldn't
if [ "$windows" = 1 ]; then
    run 2 env MSYS2_ARG_CONV_EXCL='*' cmd /c "$(cygpath -w "$tmp/hang.exe")"
    check "a hung program under a native one: status 124" 124 "$status"
    soon "a hung program under a native one: stopped soon after the limit"
    gone "a hung program under a native one"
    # a survivor would keep $tmp from being deleted
    ps -W | awk -v n="${tmp##*/}" 'index($0, n "\\hang") || index($0, n "/hang") { print $4 }' | while read -r w; do
        MSYS2_ARG_CONV_EXCL='*' taskkill /F /PID "$w" > /dev/null 2>&1 || true
    done
fi

if [ $failed != 0 ]; then echo "Some run-with-backtrace.sh tests FAILED."; exit 1; fi
echo "All run-with-backtrace.sh tests passed."
