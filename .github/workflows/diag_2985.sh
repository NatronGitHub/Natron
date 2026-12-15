#!/bin/bash
# [do not merge] diagnostic for #2985 (GUI Natron hangs at start-up on macos-26-intel), run by the
# test job of macos_dmg_tests.yml on this branch instead of the whole Natron-Tests suite:
#
#   diag_2985.sh NATRON.dmg NATRON_TESTS_DIR OUTDIR NAME
#
# 1. The runner, into OUTDIR/NAME-diag-runner.txt: macOS, SIP, the login session and the window
#    server (CGSessionCopyCurrentDictionary), the displays (system_profiler SPDisplaysDataType), and
#    the OpenGL renderers and contexts (diag_2985_glprobe.c).
# 2. Natron.app copied out of the DMG, re-signed ad hoc with its own entitlements plus
#    get-task-allow, so that lldb and sample may attach to it (the hardened runtime is kept).
# 3. One GUI test of Natron-Tests' openfx-gmic suite (DIAG_TEST, default test_gmic_point_click),
#    three times, through diag_2985_wrapper.sh (which samples a hung Natron after DIAG_HANG_SECS,
#    default 240 s, prints its backtraces and kills it): Natron run directly, under lldb, and
#    directly with QT_QPA_PLATFORM=offscreen. Each in OUTDIR/NAME-diag-<variant>/ (its log.txt,
#    sample report and screenshots); the logs are also printed.
set -u
[ $# = 4 ] || { sed -n 2,16p "$0"; exit 2; }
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
for variant in direct lldb offscreen; do
    case $variant in
        offscreen) mode=direct; qpa=offscreen ;;
        *) mode=$variant; qpa= ;;
    esac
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
        ${qpa:+QT_QPA_PLATFORM=$qpa} \
        'QT_LOGGING_RULES=qt.qpa.*.debug=true;qt.qpa.input*.debug=false;qt.qpa.events*.debug=false;qt.qpa.keys*.debug=false;qt.qpa.mouse*.debug=false;qt.qpa.tablet*.debug=false' \
        /bin/bash "$NT/plugins/openfx-gmic/run_tests.sh" "$NT/plugins/openfx-gmic/functional/$TESTNAME.py" < /dev/null) || rc=$?
    log "$TESTNAME, $variant: run_tests.sh exited with status $rc"
    [ $rc = 0 ] || status=1
    rm -rf "$res/cache" "$res/scripts" "$res/empty-natron-path" "$res/$TESTNAME/cache"
    log "$res/$TESTNAME/log.txt:"
    cat "$res/$TESTNAME/log.txt" 2> /dev/null
done
exit $status
