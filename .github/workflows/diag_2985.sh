#!/bin/bash
# [do not merge] diagnostic for #2985 (GUI Natron hangs at start-up on macos-26-intel), run by the
# test job of macos_dmg_tests.yml on this branch instead of the whole Natron-Tests suite:
#
#   diag_2985.sh NATRON.dmg NATRON_TESTS_DIR OUTDIR NAME
#
# 1. The runner, into OUTDIR/NAME-diag-runner.txt: macOS, SIP, the login session and the window
#    server (CGSessionCopyCurrentDictionary), the displays (system_profiler SPDisplaysDataType), and
#    the OpenGL renderers and contexts (diag_2985_glprobe.c).
# 2. IconServices, into OUTDIR/NAME-diag-iconservices.txt: diag_2985_iconprobe.m (a system icon
#    and NSImageNameCaution drawn into a bitmap, timed) with the runner's HOME and a fresh one, the
#    iconservices launchd services and processes, and their last 15 min of log. If a probe times
#    out (60 s), the gui-domain iconservices services are restarted (launchctl kickstart -k), then
#    the system-domain ones (sudo -n) if it still times out, and the probe runs again after each.
#    Every command here has a 60 s limit and never fails the job. What happened is summed up at
#    the end of the file, and printed.
# 3. Natron.app copied out of the DMG, re-signed ad hoc with its own entitlements plus
#    get-task-allow, so that lldb and sample may attach to it (the hardened runtime is kept).
# 4. One GUI test of Natron-Tests' openfx-gmic suite (DIAG_TEST, default test_gmic_point_click),
#    run directly (DIAG_VARIANTS="direct lldb" adds a run under lldb), after the restart if any,
#    through diag_2985_wrapper.sh, which samples a hung Natron after DIAG_HANG_SECS (default
#    240 s), prints its backtraces and kills it; in
#    OUTDIR/NAME-diag-<variant>/ (its log.txt, sample report and screenshots); the log is also printed.
set -u
[ $# = 4 ] || { sed -n 2,23p "$0"; exit 2; }
DMG=$1
NT=$(cd "$2" && pwd)
mkdir -p "$3"
OUT=$(cd "$3" && pwd)
NAME=$4
TESTNAME=${DIAG_TEST:-test_gmic_point_click}
HANG=${DIAG_HANG_SECS:-240}
here=$(cd "$(dirname "$0")" && pwd)
log() { echo "=== diag-2985 $(date '+%F %T') $*"; }
work=$(mktemp -d "${RUNNER_TEMP:-/tmp}/diag-2985.XXXXXX")
# (macOS has no timeout(1): run-natron-tests.sh's Perl one, which run_tests.sh calls as timeout)
mkdir -p "$work/bin"
awk '/^#!\/usr\/bin\/perl$/,/^EOF$/' "$here/../../tools/tart/run-natron-tests.sh" | sed '$d' > "$work/bin/timeout"
chmod +x "$work/bin/timeout"

log "the runner"
{
    sw_vers; uname -a; sysctl -n machdep.cpu.brand_string hw.model hw.ncpu hw.memsize
    csrutil status
    echo "--- id: $(id)"; echo "--- who:"; who
    echo "--- launchctl managername: $(launchctl managername)"
    echo "--- WindowServer:"; pgrep -l WindowServer || echo "no WindowServer process"
    echo "--- loginwindow:"; pgrep -l loginwindow || echo "no loginwindow process"
    echo "--- CGSessionCopyCurrentDictionary, CGMainDisplayID:"
    /usr/bin/python3 -I -c '
import ctypes
cg = ctypes.CDLL("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics")
cf = ctypes.CDLL("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
cg.CGSessionCopyCurrentDictionary.restype = ctypes.c_void_p
cf.CFShow.argtypes = [ctypes.c_void_p]
d = cg.CGSessionCopyCurrentDictionary()
if d:
    cf.CFShow(d)
else:
    print("NULL: no window server session")
cg.CGMainDisplayID.restype = ctypes.c_uint32
did = cg.CGMainDisplayID()
cg.CGDisplayPixelsWide.argtypes = cg.CGDisplayPixelsHigh.argtypes = [ctypes.c_uint32]
cg.CGDisplayPixelsWide.restype = cg.CGDisplayPixelsHigh.restype = ctypes.c_size_t
print("main display %#x: %d x %d" % (did, cg.CGDisplayPixelsWide(did), cg.CGDisplayPixelsHigh(did)))
' 2>&1
    echo "--- system_profiler SPDisplaysDataType:"; system_profiler SPDisplaysDataType
    echo "--- OpenGL (diag_2985_glprobe.c):"
    if xcrun clang -o "$work/glprobe" "$here/diag_2985_glprobe.c" -framework OpenGL; then
        "$work/bin/timeout" -s KILL 120 "$work/glprobe" || echo "glprobe: exit status $?"
    fi
} > "$OUT/$NAME-diag-runner.txt" 2>&1
cat "$OUT/$NAME-diag-runner.txt"

log "IconServices"
T60() { "$work/bin/timeout" -s KILL 60 "$@"; }
ICONS=$OUT/$NAME-diag-iconservices.txt
summary=
note() { summary="$summary$*"$'\n'; }
probe() { # probe LABEL [ENV...]: 0 if the probe finished, 1 otherwise
    local rc=0
    echo "--- iconprobe, $1:"
    shift
    T60 env "$@" "$work/iconprobe" || rc=$?
    echo "--- exit status $rc"
    [ $rc = 0 ]
}
probes() { # probes WHEN: both probes; 0 if both finished
    local ok=0 h
    probe "$1, runner HOME=$HOME" || ok=1
    h=$(mktemp -d "${RUNNER_TEMP:-/tmp}/diag-2985-home.XXXXXX")
    probe "$1, fresh HOME=$h" HOME="$h" || ok=1
    if [ $ok = 0 ]; then note "probes $1: finished"; else note "probes $1: TIMED OUT or failed"; fi
    return $ok
}
labels() { # labels DOMAIN: the labels of DOMAIN's iconservices services
    T60 launchctl print "$1" 2> /dev/null | awk 'NF == 3 && ($1 ~ /^[0-9]+$/ || $1 == "-") && tolower($3) ~ /iconservices/ { print $3 }'
}
{
    if /usr/bin/clang -o "$work/iconprobe" "$here/diag_2985_iconprobe.m" -framework AppKit; then
        probes "before any restart" && hung=0 || hung=1
    else
        note "iconprobe: did not compile"; hung=-1
    fi
    uid=$(id -u)
    echo "--- launchctl print gui/$uid | grep -i iconservices:"; T60 launchctl print "gui/$uid" | grep -i iconservices
    echo "--- launchctl print system | grep -i iconservices:"; T60 launchctl print system | grep -i iconservices
    echo "--- pgrep -lf -i iconservices:"; T60 pgrep -lf -i iconservices
    echo "--- log show --last 15m, process BEGINSWITH iconservices (first 3000 lines):"
    T60 log show --last 15m --style compact --predicate 'process BEGINSWITH "iconservices"' | head -n 3000
    if [ "$hung" = 1 ]; then
        for domain in "gui/$uid" system; do
            sudo=(); [ "$domain" = system ] && sudo=(sudo -n)
            l=$(labels "$domain")
            [ -n "$l" ] || { note "kickstart $domain: no iconservices label found"; continue; }
            for label in $l; do
                rc=0; T60 ${sudo[@]+"${sudo[@]}"} launchctl kickstart -k "$domain/$label" || rc=$?
                note "kickstart -k $domain/$label: exit status $rc"
            done
            echo "--- pgrep -lf -i iconservices, after the restart in $domain:"; T60 pgrep -lf -i iconservices
            probes "after the restart in $domain" && { hung=0; break; }
        done
        if [ "$hung" = 0 ]; then state=answering; else state="still hung"; fi
        note "$TESTNAME below runs after the restart, with IconServices $state"
    fi
    echo "=== summary"; printf '%s' "$summary"
} > "$ICONS" 2>&1
cat "$ICONS"

log "Natron.app from $DMG"
mnt=$work/dmg; mkdir "$mnt"
hdiutil attach -nobrowse -readonly -noautoopen -mountpoint "$mnt" "$DMG" > /dev/null || exit 1
ditto "$(ls -d "$mnt"/*.app | head -1)" "$work/Natron.app"
hdiutil detach -quiet "$mnt"
APP=$work/Natron.app
file "$APP/Contents/MacOS/Natron"
ls "$APP/Contents/PlugIns/platforms" 2> /dev/null || echo "no Contents/PlugIns/platforms"
codesign -d --entitlements - --xml "$APP" > "$work/ent.plist" 2> /dev/null || true
codesign -dv "$APP" 2>&1 | sed 's/^/    /'
[ -s "$work/ent.plist" ] || printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' \
    '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
    '<plist version="1.0"><dict/></plist>' > "$work/ent.plist"
/usr/libexec/PlistBuddy -c "Add :com.apple.security.get-task-allow bool true" "$work/ent.plist" ||
    /usr/libexec/PlistBuddy -c "Set :com.apple.security.get-task-allow true" "$work/ent.plist"
if codesign --force --sign - --options runtime --entitlements "$work/ent.plist" "$APP"; then
    log "re-signed with get-task-allow:"; codesign -d --entitlements - "$APP" 2>&1 | sed 's/^/    /'
elif codesign --force --sign - --options runtime --entitlements "$work/ent.plist" "$APP/Contents/MacOS/Natron"; then
    log "re-signed Contents/MacOS/Natron only, with get-task-allow"
else
    log "could not re-sign: lldb and sample may fail to attach"
fi

status=0
# shellcheck disable=SC2086 # a list of variants
for variant in ${DIAG_VARIANTS:-direct}; do
    mode=$variant
    res=$OUT/$NAME-diag-$variant
    log "$TESTNAME, $variant"
    rc=0
    # as run_plugin_suites.sh; TEST_TIMEOUT (run_tests.sh's limit, and Natron's NATRON_TEST_TIMEOUT)
    # above the wrapper's HANG, so that the wrapper sees the hang first
    (cd "$work" && env -i HOME="$HOME" USER="$USER" LOGNAME="$USER" SHELL=/bin/bash TMPDIR="${TMPDIR:-/tmp}" LANG=en_US.UTF-8 \
        PATH="$work/bin:/usr/bin:/bin:/usr/sbin:/sbin" NATRON_COMMIT="${GITHUB_SHA:-RB-2.6}" KNOWN_FAILURES_ARCH=x86_64 \
        NATRON_BIN_DIR="$APP/Contents/MacOS" OFX_PLUGIN_PATH="$APP/Contents/Plugins/OFX/Natron" NATRON_TESTS_NO_SKIP=1 \
        OCIO="$APP/Contents/Resources/OpenColorIO-Configs/blender/config.ocio" OUT="$res" TEST_TIMEOUT=$((HANG + 300)) \
        NATRON_TEST_WRAPPER="$here/diag_2985_wrapper.sh" DIAG_MODE=$mode DIAG_HANG_SECS="$HANG" DIAG_OUT="$res/$TESTNAME" \
        'QT_LOGGING_RULES=qt.qpa.*.debug=true;qt.qpa.input*.debug=false;qt.qpa.events*.debug=false;qt.qpa.keys*.debug=false;qt.qpa.mouse*.debug=false;qt.qpa.tablet*.debug=false' \
        /bin/bash "$NT/plugins/openfx-gmic/run_tests.sh" "$NT/plugins/openfx-gmic/functional/$TESTNAME.py" < /dev/null) || rc=$?
    log "$TESTNAME, $variant: run_tests.sh exited with status $rc"
    [ $rc = 0 ] || status=1
    rm -rf "$res/cache" "$res/scripts" "$res/empty-natron-path" "$res/$TESTNAME/cache"
    log "$res/$TESTNAME/log.txt:"
    cat "$res/$TESTNAME/log.txt" 2> /dev/null
done
exit $status
