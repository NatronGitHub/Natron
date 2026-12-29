#!/bin/bash
# Run the Natron-Tests regression suite (runTests.sh) against a Natron.app, on the machine this
# script runs on, and collect the results as in the Natron release assets. The machine should be a
# bare macOS: no MacPorts, Homebrew or Natron SDK on the PATH or in /opt/local, so that a missing
# or too-new bundled library shows up. Used inside the test VM by natron-test.sh, and on GitHub's
# runners by .github/workflows/macos_dmg_tests.yml.
#
#   run-natron-tests.sh NATRON.app|NATRON.dmg NATRON_TESTS_DIR OUTDIR NAME
#
# NATRON_TESTS_DIR is a Natron-Tests checkout; the suite is its integration/ directory, with
# known_failures/ (its result.txt, summary.txt and failed/ are overwritten). TEST=TestFoo or
# TESTCUSTOM=TestBar run a single test (see runTests.sh);
# TEST_TIMEOUT (seconds, default 14400) limits the whole suite, through run-with-backtrace.sh (next
# to this script, or in ../jenkins in a Natron checkout), with which runTests.sh also limits each
# render (RUN_WITH_BACKTRACE): one still running at the limit is stopped, after its backtraces
# (lldb) where lldb may attach. The DMG's NatronRenderer is signed with the hardened runtime and
# without get-task-allow: it gets a clean stop only, no backtrace. ALL_PROXY is passed on to
# runTests.sh.
# KNOWN_FAILURES_ARCH (arm64 or x86_64, default: the architecture of NatronRenderer) selects the
# known_failures/ lists of the CPU architecture (the integration suite's and the plug-in suites').
# PLUGIN_SUITES=1: also run Natron-Tests' plug-in suites (plugins/*/run_tests.sh) on the app's
# Natron and its bundled plug-ins, after the integration suite, through
# ../utils/run_plugin_suites.sh (next to this script in a Natron checkout); NATRON_COMMIT is the
# Natron commit whose Tests/gui helpers they fetch, and PLUGIN_SUITES_TIMEOUT (seconds, default
# 3600) limits them all, through run-with-backtrace.sh too. PYTEST (default: python3 -m pytest) is the pytest command of the suites
# that pytest drives. The GUI tests need the logged-in desktop.
# TESTS_PART selects the tests (default all): headless runs the integration suite and, with
# PLUGIN_SUITES=1, the plug-in suites without their GUI tests (they get a NATRON_BIN_DIR with only a
# NatronRenderer, so that their GUI tests skip, and skips are allowed: PLUGIN_SUITES_ALLOW_SKIP=1);
# gui runs only the plug-in suites, in full (their GUI tests and, again, their headless ones; a skip
# fails), and needs PLUGIN_SUITES=1. Together they run every test, e.g. on two machines.
# Results in OUTDIR (TESTS_PART=gui: only the plug-in suites'):
#   NAME-tests.txt                  runTests.sh's result.txt (one "Test : PASS", "FAIL",
#                                   "KNOWN FAIL" or "UNEXPECTED PASS" line per test)
#   NAME-tests-summary.txt          the counts of PASS, FAIL, KNOWN FAIL, UNEXPECTED PASS
#   NAME-unit_tests_failures.zip    the failed tests' outputs and references, in a
#                                   NAME-unit_tests_failures/ directory (only if a test failed)
#   NAME-tests.log                  runTests.sh's output
#   NAME-plugins-<repository>.*     with PLUGIN_SUITES=1, each plug-in suite's results
# The tests use the blender OpenColorIO config (Natron-Tests' OCIO references name its color
# spaces), which Natron.app doesn't bundle: OCIO_CONFIGS_SRC is an OpenColorIO-Configs folder that
# has it; by default (this script in a Natron checkout), the tag archive of the checkout's
# OpenColorIO-Configs version is downloaded.
# Exit status: 0 if every test passed or is a known failure, 1 otherwise: a test failed that isn't
# a known failure, a known failure passed (UNEXPECTED PASS), the suite did not run, or (with
# PLUGIN_SUITES=1) a plug-in suite failed.
set -euo pipefail

[ $# = 4 ] || { sed -n 2,41p "$0"; exit 2; }
SRC=$1
[ -f "$2/integration/runTests.sh" ] ||
    { echo "$2 has no integration/runTests.sh: use a Natron-Tests with the integration/ and parity/ layout" >&2; exit 2; }
NT=$(cd "$2" && pwd)
PLUGIN_SUITES=${PLUGIN_SUITES:-0}
TESTS_PART=${TESTS_PART:-all}
case $TESTS_PART in
    all | headless) ;;
    gui) [ "$PLUGIN_SUITES" = 1 ] || { echo "TESTS_PART=gui needs PLUGIN_SUITES=1" >&2; exit 2; } ;;
    *) echo "TESTS_PART=$TESTS_PART: not all, headless or gui" >&2; exit 2 ;;
esac
SUITES_SCRIPT=$(cd "$(dirname "$0")" && pwd)/../utils/run_plugin_suites.sh
[ "$PLUGIN_SUITES" != 1 ] || [ -f "$SUITES_SCRIPT" ] ||
    { echo "PLUGIN_SUITES=1, but there is no $SUITES_SCRIPT" >&2; exit 2; }
TESTS=$(cd "$2/integration" && pwd)
mkdir -p "$3"
OUT=$(cd "$3" && pwd)
NAME=$4
TEST_TIMEOUT=${TEST_TIMEOUT:-14400}
log() { echo "=== $(date '+%F %T') $*"; }

[ -f "$TESTS/known_failures/common.txt" ] ||
    { echo "$TESTS has no known_failures/common.txt: use a Natron-Tests with the known-failures lists" >&2; exit 2; }
rm -f "$OUT/$NAME-tests.log" "$OUT/$NAME-tests.txt" "$OUT/$NAME-tests-summary.txt" "$OUT/$NAME-unit_tests_failures.zip"
rm -rf "$OUT/$NAME-plugins-"*
work=$(mktemp -d "${TMPDIR:-/tmp}/natron-tests.XXXXXX")
mnt=
cleanup() {
    [ -z "$mnt" ] || hdiutil detach -quiet "$mnt" || hdiutil detach -quiet -force "$mnt" || true
    # the app copied from the DMG has read-only directories
    chmod -R u+w "$work" 2> /dev/null || true
    rm -rf "$work"
}
trap cleanup EXIT

# the app, copied out of the DMG (read-only, and its path must not change during the tests)
if [ "${SRC%.dmg}" != "$SRC" ]; then
    mnt=$work/dmg; mkdir "$mnt"
    hdiutil attach -nobrowse -readonly -noautoopen -mountpoint "$mnt" "$SRC" > /dev/null
    app=$(ls -d "$mnt"/*.app | head -1)
    ditto "$app" "$work/Natron.app"
    hdiutil detach -quiet "$mnt"; mnt=
    APP=$work/Natron.app
else
    APP=$(cd "$SRC" && pwd)
fi
[ -x "$APP/Contents/MacOS/NatronRenderer" ] || { echo "no NatronRenderer in $APP" >&2; exit 2; }
# the known failures of the app's architecture, not of the machine's: an x86_64 app may run on an
# arm64 Mac (Rosetta), where runTests.sh would take arm64 from uname -m. file(1), not lipo: a bare
# macOS has no developer tools, and lipo is then only the xcode-select shim
if [ -z "${KNOWN_FAILURES_ARCH:-}" ]; then
    case $(file -b "$APP/Contents/MacOS/NatronRenderer") in
        *universal*) KNOWN_FAILURES_ARCH=$(uname -m) ;;   # universal: the native one
        *arm64*) KNOWN_FAILURES_ARCH=arm64 ;;
        *x86_64*) KNOWN_FAILURES_ARCH=x86_64 ;;
        *) echo "NatronRenderer: unknown architecture" >&2; exit 2 ;;
    esac
fi

# gtimeout (GNU coreutils) is what runTests.sh uses on macOS, and the plug-in suites use timeout:
# a minimal one in Perl (part of macOS), under both names
mkdir -p "$work/bin"
cat > "$work/bin/gtimeout" <<"EOF"
#!/usr/bin/perl
# minimal GNU timeout: gtimeout [-s SIGNAL] [-k DURATION] DURATION COMMAND [ARG...]; exit status
# 124 on timeout. The command runs in its own process group, which gets SIGNAL as a whole on
# timeout, then SIGKILL after the -k duration if it still runs
use strict; use POSIX ":sys_wait_h";
sub secs { my $d = shift; $d =~ s/s$//; $d *= 60 if $d =~ s/m$//; $d *= 3600 if $d =~ s/h$//; return $d; }
my $sig = "TERM"; my $kill_after = 0;
while (@ARGV && $ARGV[0] =~ /^-/) { my $o = shift @ARGV; if ($o eq "-s") { $sig = shift @ARGV } elsif ($o =~ /^-s(.+)/) { $sig = $1 } elsif ($o eq "-k") { $kill_after = secs(shift @ARGV) } elsif ($o =~ /^-k(.+)/) { $kill_after = secs($1) } elsif ($o eq "--") { last } }
my $d = secs(shift @ARGV);
$sig =~ s/^SIG//;
my $pid = fork(); die "fork: $!" unless defined $pid;
if ($pid == 0) { setpgrp(0, 0); exec { $ARGV[0] } @ARGV or die "exec $ARGV[0]: $!"; }
my $timedout = 0;
local $SIG{ALRM} = sub { if ($timedout) { kill "KILL", -$pid; } else { $timedout = 1; kill $sig, -$pid; alarm $kill_after if $kill_after > 0; } };
alarm $d;
my $r; do { $r = waitpid($pid, 0); } while ($r == -1 && $!{EINTR}); my $st = $?; alarm 0;
exit 124 if $timedout;
exit($st & 127 ? 128 + ($st & 127) : $st >> 8);
EOF
chmod +x "$work/bin/gtimeout"

if [ -z "${OCIO_CONFIGS_SRC:-}" ]; then
    here=$(cd "$(dirname "$0")" && pwd)
    [ -f "$here/../jenkins/release-ref.sh" ] ||
        { echo "OCIO_CONFIGS_SRC is not set, and $0 is not in a Natron checkout: set it to an OpenColorIO-Configs folder" >&2; exit 2; }
    OCIO_CONFIGS_SRC=$work/OpenColorIO-Configs
    "$here/../../.github/workflows/download_test_data.sh" ocio "$OCIO_CONFIGS_SRC"
fi
OCIO_CONFIGS_SRC=$(cd "$OCIO_CONFIGS_SRC" && pwd)
[ -f "$OCIO_CONFIGS_SRC/blender/config.ocio" ] || { echo "$OCIO_CONFIGS_SRC has no blender/config.ocio" >&2; exit 2; }
ln -s gtimeout "$work/bin/timeout"
rwb=$(cd "$(dirname "$0")" && pwd)/run-with-backtrace.sh
[ -f "$rwb" ] || rwb=$(cd "$(dirname "$0")/../jenkins" && pwd)/run-with-backtrace.sh
[ -f "$rwb" ] || { echo "no run-with-backtrace.sh next to $0 or in ../jenkins" >&2; exit 2; }

log "Natron.app: $KNOWN_FAILURES_ARCH; machine: $(uname -m); tests: $TESTS_PART"
status=0
if [ "$TESTS_PART" != gui ]; then
    log "running Natron-Tests on $APP (TEST=${TEST:-${TESTCUSTOM:-all}})"
    rm -rf "$TESTS/result.txt" "$TESTS/summary.txt" "$TESTS/failed"
    # NATRON_DISK_CACHE_PATH keeps Natron's caches in $work, not in the user's ~/Library/Caches
    (cd "$TESTS" &&
        env -i HOME="$HOME" USER="$USER" LOGNAME="$USER" SHELL=/bin/bash TMPDIR="${TMPDIR:-/tmp}" LANG=en_US.UTF-8 \
            PATH="$work/bin:/usr/bin:/bin:/usr/sbin:/sbin" \
            ${ALL_PROXY:+ALL_PROXY=$ALL_PROXY NO_PROXY=localhost,127.0.0.1} \
            ${TEST:+"TEST=$TEST"} ${TESTCUSTOM:+"TESTCUSTOM=$TESTCUSTOM"} KNOWN_FAILURES_ARCH="$KNOWN_FAILURES_ARCH" \
            NATRON_DISK_CACHE_PATH="$work/NatronTmpCacheDir" \
            OCIO="$OCIO_CONFIGS_SRC/blender/config.ocio" \
            FFMPEG="$APP/Contents/MacOS/ffmpeg" COMPARE="$APP/Contents/MacOS/idiff" RUN_WITH_BACKTRACE="$rwb" \
            TIMEOUT="$work/bin/gtimeout" /bin/bash "$rwb" "$TEST_TIMEOUT" /bin/bash runTests.sh "$APP/Contents/MacOS/NatronRenderer" \
            > "$OUT/$NAME-tests.log" 2>&1) || status=$?
    log "runTests.sh exited with status $status"

    # runTests.sh only copies the images of the failed render tests to failed/: also copy those
    # of the failed custom tests (TestCMD, TestWriteFFmpeg/<format>, ...), as <test>-<name>
    if [ -f "$TESTS/result.txt" ]; then
        mkdir -p "$TESTS/failed"
        (cd "$TESTS" && grep -E " : (KNOWN )?FAIL\$" result.txt | sed -E "s/ : (KNOWN )?FAIL\$//" | while IFS= read -r t; do
            case $t in */*)
                d=${t%%/*}/formats/${t#*/}
                if [ -d "$d" ]; then   # TestWriteFFmpeg/<format>: all the frames of that format
                    for f in "$d"/reference*.jpg "$d"/output*.jpg "$d"/comp*.jpg "$d"/reference*.png "$d"/output*.png "$d"/comp*.png; do
                        [ -f "$f" ] && cp "$f" "failed/$(echo "$t" | tr / -)-$(basename "$f")"
                    done
                else                   # TestCMD/<n>: frame n of the test
                    d=${t%/*}; n=${t##*/}
                    for f in "$d/reference$n.jpg" "$d/output$n.jpg" "$d/comp$n.jpg" "$d/reference$n.png" "$d/output$n.png" "$d/comp$n.png"; do
                        [ -f "$f" ] && cp "$f" "failed/$(echo "$d" | tr / -)-$(basename "$f")"
                    done
                fi ;;
            esac
        done) || true
        cp "$TESTS/result.txt" "$OUT/$NAME-tests.txt"
        [ ! -f "$TESTS/summary.txt" ] || cp "$TESTS/summary.txt" "$OUT/$NAME-tests-summary.txt"
        if [ -n "$(ls -A "$TESTS/failed")" ]; then
            mkdir "$work/$NAME-unit_tests_failures"
            cp -R "$TESTS/failed/" "$work/$NAME-unit_tests_failures/"
            (cd "$work" && zip -r -q "$OUT/$NAME-unit_tests_failures.zip" "$NAME-unit_tests_failures")
        fi
    fi

    if [ -f "$OUT/$NAME-tests.txt" ] && [ -f "$OUT/$NAME-tests-summary.txt" ]; then
        # runTests.sh exits 1 when a test fails that isn't a known failure or a known failure passes;
        # summary.txt has the counts
        log "Natron-Tests ($OUT/$NAME-tests.txt):"
        cat "$OUT/$NAME-tests-summary.txt"
        [ "$status" = 0 ] || log "Error: runTests.sh exited with status $status (a test failed that isn't a known failure, a known failure passed, or the run failed)"
        # also with a Natron-Tests whose runTests.sh doesn't fail on unexpected passes yet
        if grep -q '^UNEXPECTED PASS: [1-9]' "$OUT/$NAME-tests-summary.txt"; then
            log "Error: known failures passed (UNEXPECTED PASS): remove them from Natron-Tests' integration/known_failures/"
            status=1
        fi
    elif [ -f "$OUT/$NAME-tests.txt" ]; then
        log "Error: no summary.txt: runTests.sh did not finish (see $OUT/$NAME-tests.log)"
        status=1
    else
        log "Error: no result.txt (see $OUT/$NAME-tests.log)"
        status=1
    fi
fi

if [ "$PLUGIN_SUITES" = 1 ]; then
    # the directory of Natron and NatronRenderer that the suites run; for headless, one with only a
    # NatronRenderer, which runs the app's (the suites skip their GUI tests without a Natron)
    bin=$APP/Contents/MacOS
    allow_skip=0
    if [ "$TESTS_PART" = headless ]; then
        bin=$work/headless-bin; mkdir "$bin"
        printf '#!/bin/bash\nexec %q "$@"\n' "$APP/Contents/MacOS/NatronRenderer" > "$bin/NatronRenderer"
        chmod +x "$bin/NatronRenderer"
        allow_skip=1
    fi

    log "running the plug-in suites of Natron-Tests on $APP ($TESTS_PART)"
    pstatus=0
    env -i HOME="$HOME" USER="$USER" LOGNAME="$USER" SHELL=/bin/bash TMPDIR="${TMPDIR:-/tmp}" LANG=en_US.UTF-8 \
        PATH="$work/bin:/usr/bin:/bin:/usr/sbin:/sbin" \
        ${ALL_PROXY:+ALL_PROXY=$ALL_PROXY NO_PROXY=localhost,127.0.0.1} ${NATRON_COMMIT:+"NATRON_COMMIT=$NATRON_COMMIT"} \
        ${PYTEST:+"PYTEST=$PYTEST"} KNOWN_FAILURES_ARCH="$KNOWN_FAILURES_ARCH" OCIO="$OCIO_CONFIGS_SRC/blender/config.ocio" \
        PLUGIN_SUITES_ALLOW_SKIP=$allow_skip \
        TIMEOUT="$work/bin/gtimeout" /bin/bash "$rwb" "${PLUGIN_SUITES_TIMEOUT:-3600}" /bin/bash "$SUITES_SCRIPT" "$NT" "$bin" "$APP/Contents/Plugins/OFX/Natron" "$OUT" "$NAME" || pstatus=$?
    log "run_plugin_suites.sh exited with status $pstatus"
    [ "$pstatus" = 0 ] || { log "Error: a plug-in suite failed (see $OUT/$NAME-plugins-*.log)"; status=1; }
fi
[ "$status" = 0 ] || exit 1
