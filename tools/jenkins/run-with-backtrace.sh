#!/bin/bash
# run-with-backtrace.sh LIMIT COMMAND [ARGS...]: runs COMMAND with a time limit of LIMIT seconds. If
# it still runs at the limit, the backtraces of all the threads of the programs it runs are printed
# first, so that a hang can be diagnosed from the log (#2137, #2179), then the whole command is
# stopped. Linux, macOS and Windows (MSYS2 or Git Bash).
#
# The programs: every process under COMMAND except the shells, scripts (*.sh) and process tools
# (bash, sh, timeout, perl, the language of tools/tart's gtimeout, env, sleep...), that is the hung
# program itself (Tests), or the program that a test script (runTests.sh) was running. The shells
# and tools are stopped (SIGSTOP) meanwhile, so that a script doesn't go on to its next test. The
# debugger: vgdb ("v.info scheduler", the stacks of the program's threads, not valgrind's) if
# COMMAND runs valgrind; else gdb ("thread apply all bt") on Linux and Windows (MSYS2's gdb, or
# lldb, attach to the Windows process) and lldb ("thread backtrace all") on macOS, each with the
# other as a fallback. gdb on Linux kills the programs; lldb, and gdb on Windows, detach, and the
# programs are killed once all the backtraces are printed (SIGKILL; on Windows taskkill /T, which also
# kills the Windows processes each program started, which Cygwin doesn't list): on macOS, a program
# that exits while lldb is attached to it makes the kernel send SIGHUP to its process group, whose
# stopped shells and timeout then take the next programs down before their backtraces. Then COMMAND
# and every process under it get SIGTERM, and COMMAND SIGKILL 60 s later. Without a debugger, or if it
# can't attach, the same happens without backtraces. The messages and backtraces go to stderr. On
# Linux, gdb and vgdb must be an ancestor of the program (Yama) and replace the watcher, without a
# time limit of their own: if one hangs, timeout still stops COMMAND 180 s after the limit (SIGTERM,
# then SIGKILL 60 s later). Elsewhere (lldb, gdb on Windows) each debugger run is killed after 120 s.
#
# macOS: lldb can't attach to a program signed with the hardened runtime (codesign --options
# runtime) without the com.apple.security.get-task-allow entitlement, nor to a SIP-protected one:
# such a program is stopped without backtraces ("attach failed"). The packaged NatronRenderer of
# the DMG is one (build-OSX-installer.sh re-signs Tests for its own run). Where SIP is disabled (as on
# GitHub's macOS runners), lldb attaches to any program.
#
# Exit status: COMMAND's, or 124 if it reached the limit (2 without a suitable timeout). TIMEOUT: the
# timeout program (default: gtimeout, else timeout, whichever is GNU's or uutils').
# RUN_WITH_BACKTRACE_DEBUGGERS (for the tests): the debuggers to try, in order (default: gdb lldb;
# on macOS lldb gdb). Also sourced by tools/jenkins/common.sh, as the
# run_with_backtrace function. Tested by run-with-backtrace_test.sh.

# rwb_procs: "PID PPID NAME" of every process (NAME: the program's file name, without .exe)
rwb_procs() {
    local d p pp n s
    if [ -r /proc/self/winpid ]; then
        # Cygwin and MSYS2 (Git Bash): their ps has no -o. exename ends without a newline (read
        # fails at its end, with n set). A native program that a Cygwin process runs keeps the
        # Cygwin PID: its exename and winpid are the program's
        for d in /proc/[0-9]*; do
            p=${d#/proc/} n=''
            { read -r pp < "$d/ppid" && { read -r n < "$d/exename" || [ -n "$n" ]; }; } 2> /dev/null || continue
            n=${n##*/}
            echo "$p $pp ${n%.exe}"
        done
    elif [ -r /proc/self/stat ]; then
        # Linux, also without procps: "PID (NAME) STATE PPID ...", NAME may contain spaces and ")"
        for d in /proc/[0-9]*; do
            s=$(cat "$d/stat" 2> /dev/null) || continue
            n=${s#*(} n=${n%)*} pp=${s##*) } pp=${pp#* } pp=${pp%% *}
            echo "${d#/proc/} $pp $n"
        done
    else
        # macOS: comm is the path of the program
        ps -A -o pid= -o ppid= -o comm= | while read -r p pp n; do echo "$p $pp ${n##*/}"; done
    fi
}

# rwb_under PID programs|tools: the processes under PID that are programs, or the shells, the
# scripts (*.sh) and process tools (bash, sh, timeout, env, sleep...), parents first
rwb_under() {
    rwb_procs | awk -v root="$1" -v kind="$2" '
        { parent[$1] = $2; name[$1] = $3; order[NR] = $1 }
        END {
            k = split("bash sh dash zsh timeout gtimeout gnutimeout perl env sleep su xvfb-run Xvfb tee cat", s, " ")
            for (i = 1; i <= k; i++) tool[s[i]] = 1
            for (i = 1; i <= NR; i++) {
                p = order[i]
                # under root (not root itself): follow the parents (at most 64 levels)
                n = 0
                for (q = parent[p]; q != "" && q != root && n < 64; q = parent[q]) n++
                # a script run through its shebang has its file name as name (Linux)
                istool = (name[p] in tool) || name[p] ~ /\.sh$/
                if (q == root && istool == (kind == "tools")) print p
            }
        }'
}

# rwb_child PID: the child of PID (that timeout runs)
rwb_child() {
    rwb_procs | awk -v root="$1" '$2 == root { print $1; exit }'
}

# rwb_alive PID: PID runs (not a zombie: an orphan that nobody reaps, e.g. in a container whose
# first process is su, stays one)
rwb_alive() {
    local s
    kill -0 "$1" 2> /dev/null || return 1
    if [ -r "/proc/$1/stat" ]; then
        s=$(cat "/proc/$1/stat" 2> /dev/null) || return 1
        s=${s##*) }
    else
        s=$(ps -o stat= -p "$1" 2> /dev/null) || return 1
    fi
    case $s in Z*) return 1 ;; esac
}

# rwb_timeout: the timeout of this machine that keeps waiting while its child is stopped: GNU's or
# uutils' (the default timeout of Ubuntu 25.10 and later), gtimeout first (macOS's own
# /usr/bin/timeout exits, and takes the command down with it, as soon as its child is stopped), else
# nothing
rwb_timeout() {
    local t
    for t in gtimeout timeout; do
        case $("$t" --version 2> /dev/null || true) in
        *GNU* | *"uutils coreutils"*)
            echo "$t"
            return ;;
        esac
    done
}

# rwb_stop_tools TPID HUNG: stop (SIGSTOP) the shells and tools under TPID, until no new one
# appears (one forked meanwhile, by $(...) or a pipeline, would go on), and list them in HUNG
rwb_stop_tools() {
    local tools all='' new p _
    for _ in 1 2 3; do
        tools=$(rwb_under "$1" tools)
        new=''
        for p in $tools; do
            case " $all " in *" $p "*) ;; *) new="$new $p" ;; esac
        done
        [ -n "$new" ] || break
        # shellcheck disable=SC2086
        kill -STOP $new 2> /dev/null || true
        all="$all$new"
    done
    for p in $all; do echo "$p"; done >> "$2"
}

run_with_backtrace() {
    local limit="$1"
    shift
    local valgrind=0 arg hung tpid waited p alive polls status=0 tool=${TIMEOUT:-}
    [ -n "$tool" ] || tool=$(rwb_timeout)
    [ -n "$tool" ] || { echo "run-with-backtrace.sh: no GNU or uutils timeout (on macOS: gtimeout, MacPorts' coreutils); set TIMEOUT" >&2; return 2; }
    for arg in "$@"; do
        [ "${arg##*/}" != valgrind ] || valgrind=1
    done
    hung=$(mktemp "${TMPDIR:-/tmp}/run_with_backtrace.XXXXXX")
    (
        # no xtrace of the polling loop (when the caller runs under set -x)
        { set +x; } 2> /dev/null
        "$tool" -s TERM -k 60 $((limit + 180)) "$@" &
        tpid=$!
        SECONDS=0 polls=0
        while [ "$SECONDS" -lt "$limit" ] && kill -0 "$tpid" 2> /dev/null; do
            # every 0.1 s for the first 5 s (most renders of Natron-Tests take less), then every second
            if [ "$polls" -lt 50 ]; then sleep 0.1; polls=$((polls + 1)); else sleep 1; fi
        done
        if ! kill -0 "$tpid" 2> /dev/null; then
            wait "$tpid"
            exit
        fi
        # from here, everything on stderr: a caller may discard the command's output
        exec >&2
        echo "$tpid" > "$hung"
        echo "*** Still running after $limit s, backtraces of all threads: $*"
        # gdb and vgdb may only attach to a descendant on Linux (Yama ptrace_scope 1, and no
        # CAP_SYS_PTRACE in a container): they replace this subshell (exec), an ancestor of the
        # command, and can't run under a time limit
        if [ "$valgrind" = 1 ]; then
            pid=$(rwb_child "$tpid")
            if [ -z "$pid" ]; then
                echo "*** No backtraces: no process under timeout"
            elif command -v vgdb > /dev/null 2>&1; then
                exec vgdb --pid="$pid" v.info scheduler -c v.kill
            else
                echo "*** No backtraces: vgdb (valgrind's gdbserver client) is not installed"
            fi
            exit
        fi
        # the shells stop where they are (SIGSTOP), so that a test script doesn't go on to its next
        # test once its program is killed; they get SIGTERM and SIGCONT once it is (below)
        rwb_stop_tools "$tpid" "$hung"
        pids=$(rwb_under "$tpid" programs)
        echo "$pids" >> "$hung"
        [ -n "$pids" ] || { echo "*** No backtraces: no program runs under the command"; exit; }
        # on Windows, the debuggers (MSYS2's gdb and lldb) are Windows programs: the Windows pids
        dpids='' windows=0
        for pid in $pids; do
            [ ! -r "/proc/$pid/winpid" ] || { read -r pid < "/proc/$pid/winpid"; windows=1; }
            dpids="$dpids $pid"
        done
        # Windows: the debugger detaches, and taskkill /T kills each program with its tree (below).
        # lldb always detaches (macOS: see the top of this file); the programs are killed after it
        gend='kill'
        [ "$windows" = 0 ] || gend='detach'
        # lldb first on macOS (its gdb, if any, can't attach without being codesigned)
        debuggers=${RUN_WITH_BACKTRACE_DEBUGGERS:-gdb lldb}
        [ "$(uname -s)" != Darwin ] || debuggers=${RUN_WITH_BACKTRACE_DEBUGGERS:-lldb gdb}
        for debugger in $debuggers; do
            command -v "$debugger" > /dev/null 2>&1 || continue
            case $debugger in
            gdb)
                gdb=(gdb -q -batch -ex "set pagination off" -ex "set confirm off")
                # Linux: one gdb for all, which goes on after a process it can't attach to, exec'd
                # (Yama). Windows has no Yama: one gdb per process under a time limit, as lldb, since
                # gdb keeps the first process's program for the next attach when the programs have no
                # build ID (PE files), and the next backtrace then has no symbols
                if [ "$windows" = 0 ]; then
                    cmds=("${gdb[@]}")
                    for pid in $dpids; do
                        cmds+=(-ex "echo *** process $pid\n" -ex "attach $pid" -ex "info threads" -ex "thread apply all bt" -ex "$gend")
                    done
                    exec "${cmds[@]}" < /dev/null
                fi
                for pid in $dpids; do
                    echo "*** process $pid"
                    "$tool" -s KILL 120 "${gdb[@]}" -ex "attach $pid" -ex "info threads" -ex "thread apply all bt" -ex "$gend" < /dev/null || true
                done
                exit ;;
            lldb)
                # one lldb per process, under a time limit (it needn't be an ancestor on macOS and
                # Windows): lldb --batch stops at the first command that fails (an attach that macOS
                # refuses), and an lldb that waits (an authorization prompt) mustn't block the job
                for pid in $dpids; do
                    echo "*** process $pid"
                    "$tool" -s KILL 120 lldb --batch -o "process attach --pid $pid" -o "thread backtrace all" -o "process detach" < /dev/null || true
                done
                # shellcheck disable=SC2086 # (Windows: taskkill /T, below)
                [ "$windows" = 1 ] || kill -KILL $pids 2> /dev/null || true
                exit ;;
            esac
        done
        echo "*** No backtraces: no debugger ($debuggers) is installed"
    ) || status=$?
    if [ -s "$hung" ]; then
        status=124
        # stop what still runs (also when the debugger could not attach): timeout passes SIGTERM
        # to the command, then SIGKILL 60 s later; wait for them all, at most 300 s
        tpid=$(head -n 1 "$hung")
        # Windows: taskkill /T kills each program with the Windows processes it started (a native
        # program's children have no Cygwin PID). The programs listed now, still under timeout and
        # its stopped shells, run (the debugger detached): their winpids are their own, not reused ones
        if [ -r /proc/self/winpid ]; then
            for p in $(rwb_under "$tpid" programs); do
                { read -r w < "/proc/$p/winpid"; } 2> /dev/null && MSYS2_ARG_CONV_EXCL='*' taskkill /F /T /PID "$w" > /dev/null 2>&1 || true
            done
        fi
        kill -TERM "$tpid" 2> /dev/null || true
        # and every process under it (a program under a timeout of its own is in another process
        # group: the SIGTERM of timeout doesn't reach it), the stopped ones resumed to get it
        sed 1d "$hung" | while read -r p; do
            [ -z "$p" ] || { kill -TERM "$p"; kill -CONT "$p"; } 2> /dev/null || true
        done
        waited=0
        while [ "$waited" -lt 300 ]; do
            alive=$(while read -r p; do [ -z "$p" ] || ! rwb_alive "$p" || echo "$p"; done < "$hung")
            [ -n "$alive" ] || break
            sleep 1
            waited=$((waited + 1))
        done
    fi
    rm -f "$hung"
    return "$status"
}

# run as a script (not sourced)
if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    [ $# -ge 2 ] || { echo "Usage: $0 LIMIT COMMAND [ARGS...]" >&2; exit 2; }
    run_with_backtrace "$@"
fi
