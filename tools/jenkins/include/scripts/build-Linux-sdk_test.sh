#!/bin/bash
# Unit test of functions of build-Linux-sdk.sh: the OpenSSL rebuild records (openssl_changed,
# openssl_record), the licence installation (install_licenses, untar, #2230), on made-up source
# archives, build_step's LAST_STEP (no step after it is built), and the report of download_urls
# (the files fetched from the mirror): run it after changing these functions. It needs no SDK:
# the functions are read from build-Linux-sdk.sh (BASH_UNDER_TEST=/bin/bash runs them with another bash).
# step and dobuild are used by the functions read from build-Linux-sdk.sh
# shellcheck disable=SC2034,SC2329
set -euo pipefail

if [ -z "${SDK_TEST_INNER:-}" ] && [ -n "${BASH_UNDER_TEST:-}" ]; then
    exec env SDK_TEST_INNER=1 "$BASH_UNDER_TEST" "$0" "$@"
fi
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

# the functions under test, and what they use
dobuild() { return 0; }
for f in install_licenses untar download_urls sha256_ok; do
    def="$(sed -n "/^function $f() {/,/^}/p" "$here/build-Linux-sdk.sh")"
    if [ -z "$def" ]; then
        echo "FAIL build-Linux-sdk.sh has no function $f"
        exit 1
    fi
    eval "$def"
done

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"; printf '  expected:\n%s\n  actual:\n%s\n' "$2" "$3"
        failed=1
    fi
}

# openssl_changed and openssl_record (an SDK update rebuilds the OpenSSL users when the OpenSSL
# major version changes), with a pkg-config stand-in that prints $FAKE_OPENSSL
for f in openssl_major openssl_changed openssl_record; do
    eval "$(sed -n "/^function $f()$/,/^}/p" "$here/build-Linux-sdk.sh")"
done
mkdir -p "$tmp/fakebin"
printf '#!/bin/sh\necho "$FAKE_OPENSSL"\n' > "$tmp/fakebin/pkg-config"
chmod +x "$tmp/fakebin/pkg-config"
changed() { if PATH="$tmp/fakebin:$PATH" openssl_changed "$1"; then echo yes; else echo no; fi; }
(
    export SDK_HOME="$tmp/ossl-sdk" FAKE_OPENSSL=3.6.1
    check "openssl: a package without a record is rebuilt" yes "$(changed curl)"
    PATH="$tmp/fakebin:$PATH" openssl_record curl
    check "openssl: the record is the major version" 3 "$(cat "$SDK_HOME/share/natron-sdk/curl.openssl")"
    check "openssl: the same major version is not rebuilt" no "$(changed curl)"
    FAKE_OPENSSL=4.1.1
    check "openssl: another major version is rebuilt" yes "$(changed curl)"
    PATH="$tmp/fakebin:$PATH" openssl_record curl
    check "openssl: after its rebuild, it is not rebuilt again" no "$(changed curl)"
    check "openssl: each package has its own record" yes "$(changed qt6)"
    exit "$failed"
) || failed=1

# the files under $SDK_HOME/share/licenses, with the contents of the regular ones
licenses() {
    (cd "$SDK_HOME/share/licenses" && find . -mindepth 1 | LC_ALL=C sort | while read -r f; do
        if [ -f "$f" ]; then echo "$f: $(cat "$f")"; else echo "$f"; fi
    done)
}

export SDK_HOME="$tmp/sdk"
src="$tmp/src"
mkdir -p "$src" "$tmp/build"

# a library with the usual licence files, a lowercase one, a symbolic link and a LICENSES
# directory; files that are not licences
mkdir -p "$src/liba-1.0/docs" "$src/liba-1.0/LICENSES"
echo GPL > "$src/liba-1.0/COPYING"
echo LGPL > "$src/liba-1.0/COPYING.LESSER"
echo patents > "$src/liba-1.0/PATENTS"
echo notice > "$src/liba-1.0/notice.txt"
echo mit > "$src/liba-1.0/docs/mit.txt"
ln -s docs/mit.txt "$src/liba-1.0/LICENSE.md"
echo bsd > "$src/liba-1.0/LICENSES/BSD-3-Clause.txt"
echo readme > "$src/liba-1.0/README"
echo nested > "$src/liba-1.0/docs/COPYING" # not at the top
(cd "$src" && tar -cJf liba-1.0.tar.xz liba-1.0)
# a second archive of the same step, and one without a licence
mkdir -p "$src/helper-2.0" "$src/nolicence-1.0"
echo zlib > "$src/helper-2.0/LICENCE"
echo readme > "$src/nolicence-1.0/README"
(cd "$src" && tar -czf helper-2.0.tar.gz helper-2.0 && tar -czf nolicence-1.0.tar.gz nolicence-1.0)

cd "$tmp/build"
step=liba
untar "$src/liba-1.0.tar.xz" > /dev/null
check "the licences of a step" "./liba
./liba/COPYING: GPL
./liba/COPYING.LESSER: LGPL
./liba/LICENSE.md: mit
./liba/LICENSES
./liba/LICENSES/BSD-3-Clause.txt: bsd
./liba/PATENTS: patents
./liba/notice.txt: notice" "$(licenses)"
check "the archive is extracted" "readme" "$(cat liba-1.0/README)"
check "a symbolic link is copied as a file" no "$([ -h "$SDK_HOME/share/licenses/liba/LICENSE.md" ] && echo yes || echo no)"

untar "$src/helper-2.0.tar.gz" > /dev/null
check "a second archive of the step" "./liba/helper-2.0
./liba/helper-2.0/LICENCE: zlib" "$(licenses | grep helper)"

step=nolicence
out=$(untar "$src/nolicence-1.0.tar.gz")
check "a step without a licence warns" "*** extracting $src/nolicence-1.0.tar.gz
Warning: nolicence: no licence file at the top of nolicence-1.0" "$out"
check "a step without a licence has no directory" "" "$(licenses | grep nolicence || true)"

# a dangling symbolic link: a warning, and the other licence files are still installed
mkdir -p "$src/dangling-1.0"
ln -s missing.txt "$src/dangling-1.0/LICENSE"
echo bsd > "$src/dangling-1.0/COPYING"
(cd "$src" && tar -czf dangling-1.0.tar.gz dangling-1.0)
step=dangling
out=$(untar "$src/dangling-1.0.tar.gz" 2> /dev/null)
check "a dangling licence link warns" "Warning: dangling: cannot copy dangling-1.0/LICENSE" "$(echo "$out" | grep Warning)"
check "a dangling licence link doesn't stop the others" "./dangling/COPYING: bsd" "$(licenses | grep '^./dangling/')"

# a rebuilt step replaces its licences (the directories already extracted are not looked at again)
rm -rf liba-1.0 helper-2.0
echo GPL3 > "$src/liba-1.0/COPYING"
rm "$src/liba-1.0/PATENTS"
(cd "$src" && tar -cJf liba-1.0.tar.xz liba-1.0)
unset licenses_step
step=liba
untar "$src/liba-1.0.tar.xz" > /dev/null
check "a rebuilt step replaces its licences" "./liba/COPYING: GPL3
./liba/COPYING.LESSER: LGPL" "$(licenses | grep '^./liba/COPYING')"
check "a rebuilt step drops its old files" "" "$(licenses | grep -e PATENTS -e helper || true)"

# build_step with LAST_STEP: each step calls it twice (download_step, then its build condition);
# the steps up to LAST_STEP are built, and no step after it, not even on its second call
eval "$(sed -n "/^function build_step ()$/,/^}/p" "$here/build-Linux-sdk.sh")"
(
    unset GEN_DOCKERFILE LIST_STEPS
    LAST_STEP=b prevstep="" reachedstep=0 builtstep=""
    out=""
    for step in a b c d; do
        for call in 1 2; do
            if build_step; then out="$out $step$call:yes"; else out="$out $step$call:no"; fi
        done
    done
    check "LAST_STEP=b builds a and b, not c or d" " a1:yes a2:yes b1:yes b2:yes c1:no c2:no d1:no d2:no" "$out"
    exit "$failed"
) || failed=1

# download_urls: a file fetched from the mirror after its master site failed is listed (for the
# report at the end of the build); a file with no URL (one that Natron makes, whose only site is
# the mirror) is fetched from the mirror and not listed. fetch_checked is a stand-in: only the
# mirror answers.
(
    unset DOWNLOAD SOURCES_LIST
    SRC_PATH="$tmp/dl" THIRD_PARTY_SRC_URL="https://mirror.invalid"
    mkdir -p "$SRC_PATH"
    fetch_checked() {
        case "$1" in
            https://mirror.invalid/*) echo "${1##*/}" > "$2" ;;
            *) return 1 ;;
        esac
    }
    sha() { echo "$1" | { sha256sum 2> /dev/null || shasum -a 256; } | cut -d' ' -f1; }
    mirrordists=() mirrordistsurls=()
    download_urls up-1.0.tar.gz "$(sha up-1.0.tar.gz)" "https://upstream.invalid/up-1.0.tar.gz" > /dev/null
    download_urls natron-made-1.0.tar.xz "$(sha natron-made-1.0.tar.xz)" > /dev/null
    check "download_urls: both files fetched" "natron-made-1.0.tar.xz
up-1.0.tar.gz" "$(ls "$SRC_PATH")"
    check "download_urls: only the file whose master site failed is listed" \
        "up-1.0.tar.gz https://upstream.invalid/up-1.0.tar.gz" "${mirrordists[*]} ${mirrordistsurls[*]}"
    exit "$failed"
) || failed=1

exit "$failed"
