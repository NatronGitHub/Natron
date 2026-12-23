#!/bin/bash
# Run the plug-in suites of Natron-Tests, plugins/<repository>/run_tests.sh (the tests of an OpenFX
# plug-in repository's plug-ins in Natron), against a Natron package and the plug-ins bundled with
# it, and collect their results next to those of the integration suite. The plug-in repositories'
# CI doesn't run these suites: Natron's package workflows do, on every package (weekly runs,
# releases and manual dispatches). Called by tools/docker/natron-test.sh -p (Linux),
# tools/tart/run-natron-tests.sh with PLUGIN_SUITES=1 (macOS) and the natron-tests job of
# .github/workflows/build_installer.yml (Windows).
#
#   run_plugin_suites.sh NATRON_TESTS_DIR NATRON_BIN_DIR PLUGINS_DIR OUTDIR NAME
#
# NATRON_TESTS_DIR: a Natron-Tests checkout. NATRON_BIN_DIR: the directory of the package's Natron
# and NatronRenderer (Natron.exe and NatronRenderer.exe on Windows). PLUGINS_DIR: its bundled
# plug-ins (Plugins/OFX/Natron), given to each suite as its only OFX_PLUGIN_PATH; a POSIX path,
# also on Windows (Git Bash's /c/...), since the suites split OFX_PLUGIN_PATH at colons.
# Each suite runs with NATRON_TESTS_NO_SKIP=1: a skipped test fails, and a suite whose plug-in is
# missing from PLUGINS_DIR fails. PLUGIN_SUITES_ALLOW_SKIP=1 lets any test skip
# (NATRON_TESTS_NO_SKIP=0), for a platform that can't run the GUI tests (no OpenGL); a missing
# plug-in still fails. NATRON_COMMIT (the Natron commit whose Tests/gui helpers the suites fetch;
# default: their own, RB-2.6) is passed on, and PLUGIN_TEST_TIMEOUT (seconds per test, default 600)
# as TEST_TIMEOUT. A suite that pytest drives runs it with PYTEST (default: python3 -m pytest),
# which the caller sets to a Python with pytest installed. KNOWN_FAILURES_ARCH (arm64 or x86_64,
# the architecture of the package's Natron; default: the shell's) is passed on too: it picks a
# suite's known_failures/ lists. The GUI tests need a display: on Linux, run this script under
# xvfb-run.
# Results in OUTDIR, for each suite <repository>:
#   NAME-plugins-<repository>.log   its output (the tail of each failed test's log included)
#   NAME-plugins-<repository>.txt   its summary.txt (openfx-gmic's: a "<test>: PASS|FAIL|SKIP, <n> s"
#                                   line per test, or KNOWN FAIL or UNEXPECTED PASS for a test of its
#                                   known_failures/; openfx-misc's: pytest's last report line,
#                                   then a "<test>: PASS|FAIL|SKIP, <n> s" line per GUI test)
#   NAME-plugins-<repository>/      its work directory: each test's log, screenshots, outputs and
#                                   test HOME (with the plug-in's own files), not Natron's caches
# Exit status: 0 if every suite passed, 1 if a suite failed or there is none, 2 on a usage error.
set -u

[ $# = 5 ] || { sed -n 2,33p "$0"; exit 2; }
[ -d "$1/plugins" ] || { echo "$1 has no plugins/ directory: not a Natron-Tests checkout with plug-in suites" >&2; exit 2; }
NT=$(cd "$1" && pwd)
BIN=$2
PLUGINS=$3
[ -d "$PLUGINS" ] || { echo "no plug-in directory $PLUGINS" >&2; exit 2; }
mkdir -p "$4" || exit 2
OUT=$(cd "$4" && pwd)
NAME=$5
work=$(mktemp -d "${TMPDIR:-/tmp}/natron-plugin-suites.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT
# (not the caller's TEST_TIMEOUT, which may be the whole integration suite's)
TEST_TIMEOUT=${PLUGIN_TEST_TIMEOUT:-600}
export TEST_TIMEOUT
no_skip=1
[ "${PLUGIN_SUITES_ALLOW_SKIP:-0}" != 1 ] || no_skip=0

status=0
n=0
for s in "$NT"/plugins/*/run_tests.sh; do
    [ -f "$s" ] || continue
    repo=$(basename "$(dirname "$s")")
    n=$((n + 1))
    res=$OUT/$NAME-plugins-$repo
    rm -rf "$res" "$res.log" "$res.txt"
    echo "=== $(date '+%F %T') plugins/$repo"
    rc=0
    (cd "$work" && NATRON_BIN_DIR=$BIN OFX_PLUGIN_PATH=$PLUGINS NATRON_TESTS_NO_SKIP=$no_skip OUT="$work/$repo" \
        bash "$s" < /dev/null > "$res.log" 2>&1) || rc=$?
    [ ! -f "$work/$repo/summary.txt" ] || cp "$work/$repo/summary.txt" "$res.txt"
    if [ -d "$work/$repo" ]; then
        mkdir -p "$res"
        (cd "$work/$repo" && tar -cf - --exclude cache --exclude 'natron-cache*' --exclude __pycache__ --exclude empty-natron-path .) |
            (cd "$res" && tar -xf -) || echo "Warning: could not copy the work directory of plugins/$repo"
    fi
    if [ $rc = 0 ]; then
        echo "plugins/$repo: PASS"
    else
        case $rc in
            1) why="a test failed, a known failure passed (UNEXPECTED PASS), or the suite's setup failed" ;;
            77) why="no NatronRenderer in NATRON_BIN_DIR, or every test skipped" ;;
            *) why="the suite was interrupted or could not run" ;;
        esac
        echo "plugins/$repo: FAIL (exit status $rc: $why)"
        status=1
    fi
    if [ -f "$res.txt" ]; then
        sed 's/^/    /' "$res.txt"
    else
        tail -n 20 "$res.log" | sed 's/^/    /'
    fi
done
if [ $n = 0 ]; then
    echo "Error: no plugins/*/run_tests.sh in $NT"
    status=1
fi
exit $status
