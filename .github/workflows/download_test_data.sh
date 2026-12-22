#!/bin/bash
# Downloads the test data of the workflows that run Natron's tests (ci.yml, tsan.yml, render_soak.yml,
# windows_arm64.yml), so that their URLs and bundle names are in one place:
#
#   download_test_data.sh ocio VERSION DIR
#     NatronGitHub/OpenColorIO-Configs at its tag Natron-vVERSION, unpacked into DIR (which must not
#     exist), e.g. "ocio 2.6 OpenColorIO-Configs"
#   download_test_data.sh plugins PLATFORM DIR
#     the OFX plug-in bundles of openfx-io and openfx-misc from their natron_testing pre-releases,
#     unzipped into DIR (created if needed), for PLATFORM:
#     - linux: openfx-io's ubuntu_24 bundle, openfx-misc's rocky9 one (openfx-misc no longer updates
#       its ubuntu_24 bundle);
#     - windows: the windows_ucrt64 bundles of both;
#     - macos_arm64: openfx-io's macos_arm64 bundle only (macOS 14 and later, arm64, its libraries inside
#       IO.ofx.bundle): openfx-misc's is not downloaded, so the tests that need it skip there.
#     Misc, CImg and Shadertoy (in openfx-misc's bundle) are needed by the RotoPaint, Tracker, Shuffle,
#     Merge... tests; openfx-misc's Linux and Windows Shadertoy is built with OSMesa, as in the packages,
#     so it also renders without OpenGL (ShadertoyOSMesaTest.*).
#     No checksum is checked (openfx-misc publishes none): curl -f and wget fail on an HTTP error, and
#     unzip on a truncated or corrupt archive (its CRCs).
#
# With wget where there is one (Linux, MSYS2), else curl (macOS), both retrying. Exits non-zero on any
# failure. Runs under bash 3.2 (macOS). Test: .github/workflows/download_test_data_test.sh
set -euo pipefail

usage() {
    echo "usage: $0 ocio VERSION DIR | plugins linux|windows|macos_arm64 DIR" >&2
    exit 2
}

fetch() {  # fetch URL FILE; on a failure, names the URL and exits with the downloader's status
    local status=0
    if command -v wget > /dev/null; then
        # -nv: one line per file, and the server's error
        wget --tries=10 --waitretry=10 --retry-on-host-error --retry-connrefused -nv -O "$2" "$1" || status=$?
    else
        # (to a file: after a failed partial transfer, a retry would append a second copy to a pipe)
        curl -fsSL --retry 10 --retry-delay 10 --retry-all-errors -o "$2" "$1" || status=$?
    fi
    if [ "$status" != 0 ]; then
        echo "::error::$0: could not download $1 (status $status)" >&2
        exit "$status"
    fi
}

[ $# = 3 ] || usage
case $1 in
ocio)
    version=$2 dir=$3
    [ ! -e "$dir" ] || { echo "$0: $dir already exists" >&2; exit 1; }
    # next to the destination, so that the mv is a rename (on the Windows runners, MSYS2's /tmp is on
    # another drive than the workspace)
    tmp=$(mktemp -d "$dir.tmp.XXXXXX")
    trap 'rm -rf "$tmp"' EXIT
    fetch "https://github.com/NatronGitHub/OpenColorIO-Configs/archive/Natron-v$version.tar.gz" "$tmp/configs.tar.gz"
    tar xzf "$tmp/configs.tar.gz" -C "$tmp"
    mv "$tmp/OpenColorIO-Configs-Natron-v$version" "$dir"
    ;;
plugins)
    case $2 in
    linux) bundles="openfx-io/openfx-io-build-ubuntu_24-testing openfx-misc/openfx-misc-build-rocky9-testing" ;;
    windows) bundles="openfx-io/openfx-io-build-windows_ucrt64-testing openfx-misc/openfx-misc-build-windows_ucrt64-testing" ;;
    macos_arm64) bundles="openfx-io/openfx-io-build-macos_arm64-testing" ;;
    *) usage ;;
    esac
    dir=$3
    mkdir -p "$dir"
    for b in $bundles; do
        zip="$dir/${b#*/}.zip"
        fetch "https://github.com/NatronGitHub/${b%%/*}/releases/download/natron_testing/${b#*/}.zip" "$zip"
        unzip -q -o "$zip" -d "$dir"
        rm "$zip"
    done
    ;;
*)
    usage
    ;;
esac
