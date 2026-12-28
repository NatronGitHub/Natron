#!/bin/bash
# shellcheck disable=SC2329,SC2034 # (port: the fake that the functions under test call; MP_PLATFORM: read by them)
# Unit test of provision.sh's helpers that need no MacPorts (a fake port function stands in for it):
# mp_args (MP_PLATFORM after each port name of an install, upgrade or archivefetch),
# outdated_ports (the outdated ports by version, not by platform) and registry_platform_check
# (every port registered for MP_PLATFORM), no_unwanted_ports (the ports the SDK must not have),
# exclusive_ports (the ports that only some roots need), and osmesa_from_archive (osmesa-install's archive, checked
# against its SHA-256, into /opt/osmesa and /opt/llvm; here into a temporary directory, with fakes
# for curl, sudo and osmesa_ok). provision.sh only runs in a tart VM or on a GitHub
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

MP_PORT_OPTIONS=()
MP_PLATFORM=(os.major=23 os.version=23.6.0)
o="os.major=23 os.version=23.6.0"
check "mp_args: after the port, before its variants" "install cairo $o -x11" "$(args install cairo -x11)"
check "mp_args: after each port" "install libjpeg-turbo $o libpng $o" "$(args install libjpeg-turbo libpng)"
check "mp_args: flags before and after the action" "-n -s upgrade --force libpng $o" "$(args -n -s upgrade --force libpng)"
check "mp_args: pseudo-ports take them too" "archivefetch glib2 $o -x11 rdepof:glib2 $o" "$(args archivefetch glib2 -x11 rdepof:glib2)"
check "mp_args: not after a version or an option" "install p $o @1.0_0 configure.x=y" "$(args install p @1.0_0 configure.x=y)"
check "mp_args: other actions unchanged" "-f uninstall p @1.0_0" "$(args -f uninstall p @1.0_0)"
check "mp_args: installed unchanged" "-q installed p" "$(args -q installed p)"
MP_PORT_OPTIONS=("poppler legacysupport.use_mp_libcxx=no legacysupport.use_mp_libcxx_headers=no" "ImageMagick7 configure.compiler=macports-clang-18")
check "mp_args: MP_PORT_OPTIONS after its port only" "install poppler $o legacysupport.use_mp_libcxx=no legacysupport.use_mp_libcxx_headers=no -boost rdepof:poppler $o libzip $o" "$(args install poppler -boost rdepof:poppler libzip)"
check "mp_args: MP_PORT_OPTIONS of each port" "-n upgrade --force ImageMagick7 $o configure.compiler=macports-clang-18 +natron poppler $o legacysupport.use_mp_libcxx=no legacysupport.use_mp_libcxx_headers=no" "$(args -n upgrade --force ImageMagick7 +natron poppler)"
check "mp_args: MP_PORT_OPTIONS not for a port whose name only starts the same" "install ImageMagick $o" "$(args install ImageMagick)"
MP_PLATFORM=()
check "mp_args: no MP_PLATFORM, unchanged" "install cairo -x11" "$(args install cairo -x11)"
check "mp_args: no MP_PLATFORM, no MP_PORT_OPTIONS" "install poppler -boost" "$(args install poppler -boost)"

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

# no_unwanted_ports (with provision.sh's gcc_ports_re), on the "port -q installed" names
eval "$(grep '^gcc_ports_re=' "$src")"
body=$(sed -n "/^no_unwanted_ports() {/,/^}/p" "$src"); [ -n "$body" ] || { echo "FAIL no_unwanted_ports: not found in $src"; exit 1; }
eval "$body"
installed=""
port() { for p in $installed; do echo "  $p @1_0 (active)"; done; }
for p in gcc14 py311-numpy qt5-qtwebengine qt5-qtsvg qt5-qtimageformats giflib5 zstdConfig.cmake fftw-3 boost188 gpgmepp gpgme libassuan libgpg-error gnupg2 nss nspr; do
    installed="poppler boost191 $p"; rc=0; out=$(no_unwanted_ports 2>&1) || rc=$?
    check "no_unwanted_ports: $p fails" "1 $p" "$rc $(sed -n 's/.*are installed: \([^ ]*\) .*/\1/p' <<< "$out")"
done
installed="poppler boost191 libgcrypt nss-pem gnupg qt5-qtbase qt6-qtsvg giflib6"; rc=0; no_unwanted_ports > /dev/null || rc=$?
check "no_unwanted_ports: boost191 and names that only start the same pass" 0 "$rc"

# exclusive_ports, on a fake registry: a -> b -> c (b also needed by the requested r), a's build
# dependency d (also d's dependent x, which is not in the set), e requested
body=$(sed -n "/^exclusive_ports() {/,/^}/p" "$src"); [ -n "$body" ] || { echo "FAIL exclusive_ports: not found in $src"; exit 1; }
eval "$body"
port() {
    case "$2 $3" in
        "installed "*) case $3 in a|b|c|d|e|f) echo "  $3 @1_0 (active)" ;; esac ;;
        "rdeps --no-build") case $4 in a) printf '%s\n' b "  c" f ;; esac ;;
        "info --line") case $5 in a) echo "d, e" ;; esac ;;
        "echo unrequested") printf '%s\n' "b  @1_0" "c  @1_0" "d  @1_0" "f  @1_0" ;;
        "dependents b") printf '%s\n' a ;;
        "dependents c") printf '%s\n' b ;;
        "dependents d") printf '%s\n' a x ;;
        "dependents f") printf '%s\n' a c ;;
        "dependents "*) ;;
    esac
}
check "exclusive_ports: the closure whose dependents are all in the set" "a b c f" "$(exclusive_ports "" a | tr ' ' '\n' | sort | tr '\n' ' ' | sed 's/ $//')"
check "exclusive_ports: EXTRA makes a requested port a candidate" "a b c e f" "$(exclusive_ports "e" a | tr ' ' '\n' | sort | tr '\n' ' ' | sed 's/ $//')"
check "exclusive_ports: nothing for roots that aren't installed" "" "$(exclusive_ports "" z)"
unset -f port

# osmesa_from_archive, with /opt in a temporary directory
t=$(mktemp -d /tmp/provision_test.XXXXXX)
trap 'rm -rf "$t"' EXIT
for f in osmesa_commit osmesa_from_archive; do
    body=$(sed -n "/^$f() {/,/^}/p" "$src" | sed "s|/opt/|$t/opt/|g")
    [ -n "$body" ] || { echo "FAIL $f: not found in $src"; exit 1; }
    eval "$body"
done
OSMESA_STAMP=$t/opt/osmesa/osmesa-install-commit
OSMESA_SRC=$t/no-checkout
# (not empty: bash 3.2, macOS's /bin/bash, takes "${CURL_RETRY[@]}" of an empty array for an unbound
# variable under set -u; the fake curl below ignores its options)
CURL_RETRY=(--retry 0)
macos_target=14.0 osmesa_version=25.0.7 osmesa_llvm_version=19.1.7
NATRON_OSMESA_INSTALL_TAG=osmesa-test-r1
NATRON_OSMESA_INSTALL_COMMIT=0123456789abcdef
name=osmesa-install-$NATRON_OSMESA_INSTALL_TAG-macos14-$(uname -m)
mkdir -p "$t/a/$name/osmesa/lib/pkgconfig" "$t/a/$name/llvm/bin" "$t/a/$name/licenses"
echo lib > "$t/a/$name/osmesa/lib/libMangledOSMesa32.a"
echo config > "$t/a/$name/llvm/bin/llvm-config"
echo "-lMangledOSMesa32" > "$t/a/$name/link-flags.txt"
echo readme > "$t/a/$name/README.txt"
echo mesa > "$t/a/$name/licenses/mesa.txt"
tar -C "$t/a" -cJf "$t/$name.tar.xz" "$name"
good=$(shasum -a 256 "$t/$name.tar.xz" | cut -d' ' -f1)
NATRON_OSMESA_ARCHIVE_SHA256_ARM64=$good NATRON_OSMESA_ARCHIVE_SHA256_X86_64=$good
sudo() { "$@"; }
id() { if [ "${1:-}" = -un ]; then command id -un; else command id "$@"; fi; }
chown() { :; }
curl() { # curl ... -o FILE URL
    echo "${*: -1}" > "$t/url"; [ "${fail_download:-0}" = 0 ] && cp "$t/$name.tar.xz" "${*: -2:1}"
}
osmesa_ok() { [ -f "$t/opt/osmesa/lib/libMangledOSMesa32.a" ] && [ -f "$t/opt/llvm/bin/llvm-config" ]; }
rc=0; osmesa_from_archive > /dev/null || rc=$?
check "osmesa_from_archive: installed" "0 https://github.com/devernay/osmesa-install/releases/download/osmesa-test-r1/$name.tar.xz" "$rc $(cat "$t/url")"
check "osmesa_from_archive: layout" "$t/opt/llvm/bin/llvm-config
$t/opt/osmesa/README.txt
$t/opt/osmesa/lib/libMangledOSMesa32.a
$t/opt/osmesa/licenses/mesa.txt
$t/opt/osmesa/link-flags.txt
$t/opt/osmesa/osmesa-install-commit" "$(find "$t/opt" -type f | LC_ALL=C sort)"
check "osmesa_from_archive: stamp" "$NATRON_OSMESA_INSTALL_COMMIT" "$(cat "$OSMESA_STAMP")"
NATRON_OSMESA_ARCHIVE_SHA256_ARM64=0000 NATRON_OSMESA_ARCHIVE_SHA256_X86_64=0000
rc=0; osmesa_from_archive > /dev/null || rc=$?
check "osmesa_from_archive: a wrong SHA-256 fails, /opt untouched" "1 $NATRON_OSMESA_INSTALL_COMMIT" "$rc $(cat "$OSMESA_STAMP")"
NATRON_OSMESA_ARCHIVE_SHA256_ARM64=$good NATRON_OSMESA_ARCHIVE_SHA256_X86_64=$good
fail_download=1
rc=0; osmesa_from_archive > /dev/null || rc=$?
check "osmesa_from_archive: a failed download fails" 1 "$rc"
fail_download=0
mkdir -p "$OSMESA_SRC"; echo fedcba9876543210 > "$OSMESA_SRC/.osmesa-install-commit"
rc=0; out=$(osmesa_from_archive) || rc=$?
check "osmesa_from_archive: another osmesa-install checkout builds" "1 yes" "$rc $(grep -q 'is not the commit' <<< "$out" && echo yes)"
unset -f sudo id chown curl osmesa_ok

exit "$failed"
