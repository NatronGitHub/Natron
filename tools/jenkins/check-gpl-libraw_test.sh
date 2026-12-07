#!/bin/bash
# Unit test of check-gpl-libraw.sh, on made-up package trees: run it after changing
# check-gpl-libraw.sh (BASH_UNDER_TEST=/bin/bash runs it with another bash, e.g. macOS' bash 3.2).
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/check-gpl-libraw.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

run() { "${BASH_UNDER_TEST:-bash}" "$script" "$@"; }

# check NAME EXPECTED_STATUS EXPECTED_OUTPUT_ERE DIR
check() {
    local name="$1" status="$2" re="$3" out s=0
    shift 3
    out=$(run "$@" 2>&1) || s=$?
    if [ "$s" = "$status" ] && echo "$out" | grep -q -E "$re"; then
        echo "PASS $name"
    else
        echo "FAIL $name: exit status $s (expected $status), output:"; echo "$out"
        failed=1
    fi
}

# lib PATH SYMBOL...: a made-up library that contains these symbol names
lib() {
    local f="$tmp/$1"
    shift
    mkdir -p "$(dirname "$f")"
    printf '\177ELF%s\0' "$@" > "$f"
}

lib mac/Natron.app/Contents/Plugins/OFX/Natron/IO.ofx.bundle/Contents/Libraries/libraw_r.24.dylib _ZN6LibRaw15vcd_interpolateEi _ZN6LibRaw14amaze_demosaicEv
ln -s libraw_r.24.dylib "$tmp/mac/Natron.app/Contents/Plugins/OFX/Natron/IO.ofx.bundle/Contents/Libraries/libraw_r.dylib"
check "a macOS bundle with both packs" 0 "^Info:" "$tmp/mac"

lib linux/lib/libraw_r.so.24 vcd_interpolate amaze_demosaic
lib linux/lib/libraw_r.la nothing
check "a Linux tree with both packs (a .la is ignored)" 0 "^Info:" "$tmp/linux"

lib win/bin/libraw_r-24.dll vcd_interpolate
check "a Windows tree without the GPL3 pack" 1 "libraw_r-24\.dll has no amaze_demosaic: LibRaw without the GPL3 demosaic pack" "$tmp/win"

lib lgpl/lib/libraw_r.so.24 dcb_demosaic
out=$(run "$tmp/lgpl" 2>&1 || true)
if [ "$(echo "$out" | grep -c '^Error:')" = 2 ]; then
    echo "PASS a LibRaw without any pack: both packs are reported"
else
    echo "FAIL a LibRaw without any pack: both packs are reported:"; echo "$out"; failed=1
fi

mkdir -p "$tmp/none/lib"
check "a tree without LibRaw" 1 "bundles no LibRaw" "$tmp/none"
check "no argument" 1 "^Usage:"

exit "$failed"
