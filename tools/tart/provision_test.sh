#!/bin/bash
# shellcheck disable=SC2329,SC2034 # (port: the fake that the functions under test call; MP_PLATFORM: read by them)
# Unit test of provision.sh's helpers that need no MacPorts (a fake port function stands in for it):
# mp_args (MP_PLATFORM after each port name of an install, upgrade or archivefetch),
# outdated_ports (the outdated ports by version, not by platform) and registry_platform_check
# (every port registered for MP_PLATFORM). provision.sh only runs in a tart VM or on a GitHub
# runner, so the functions are read out of it. Run it after changing them:
# tools/tart/provision_test.sh
set -euo pipefail

src=$(cd "$(dirname "$0")" && pwd)/provision.sh
failed=0

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"; printf '  expected:\n%s\n  actual:\n%s\n' "$2" "$3"
        failed=1
    fi
}

# the functions under test, as provision.sh defines them
for f in mp_args outdated_ports registry_platform_check; do
    body=$(sed -n "/^$f() {/,/^}/p" "$src")
    [ -n "$body" ] || { echo "FAIL $f: not found in $src"; exit 1; }
    eval "$body"
done
args() { mp_args "$@"; echo "${MP_ARGS[*]}"; }

MP_PLATFORM=(os.major=23 os.version=23.6.0)
o="os.major=23 os.version=23.6.0"
check "mp_args: after the port, before its variants" "install cairo $o -x11" "$(args install cairo -x11)"
check "mp_args: after each port" "install libjpeg-turbo $o libpng $o" "$(args install libjpeg-turbo libpng)"
check "mp_args: flags before and after the action" "-n -s upgrade --force libpng $o" "$(args -n -s upgrade --force libpng)"
check "mp_args: pseudo-ports take them too" "archivefetch glib2 $o -x11 rdepof:glib2 $o" "$(args archivefetch glib2 -x11 rdepof:glib2)"
check "mp_args: not after a version or an option" "install p $o @1.0_0 configure.x=y" "$(args install p @1.0_0 configure.x=y)"
check "mp_args: other actions unchanged" "-f uninstall p @1.0_0" "$(args -f uninstall p @1.0_0)"
check "mp_args: installed unchanged" "-q installed p" "$(args -q installed p)"
MP_PLATFORM=()
check "mp_args: no MP_PLATFORM, unchanged" "install cairo -x11" "$(args install cairo -x11)"

# port.tcl's outdated lines ("%-30s %-24s %1s")
port() {
    printf '%-30s %-24s %1s\n' tiff "4.7.2_0 < 4.7.2_0 (platform darwin 23 != darwin 24)" "" \
        curl "8.24.0_0 < 8.24.0_1" "" \
        rust "1.101.0_0 < 1.102.0_0" ""
}
check "outdated_ports: by version only" "curl
rust" "$(outdated_ports)"

port() {
    printf '%s\n' "  tiff @4.7.2_0 (active) requested_variants='' platform='darwin 23' archs='arm64'" \
        "  py311-six @1.17.0_0 (active) platform='darwin any' archs='noarch'" \
        "  rust @1.101.0_0 (active) platform='darwin 24' archs='arm64'"
}
MP_PLATFORM=(os.major=23 os.version=23.6.0)
rc=0; out=$(registry_platform_check 2>&1) || rc=$?
check "registry_platform_check: a port of another platform fails" "1 rust" "$rc $(sed -n 's/.*: //p' <<< "$out" | tr -d ' ')"
port() { printf '%s\n' "  tiff @4.7.2_0 (active) platform='darwin 23' archs='arm64'" "  six @1 (active) platform='darwin any'"; }
rc=0; registry_platform_check > /dev/null || rc=$?
check "registry_platform_check: darwin 23 and any pass" 0 "$rc"
port() { printf '%s\n' "  rust @1.101.0_0 (active) platform='darwin 24' archs='arm64'"; }
MP_PLATFORM=()
rc=0; registry_platform_check > /dev/null || rc=$?
check "registry_platform_check: nothing to check without MP_PLATFORM" 0 "$rc"
unset -f port

exit "$failed"
