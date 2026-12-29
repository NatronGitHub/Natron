#!/bin/bash
# Unit test of download_test_data.sh with a fake wget and a fake curl (no network): the URLs that it
# fetches for each command and platform (the OpenColorIO-Configs version of the source tree), the
# unpacked trees, wget preferred to curl, wget retrying on HTTP 503, the large project's sha256 check
# (with sha256sum, and with shasum -a 256 where there is no sha256sum),
# and a non-zero exit when a download fails, the destination of "ocio" exists, the tree has no
# version, the large project's checksum is wrong, or the arguments are wrong.
# BASH_UNDER_TEST=/bin/bash runs the script under another bash (macOS's 3.2 in ci.yml's macOS job).
# Run it after changing download_test_data.sh: .github/workflows/download_test_data_test.sh
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/download_test_data.sh
# the version that "ocio DIR" takes from this source tree (2.6_r2 on RB-2.6)
# shellcheck source=../../tools/jenkins/release-ref.sh
. "$(dirname "$script")/../../tools/jenkins/release-ref.sh"
tree_ocio=$(natron_ocio_configs_version "" "$(dirname "$script")/../..")
bash_under_test=${BASH_UNDER_TEST:-$BASH}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

# the archives that the fakes serve, by the last component of the URL (the zip files made with Python:
# not every Linux host has zip)
mkdir -p "$tmp/served" "$tmp/src/OpenColorIO-Configs-Natron-v$tree_ocio/blender"
echo "config $tree_ocio" > "$tmp/src/OpenColorIO-Configs-Natron-v$tree_ocio/blender/config.ocio"
tar czf "$tmp/served/Natron-v$tree_ocio.tar.gz" -C "$tmp/src" "OpenColorIO-Configs-Natron-v$tree_ocio"
for b in openfx-io-build-ubuntu_24-testing openfx-misc-build-rocky9-testing \
    openfx-io-build-windows_ucrt64-testing openfx-misc-build-windows_ucrt64-testing \
    openfx-io-build-macos_arm64-testing openfx-misc-build-macos_arm64-testing; do
    mkdir -p "$tmp/src/$b/$b.ofx.bundle"
    echo "$b" > "$tmp/src/$b/$b.ofx.bundle/Info.plist"
    (cd "$tmp/src/$b" && python3 -m zipfile -c "$tmp/served/$b.zip" "$b.ofx.bundle")
done
# the large project: a small text file, whose sha256 is not the pinned one
large_url=https://raw.githubusercontent.com/NatronGitHub/Natron-Tests/cd2f368f5d61166885d61a488d141500cbe98ba1/Spaceship/Spaceship_Natron_23.ntp
echo 'large project' > "$tmp/served/Spaceship_Natron_23.ntp"

# a PATH with the tools that the script needs, and fakes that log the URL and serve the file (or fail
# for a URL that contains FAIL_ON); the fake wget also fails (as a 503 would) unless it is told to
# retry on HTTP 503
mkdir -p "$tmp/bin" "$tmp/bin-curl"
for t in bash mkdir mktemp mv rm cp tar gzip unzip sed head dirname; do
    ln -s "$(command -v "$t")" "$tmp/bin/$t"
    ln -s "$(command -v "$t")" "$tmp/bin-curl/$t"
done
# sha256sum in bin (on a host without it, as older macOS, shasum -a 256 stands in), and shasum
# without sha256sum in bin-curl, so that the curl runs also check the script's shasum fallback (on a
# host without shasum, sha256sum stands in for it)
if command -v sha256sum > /dev/null; then
    ln -s "$(command -v sha256sum)" "$tmp/bin/sha256sum"
else
    printf '#!/bin/sh\nexec %s -a 256 "$@"\n' "$(command -v shasum)" > "$tmp/bin/sha256sum"
    chmod +x "$tmp/bin/sha256sum"
fi
if command -v shasum > /dev/null; then
    ln -s "$(command -v shasum)" "$tmp/bin-curl/shasum"
else
    # shellcheck disable=SC2016 # (the $ are the shim's)
    printf '#!/bin/sh\n[ "$1 $2" = "-a 256" ] || exit 2\nshift 2\nexec %s "$@"\n' "$(command -v sha256sum)" > "$tmp/bin-curl/shasum"
    chmod +x "$tmp/bin-curl/shasum"
fi
fake() {  # fake NAME OUTPUT_OPTION
    cat > "$tmp/$1" <<EOF
#!/bin/bash
out= url=
while [ \$# -gt 0 ]; do
    case \$1 in
    $2) out=\$2; shift ;;
    --retry-on-http-error=*) codes=,\${1#*=}, ;;
    -*) ;;
    *) url=\$1 ;;
    esac
    shift
done
echo "$1 \$url" >> "$tmp/log"
case \$url in *"\${FAIL_ON:-NEVER}"*) exit 8 ;; esac
[ "$1" != wget ] || case \${codes:-} in *,503,*) ;; *) echo "ERROR 503: no retry on HTTP 503" >&2; exit 8 ;; esac
cp "$tmp/served/\${url##*/}" "\$out"
EOF
    chmod +x "$tmp/$1"
}
fake wget -O
fake curl -o
ln -s "$tmp/wget" "$tmp/bin/wget"
ln -s "$tmp/curl" "$tmp/bin/curl"
ln -s "$tmp/curl" "$tmp/bin-curl/curl"

# check NAME PATH EXPECTED_STATUS ARGS...: runs the script in a new directory with that PATH
check() {
    local name=$1 path=$2 expected=$3 status=0
    shift 3
    rm -rf "$tmp/work" "$tmp/log"
    mkdir "$tmp/work"
    : > "$tmp/log"
    (cd "$tmp/work" && PATH=$path "$bash_under_test" "$script" "$@") > "$tmp/out" 2>&1 || status=$?
    if [ "$status" = "$expected" ]; then
        echo "PASS $name"
    else
        echo "FAIL $name (status $status, expected $expected)"
        sed 's/^/  /' "$tmp/out"
        failed=1
    fi
}
expect_log() {  # expect_log NAME LINE...: the fakes were called with exactly these lines
    local name=$1
    shift
    if [ "$(cat "$tmp/log")" = "$(printf '%s\n' "$@")" ]; then
        echo "PASS $name"
    else
        echo "FAIL $name: fetched"
        sed 's/^/  /' "$tmp/log"
        failed=1
    fi
}
expect_file() {  # expect_file NAME FILE CONTENT
    if [ "$(cat "$tmp/work/$2" 2>/dev/null)" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1: $2 missing or not \"$3\""
        failed=1
    fi
}

gh=https://github.com/NatronGitHub
ocio_url=$gh/OpenColorIO-Configs/archive/Natron-v$tree_ocio.tar.gz
check "ocio" "$tmp/bin" 0 ocio OpenColorIO-Configs
expect_log "ocio: the archive of the source tree's tag ($tree_ocio), with wget" "wget $ocio_url"
expect_file "ocio: unpacked into the directory" OpenColorIO-Configs/blender/config.ocio "config $tree_ocio"

check "ocio with curl" "$tmp/bin-curl" 0 ocio OpenColorIO-Configs
expect_log "ocio: curl without wget" "curl $ocio_url"
expect_file "ocio with curl: unpacked" OpenColorIO-Configs/blender/config.ocio "config $tree_ocio"

# a tree without Global/Macros.h (a sparse checkout that left it out): an error, not the 3.0 configs
mkdir -p "$tmp/tree/.github/workflows" "$tmp/tree/tools/jenkins"
cp "$script" "$tmp/tree/.github/workflows/"
cp "$(dirname "$script")/../../tools/jenkins/release-ref.sh" "$tmp/tree/tools/jenkins/"
script_saved=$script script=$tmp/tree/.github/workflows/download_test_data.sh
check "ocio: no Global/Macros.h" "$tmp/bin" 1 ocio OpenColorIO-Configs
expect_log "ocio: nothing fetched without Global/Macros.h"
script=$script_saved

mkdir -p "$tmp/existing"
check "ocio: the directory exists" "$tmp/bin" 1 ocio "$tmp/existing"
FAIL_ON=Natron-v check "ocio: a failed download" "$tmp/bin" 8 ocio OpenColorIO-Configs
if grep -q "could not download $ocio_url (status 8)" "$tmp/out"; then
    echo "PASS ocio: a failed download names its URL"
else
    echo "FAIL ocio: a failed download names its URL"; sed 's/^/  /' "$tmp/out"; failed=1
fi
if ls -d "$tmp/work"/OpenColorIO-Configs* > /dev/null 2>&1; then
    echo "FAIL ocio: a failed download leaves a directory"; ls "$tmp/work"; failed=1
else
    echo "PASS ocio: a failed download leaves no directory"
fi

check "plugins linux" "$tmp/bin" 0 plugins linux Plugins
expect_log "plugins linux: the URLs" \
    "wget $gh/openfx-io/releases/download/natron_testing/openfx-io-build-ubuntu_24-testing.zip" \
    "wget $gh/openfx-misc/releases/download/natron_testing/openfx-misc-build-rocky9-testing.zip"
expect_file "plugins linux: openfx-io" Plugins/openfx-io-build-ubuntu_24-testing.ofx.bundle/Info.plist openfx-io-build-ubuntu_24-testing
expect_file "plugins linux: openfx-misc" Plugins/openfx-misc-build-rocky9-testing.ofx.bundle/Info.plist openfx-misc-build-rocky9-testing
if [ -e "$tmp/work/Plugins/openfx-io-build-ubuntu_24-testing.zip" ]; then
    echo "FAIL plugins linux: the zip files are left"; failed=1
else
    echo "PASS plugins linux: no zip file left"
fi

check "plugins windows, with curl" "$tmp/bin-curl" 0 plugins windows ofx-plugins
expect_log "plugins windows: the URLs" \
    "curl $gh/openfx-io/releases/download/natron_testing/openfx-io-build-windows_ucrt64-testing.zip" \
    "curl $gh/openfx-misc/releases/download/natron_testing/openfx-misc-build-windows_ucrt64-testing.zip"
expect_file "plugins windows: openfx-misc" ofx-plugins/openfx-misc-build-windows_ucrt64-testing.ofx.bundle/Info.plist openfx-misc-build-windows_ucrt64-testing

FAIL_ON=openfx-io check "plugins: a failed download" "$tmp/bin" 8 plugins linux Plugins
expect_log "plugins: nothing after a failed download" \
    "wget $gh/openfx-io/releases/download/natron_testing/openfx-io-build-ubuntu_24-testing.zip"
check "plugins macos_arm64, with curl" "$tmp/bin-curl" 0 plugins macos_arm64 Plugins
expect_log "plugins macos_arm64: the URLs" \
    "curl $gh/openfx-io/releases/download/natron_testing/openfx-io-build-macos_arm64-testing.zip" \
    "curl $gh/openfx-misc/releases/download/natron_testing/openfx-misc-build-macos_arm64-testing.zip"
expect_file "plugins macos_arm64: openfx-io" Plugins/openfx-io-build-macos_arm64-testing.ofx.bundle/Info.plist openfx-io-build-macos_arm64-testing
expect_file "plugins macos_arm64: openfx-misc" Plugins/openfx-misc-build-macos_arm64-testing.ofx.bundle/Info.plist openfx-misc-build-macos_arm64-testing

check "large-project: a wrong checksum" "$tmp/bin" 1 large-project Spaceship_Natron_23.ntp
if grep -q "Spaceship_Natron_23.ntp: sha256 [0-9a-f]\{64\}, expected [0-9a-f]\{64\}" "$tmp/out"; then
    echo "PASS large-project: a wrong checksum is named"
else
    echo "FAIL large-project: a wrong checksum is named"; sed 's/^/  /' "$tmp/out"; failed=1
fi
expect_log "large-project: the pinned URL" "wget $large_url"
check "large-project: a wrong checksum, with shasum" "$tmp/bin-curl" 1 large-project Spaceship_Natron_23.ntp
if [ -e "$tmp/work/Spaceship_Natron_23.ntp" ]; then
    echo "FAIL large-project: a file with a wrong checksum is left"; failed=1
else
    echo "PASS large-project: a file with a wrong checksum is removed"
fi
# a file with the pinned sha256 can't be made: the right checksum is checked with a copy of the script
# whose pinned sha256 is that of the served file
pinned=$(sed -n 's/^ *sha256=\([0-9a-f]\{64\}\)$/\1/p' "$script")
[ -n "$pinned" ] || { echo "FAIL large-project: no pinned sha256 in $script"; failed=1; }
sum=$(PATH=$tmp/bin sha256sum "$tmp/served/Spaceship_Natron_23.ntp")
sed "s/$pinned/${sum%% *}/" "$script" > "$tmp/download_test_data.sh"
script_saved=$script script=$tmp/download_test_data.sh
check "large-project: the right checksum" "$tmp/bin" 0 large-project Spaceship_Natron_23.ntp
expect_file "large-project: the file" Spaceship_Natron_23.ntp 'large project'
check "large-project: the right checksum, with curl and shasum (no sha256sum)" "$tmp/bin-curl" 0 large-project Spaceship_Natron_23.ntp
expect_file "large-project: the file, with shasum" Spaceship_Natron_23.ntp 'large project'
script=$script_saved

check "plugins: an unknown platform" "$tmp/bin" 2 plugins freebsd Plugins
check "an unknown command" "$tmp/bin" 2 sdk 2.6 x
check "too few arguments" "$tmp/bin" 2 ocio
check "too many arguments" "$tmp/bin" 2 ocio a b
check "large-project: no file" "$tmp/bin" 2 large-project

exit "$failed"
