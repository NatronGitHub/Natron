#!/bin/bash
# Unit test of with-window-manager.sh with fake xprop and openbox (no X server): the command runs
# under openbox and its status is the script's; openbox is started again when it exits at once (as
# when it connects while Xvfb resets), and so is xprop when the display refuses it; their messages
# are shown, and both are stopped after the command; the script fails, without running the
# command, when openbox never starts or another window manager owns the screen.
# Run it after changing with-window-manager.sh: .github/workflows/with-window-manager_test.sh
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/with-window-manager.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
mkdir "$tmp/bin"

# The fake display refuses its first $DISPLAY_UP_AFTER connections (xprop or openbox): connect
# counts one and fails until then. The count is updated under a lock (mkdir is atomic): xprop and
# openbox connect at the same time, and an unlocked reader could see the file empty while it is
# rewritten and count itself as the first connection.
cat > "$tmp/bin/connect" <<'CONNECT'
#!/bin/bash
locked=false
for _ in $(seq 500); do
    if mkdir "$FAKE/connections.lock" 2>/dev/null; then locked=true; break; fi
    sleep 0.01
done
$locked || { echo "connect: cannot take $FAKE/connections.lock in 5 s" >&2; exit 2; }
n=$(( $(cat "$FAKE/connections" 2>/dev/null || echo 0) + 1 ))
echo "$n" > "$FAKE/connections"
rmdir "$FAKE/connections.lock"
[ "$n" -gt "${DISPLAY_UP_AFTER:-0}" ]
CONNECT
# xprop -root [-spy] _NET_SUPPORTING_WM_CHECK: prints the property (a window id while $tmp/owner
# exists); with -spy, stays connected and prints it again when it changes, until it is killed
cat > "$tmp/bin/xprop" <<'XPROP'
#!/bin/bash
connect || { echo "xprop:  unable to open display ':99'" >&2; exit 1; }
if [ "$2" = -spy ]; then echo $$ >> "$FAKE/xprop.pids"; fi
trap 'exit 0' TERM
owned=x
while :; do
    if [ -e "$FAKE/owner" ]; then now=yes; else now=no; fi
    if [ "$now" != "$owned" ]; then
        owned=$now
        if [ "$owned" = yes ]; then
            echo "_NET_SUPPORTING_WM_CHECK(WINDOW): window id # 0x200001"
        else
            echo "_NET_SUPPORTING_WM_CHECK:  not found."
        fi
    fi
    [ "$2" = -spy ] || exit 0
    sleep 0.1
done
XPROP
# openbox: exits at once with openbox's message when the display doesn't answer, as the first
# $OPENBOX_FAILS starts do, or when another window manager owns the screen; otherwise owns the
# screen until it is killed
cat > "$tmp/bin/openbox" <<'OPENBOX'
#!/bin/bash
n=$(( $(cat "$FAKE/openbox.starts" 2>/dev/null || echo 0) + 1 ))
echo "$n" > "$FAKE/openbox.starts"
if ! connect || [ "$n" -le "${OPENBOX_FAILS:-0}" ]; then
    echo "Openbox-Message: Failed to open the display from the DISPLAY environment variable." >&2
    exit 1
fi
if [ -e "$FAKE/owner" ]; then
    echo "Openbox-Message: A window manager is already running on screen 0" >&2
    exit 1
fi
echo $$ > "$FAKE/openbox.pid"
touch "$FAKE/owner"
trap 'rm -f "$FAKE/owner"; exit 0' TERM
while :; do sleep 0.1; done
OPENBOX
chmod +x "$tmp/bin/connect" "$tmp/bin/xprop" "$tmp/bin/openbox"

# check NAME EXPECTED_STATUS EXPECTED_STARTS PRE_OWNED REGEX...: runs the script on a command that
# prints "command ran" and exits with 3; each REGEX must match its output, each !REGEX must not;
# openbox must have been started EXPECTED_STARTS times and be stopped at the end
check() {
    local name=$1 expected=$2 starts=$3 owned=$4 status=0 out re ok=true
    shift 4
    rm -rf "$tmp"/connections "$tmp"/connections.lock "$tmp"/openbox.* "$tmp"/xprop.pids "$tmp"/owner
    if [ "$owned" = owned ]; then touch "$tmp/owner"; fi
    out=$(FAKE=$tmp PATH=$tmp/bin:$PATH DISPLAY=:99 "$BASH" "$script" "$BASH" -c 'echo command ran; exit 3' 2>&1) \
        || status=$?
    [ "$status" = "$expected" ] || ok=false
    [ "$(cat "$tmp/openbox.starts" 2>/dev/null || echo 0)" = "$starts" ] || ok=false
    local pid  # openbox and xprop stopped (they exit within 0.1 s of their SIGTERM)
    while read -r pid; do
        for _ in $(seq 20); do
            kill -0 "$pid" 2>/dev/null || break
            sleep 0.1
        done
        if kill -0 "$pid" 2>/dev/null; then
            ok=false
            kill "$pid"
        fi
    done < <(cat "$tmp/openbox.pid" "$tmp/xprop.pids" 2>/dev/null)
    for re in "$@"; do
        case "$re" in
            '!'*) ! grep -Eq "${re#!}" <<< "$out" || ok=false ;;
            *) grep -Eq "$re" <<< "$out" || ok=false ;;
        esac
    done
    if $ok; then
        echo "PASS $name"
    else
        echo "FAIL $name (status $status, expected $expected; openbox starts $(cat "$tmp/openbox.starts" 2>/dev/null || echo 0), expected $starts)"
        echo "$out" | sed 's/^/  /'
        failed=1
    fi
}

DISPLAY_UP_AFTER=0 OPENBOX_FAILS=0 check "openbox starts: the command runs, with its status" 3 1 free \
    "openbox runs on :99" "command ran" "!did not start"
DISPLAY_UP_AFTER=1 OPENBOX_FAILS=0 check "xprop refused once is started again" 3 1 free \
    "did not start on :99 \(attempt 1\)" "  xprop:  unable to open display" "openbox runs on :99" "command ran"
DISPLAY_UP_AFTER=0 OPENBOX_FAILS=1 check "openbox that exits at once is started again" 3 2 free \
    "did not start on :99 \(attempt 1\)" "  Openbox-Message: Failed to open the display" "openbox runs on :99" "command ran"
DISPLAY_UP_AFTER=0 OPENBOX_FAILS=2 check "openbox that exits twice is started a third time" 3 3 free \
    "\(attempt 2\)" "openbox runs on :99" "command ran"
DISPLAY_UP_AFTER=0 OPENBOX_FAILS=5 check "openbox never starts: fails, the command doesn't run" 1 3 free \
    "\(attempt 3\)" "openbox did not start on :99$" "!command ran" "!openbox runs"
DISPLAY_UP_AFTER=3 OPENBOX_FAILS=0 check "a display that refuses xprop is never opened: fails" 1 0 free \
    "  xprop:  unable to open display" "openbox did not start on :99$" "!command ran"
DISPLAY_UP_AFTER=0 OPENBOX_FAILS=0 check "another window manager owns the screen: fails at once" 1 0 owned \
    "another window manager already runs on :99" "!command ran" "!openbox runs"

status=0
out=$(env -u DISPLAY "$BASH" "$script" true 2>&1) || status=$?
if [ "$status" != 0 ] && grep -q "DISPLAY is not set" <<< "$out"; then
    echo "PASS no DISPLAY: fails"
else
    echo "FAIL no DISPLAY: fails (status $status)"; echo "$out" | sed 's/^/  /'; failed=1
fi
status=0
out=$(DISPLAY=:99 "$BASH" "$script" 2>&1) || status=$?
if [ "$status" = 2 ] && grep -q "^usage:" <<< "$out"; then
    echo "PASS no command: usage, status 2"
else
    echo "FAIL no command: usage, status 2 (status $status)"; echo "$out" | sed 's/^/  /'; failed=1
fi

if [ "$failed" = 0 ]; then
    echo "with-window-manager_test.sh: all tests passed"
fi
exit "$failed"
