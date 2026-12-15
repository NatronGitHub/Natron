#!/bin/bash
# [do not merge] diagnostic for #2985 (GUI Natron hangs at start-up on macos-26-intel): the
# NATRON_TEST_WRAPPER of diag_2985.sh, which runs Natron-Tests' openfx-gmic suite with it.
#
#   diag_2985_wrapper.sh NATRON ARGS...
#
# DIAG_MODE=direct runs NATRON directly; DIAG_MODE=lldb runs it under lldb in batch mode (a crash
# prints the backtraces of all threads). If NATRON still runs after DIAG_HANG_SECS seconds (default
# 240), the wrapper prints its threads (ps -M), samples it for 10 s (sample), prints the backtraces
# of all its threads (direct: lldb -p attaches; lldb: SIGINT stops it, and lldb prints them), kills
# it and exits with status 124. The sample report is also written to DIAG_OUT (default .).
set -u
mode=${DIAG_MODE:-direct}
hang=${DIAG_HANG_SECS:-240}
out=${DIAG_OUT:-.}
mkdir -p "$out"
say() { echo "=== diag-2985 $(date '+%T') $*"; }
# COMMAND with a time limit (SIGALRM after SECONDS): limit SECONDS COMMAND...
limit() { /usr/bin/perl -e '$t = shift; alarm $t; exec { $ARGV[0] } @ARGV or die "exec $ARGV[0]: $!\n"' "$@"; }

case $mode in
lldb)
    # SIGINT stops the program (lldb's default), so that the -k commands print the backtraces
    /usr/bin/lldb --batch --no-lldbinit \
        -o "settings set target.process.stop-on-exec false" \
        -o "settings set target.input-path /dev/null" \
        -o "process handle SIGPIPE -n true -p true -s false" \
        -o "process handle SIGTERM -n true -p true -s false" \
        -o "process launch -X false --" \
        -k "thread backtrace all" \
        -k "process kill" \
        -k "quit 139" \
        -- "$@" < /dev/null &
    top=$! ;;
direct)
    "$@" < /dev/null &
    top=$! ;;
*)
    echo "diag_2985_wrapper.sh: unknown DIAG_MODE $mode" >&2; exit 2 ;;
esac
# the program: lldb's grandchild (lldb > debugserver > program), or top itself
program() {
    local ds p
    if [ "$mode" = direct ]; then echo "$top"; return; fi
    for ds in $(pgrep -P "$top" 2> /dev/null); do
        for p in $(pgrep -P "$ds" 2> /dev/null); do echo "$p"; return; done
    done
}
killall_() {
    local p
    p=$(program)
    # shellcheck disable=SC2086
    kill -KILL $p "$top" 2> /dev/null
}
trap 'say "signalled: killing $1"; killall_; exit 143' TERM INT HUP
say "mode $mode, hang limit $hang s: $*"

start=$(date +%s)
while kill -0 "$top" 2> /dev/null && [ $(($(date +%s) - start)) -lt "$hang" ]; do
    sleep 1
done
if ! kill -0 "$top" 2> /dev/null; then
    wait "$top"
    rc=$?
    say "exited with status $rc after $(($(date +%s) - start)) s"
    exit $rc
fi

pid=$(program)
say "still running after $hang s: pid ${pid:-unknown}"
if [ -n "$pid" ]; then
    ps -o pid,ppid,stat,%cpu,rss,etime,command -p "$pid"
    ps -M -p "$pid"
    say "sample $pid 10"
    if ! limit 120 /usr/bin/sample "$pid" 10 -mayDie -file "$out/sample-$mode.txt"; then
        say "sample failed: retrying as root"
        limit 120 sudo -n /usr/bin/sample "$pid" 10 -mayDie -file "$out/sample-$mode.txt"
    fi
    [ ! -f "$out/sample-$mode.txt" ] || cat "$out/sample-$mode.txt"
    if [ "$mode" = direct ]; then
        say "lldb -p $pid: thread backtrace all"
        limit 180 /usr/bin/lldb --batch --no-lldbinit -p "$pid" \
            -o "thread backtrace all" -o "process detach" < /dev/null
    else
        say "SIGINT to $pid: lldb prints the backtraces"
        kill -INT "$pid"
        n=0
        while kill -0 "$top" 2> /dev/null && [ $n -lt 180 ]; do sleep 1; n=$((n + 1)); done
    fi
fi
killall_
wait "$top" 2> /dev/null
say "killed: exit 124"
exit 124
