#!/bin/bash
# Unit test of check-plugin-bundles.sh, on made-up plug-in directories of the macOS, Linux and
# Windows packages: run it after changing check-plugin-bundles.sh (BASH_UNDER_TEST=/bin/bash runs
# it with another bash, e.g. macOS' bash 3.2).
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/check-plugin-bundles.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

run() { "${BASH_UNDER_TEST:-bash}" "$script" "$@"; }

# check NAME EXPECTED_STATUS EXPECTED_OUTPUT_ERE ARGS...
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

# plugins DIR ARCH BUNDLE...: an OFX plug-in directory with these bundles, built for ARCH
plugins() {
    local dir="$tmp/$1" arch="$2" b
    shift 2
    rm -rf "$dir"
    mkdir -p "$dir"
    for b in "$@"; do
        mkdir -p "$dir/$b.ofx.bundle/Contents/$arch" "$dir/$b.ofx.bundle/Contents/Resources"
        touch "$dir/$b.ofx.bundle/Contents/$arch/$b.ofx"
    done
}

# openfx-gmic's bundle has G'MIC's major version in its name (GMIC4.ofx.bundle, #2671)
ALL=(IO Misc CImg Shadertoy Arena GMIC4)
plugins macos MacOS "${ALL[@]}"
plugins linux Linux-x86-64 "${ALL[@]}"
plugins windows Win64 "${ALL[@]}" ArenaCL
check "a complete macOS package" 0 "^Info: the package has the ${ALL[*]} plug-in bundles$" "$tmp/macos"
check "a complete Linux package" 0 "^Info:" "$tmp/linux"
check "a complete Windows package, with an extra bundle" 0 "^Info:" "$tmp/windows"

for b in "${ALL[@]}"; do
    rm -rf "$tmp/linux/$b.ofx.bundle"
    b_re="$b"
    [ "$b" != GMIC4 ] || b_re='GMIC[*]' # (the pattern of check-plugin-bundles.sh)
    check "a package without $b" 1 "^Error: the package has no $b_re\.ofx\.bundle" "$tmp/linux"
    plugins linux Linux-x86-64 "${ALL[@]}"
done
plugins linux Linux-x86-64 IO Misc CImg Shadertoy Arena GMIC5
check "another G'MIC major" 0 "^Info: the package has the IO Misc CImg Shadertoy Arena GMIC5 plug-in bundles$" "$tmp/linux"
plugins linux Linux-x86-64 IO Misc CImg Shadertoy Arena GMIC
check "openfx-gmic before the rename (GMIC.ofx.bundle)" 0 "^Info: the package has the IO Misc CImg Shadertoy Arena GMIC plug-in bundles$" "$tmp/linux"
plugins linux Linux-x86-64 "${ALL[@]}" GMIC
check "an old GMIC.ofx.bundle next to GMIC4.ofx.bundle" 1 "^Error: the package has more than one GMIC\*\.ofx\.bundle .*: (GMIC\.ofx\.bundle GMIC4|GMIC4\.ofx\.bundle GMIC)\.ofx\.bundle$" "$tmp/linux"
plugins linux Linux-x86-64 "${ALL[@]}"
rm "$tmp/linux/GMIC4.ofx.bundle/Contents/Linux-x86-64/GMIC4.ofx"
touch "$tmp/linux/GMIC4.ofx.bundle/Contents/Linux-x86-64/GMIC.ofx"
check "a G'MIC bundle whose binary has another name" 1 "^Error: .*/GMIC4\.ofx\.bundle has no Contents/<arch>/GMIC4\.ofx" "$tmp/linux"
plugins linux Linux-x86-64 "${ALL[@]}"
rm -rf "$tmp/linux/Arena.ofx.bundle" "$tmp/linux/GMIC4.ofx.bundle"
out=$(run "$tmp/linux" 2>&1 || true)
if [ "$(echo "$out" | grep -c '^Error:')" = 2 ]; then
    echo "PASS every missing bundle is reported"
else
    echo "FAIL every missing bundle is reported:"; echo "$out"; failed=1
fi

plugins macos MacOS "${ALL[@]}"
rm "$tmp/macos/IO.ofx.bundle/Contents/MacOS/IO.ofx"
check "a bundle without its binary" 1 "^Error: .*/IO\.ofx\.bundle has no Contents/<arch>/IO\.ofx" "$tmp/macos"

check "no directory" 1 "^Usage:"
check "not a directory" 1 "^Usage:" "$tmp/nodir"

exit "$failed"
