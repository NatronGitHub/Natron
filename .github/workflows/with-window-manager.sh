#!/bin/bash
# Run a command under a window manager (openbox) on $DISPLAY, inside xvfb-run in CI.
# A bare Xvfb has no window manager, so top-level windows are never reparented, decorated or
# placed as on users' desktops: the GUI tests (Tests/gui), e.g. floating the Curve Editor
# (#536), would test a situation no user has.
# Usage: with-window-manager.sh command [args...]; exits with the command's status.
# Test: .github/workflows/with-window-manager_test.sh
set -u
if [ $# -eq 0 ]; then
    echo "usage: with-window-manager.sh command [args...]" >&2
    exit 2
fi
: "${DISPLAY:?DISPLAY is not set (run this under xvfb-run)}"

tmp=$(mktemp -d)
spy='' wm=''
stop() {
    [ -z "$wm" ] || kill "$wm" 2>/dev/null
    [ -z "$spy" ] || kill "$spy" 2>/dev/null
    spy='' wm=''
}
trap 'stop; rm -rf "$tmp"' EXIT

# Xvfb resets itself when its last client disconnects (unless it runs with -noreset, which
# xvfb-run doesn't pass), and a client that connects meanwhile fails: openbox, started while a
# short-lived xprop disconnected, then exited at once ("Failed to open the display"), in about
# 1 run in 200 in an ubuntu:24.04 container, and in none with -noreset. So one xprop stays connected from the
# start (-spy) and keeps the server from resetting, and openbox is started again (3 attempts) if
# it still exits before it owns the screen.
# owned: whether a window manager owns the screen (EWMH _NET_SUPPORTING_WM_CHECK)
owned() {
    xprop -root _NET_SUPPORTING_WM_CHECK 2>/dev/null | grep -q 'window id'
}
ready=0
for attempt in 1 2 3; do
    [ "$attempt" = 1 ] || sleep 1
    xprop -root -spy _NET_SUPPORTING_WM_CHECK >"$tmp/spy" 2>&1 &
    spy=$!
    # connected once it has printed the property, its value or "no such atom" (10 s at most); an
    # xprop that the display refuses writes its error to the same file before it exits, so
    # anything else in it doesn't count
    for _ in $(seq 20); do
        grep -q '^_NET_SUPPORTING_WM_CHECK' "$tmp/spy" 2>/dev/null && break
        kill -0 "$spy" 2>/dev/null || break
        sleep 0.5
    done
    if grep -q '^_NET_SUPPORTING_WM_CHECK' "$tmp/spy" 2>/dev/null && kill -0 "$spy" 2>/dev/null; then
        # openbox must be the one (it exits if another window manager already owns the screen)
        if owned; then
            echo "with-window-manager.sh: another window manager already runs on $DISPLAY" >&2
            exit 1
        fi
        openbox --sm-disable >"$tmp/openbox" 2>&1 &
        wm=$!
        # wait (30 s at most) until it owns the screen
        for _ in $(seq 60); do
            owned && break
            kill -0 "$wm" 2>/dev/null || break
            sleep 0.5
        done
        if owned && kill -0 "$wm" 2>/dev/null; then
            ready=1
            break
        fi
    fi
    echo "with-window-manager.sh: openbox did not start on $DISPLAY (attempt $attempt):" >&2
    cat "$tmp/spy" "$tmp/openbox" 2>/dev/null | sed 's/^/  /' >&2
    stop
    rm -f "$tmp/spy" "$tmp/openbox"
done
if [ "$ready" != 1 ]; then
    echo "with-window-manager.sh: openbox did not start on $DISPLAY" >&2
    exit 1
fi
echo "with-window-manager.sh: openbox runs on $DISPLAY"

"$@"
