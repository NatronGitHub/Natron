#!/bin/bash
# Unit test of download_test_data.sh with a fake wget and a fake curl (no network): the URLs that it
# fetches for each command and platform, the unpacked trees, wget preferred to curl, and a non-zero
# exit when a download fails, the destination of "ocio" exists, or the arguments are wrong.
# BASH_UNDER_TEST=/bin/bash runs the script under another bash (macOS's 3.2 in ci.yml's macOS job).
# Run it after changing download_test_data.sh: .github/workflows/download_test_data_test.sh
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/download_test_data.sh
bash_under_test=${BASH_UNDER_TEST:-$BASH}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

# the archives that the fakes serve, by the last component of the URL (the zip files made with Python:
# not every Linux host has zip)
mkdir -p "$tmp/served" "$tmp/src/OpenColorIO-Configs-Natron-v2.6/blender"
echo config > "$tmp/src/OpenColorIO-Configs-Natron-v2.6/blender/config.ocio"
tar czf "$tmp/served/Natron-v2.6.tar.gz" -C "$tmp/src" OpenColorIO-Configs-Natron-v2.6
for b in openfx-io-build-ubuntu_24-testing openfx-misc-build-rocky9-testing \
    openfx-io-build-windows_ucrt64-testing openfx-misc-build-windows_ucrt64-testing \
    openfx-io-build-macos_arm64-testing; do
    mkdir -p "$tmp/src/$b/$b.ofx.bundle"
    echo "$b" > "$tmp/src/$b/$b.ofx.bundle/Info.plist"
    (cd "$tmp/src/$b" && python3 -m zipfile -c "$tmp/served/$b.zip" "$b.ofx.bundle")
done

# a PATH with the tools that the script needs, and fakes that log the URL and serve the file (or fail
# for a URL that contains FAIL_ON)
mkdir -p "$tmp/bin" "$tmp/bin-curl"
for t in bash mkdir mktemp mv rm cp tar gzip unzip; do
    ln -s "$(command -v "$t")" "$tmp/bin/$t"
    ln -s "$(command -v "$t")" "$tmp/bin-curl/$t"
done
fake() {  # fake NAME OUTPUT_OPTION
    cat > "$tmp/$1" <<EOF
#!/bin/bash
out= url=
while [ \$# -gt 0 ]; do
    case \$1 in $2) out=\$2; shift ;; -*) ;; *) url=\$1 ;; esac
    shift
done
echo "$1 \$url" >> "$tmp/log"
case \$url in *"\${FAIL_ON:-NEVER}"*) exit 8 ;; esac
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
check "ocio" "$tmp/bin" 0 ocio 2.6 OpenColorIO-Configs
expect_log "ocio: the tag's archive, with wget" "wget $gh/OpenColorIO-Configs/archive/Natron-v2.6.tar.gz"
expect_file "ocio: unpacked into the directory" OpenColorIO-Configs/blender/config.ocio config

check "ocio with curl" "$tmp/bin-curl" 0 ocio 2.6 OpenColorIO-Configs
expect_log "ocio: curl without wget" "curl $gh/OpenColorIO-Configs/archive/Natron-v2.6.tar.gz"
expect_file "ocio with curl: unpacked" OpenColorIO-Configs/blender/config.ocio config

mkdir -p "$tmp/existing"
check "ocio: the directory exists" "$tmp/bin" 1 ocio 2.6 "$tmp/existing"
FAIL_ON=Natron-v2.6 check "ocio: a failed download" "$tmp/bin" 8 ocio 2.6 OpenColorIO-Configs
if grep -q "could not download $gh/OpenColorIO-Configs/archive/Natron-v2.6.tar.gz (status 8)" "$tmp/out"; then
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
expect_log "plugins macos_arm64: openfx-io only" \
    "curl $gh/openfx-io/releases/download/natron_testing/openfx-io-build-macos_arm64-testing.zip"
expect_file "plugins macos_arm64: openfx-io" Plugins/openfx-io-build-macos_arm64-testing.ofx.bundle/Info.plist openfx-io-build-macos_arm64-testing

check "plugins: an unknown platform" "$tmp/bin" 2 plugins freebsd Plugins
check "an unknown command" "$tmp/bin" 2 sdk 2.6 x
check "too few arguments" "$tmp/bin" 2 ocio 2.6

exit "$failed"
