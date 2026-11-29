#!/bin/bash
# Run a command under a window manager (openbox) on $DISPLAY, inside xvfb-run in CI.
# A bare Xvfb has no window manager, so top-level windows are never reparented, decorated or
# placed as on users' desktops: the GUI tests (Tests/gui), e.g. floating the Curve Editor
# (#536), would test a situation no user has.
# Usage: with-window-manager.sh command [args...]; exits with the command's status.
set -u
if [ $# -eq 0 ]; then
    echo "usage: with-window-manager.sh command [args...]" >&2
    exit 2
fi
: "${DISPLAY:?DISPLAY is not set (run this under xvfb-run)}"

openbox --sm-disable >/dev/null 2>&1 &
wm=$!
trap 'kill "$wm" 2>/dev/null' EXIT

# Wait (30 s at most) until a window manager owns the screen (EWMH _NET_SUPPORTING_WM_CHECK).
ready=0
for _ in $(seq 60); do
    if xprop -root _NET_SUPPORTING_WM_CHECK 2>/dev/null | grep -q 'window id'; then
        ready=1
        break
    fi
    kill -0 "$wm" 2>/dev/null || break
    sleep 0.5
done
# openbox must be the one: it exits if another window manager already owns the screen
if [ "$ready" != 1 ] || ! kill -0 "$wm" 2>/dev/null; then
    echo "with-window-manager.sh: openbox did not start on $DISPLAY" >&2
    exit 1
fi
echo "with-window-manager.sh: openbox runs on $DISPLAY"

"$@"
