#!/usr/bin/env bash
# Downloads the test data of the workflows that run Natron's tests or the Natron-Tests suites, and of
# the scripts that run them on a package (tools/docker, tools/tart), so that their URLs, bundle names
# and checksums are in one place:
#
#   download_test_data.sh ocio DIR
#     NatronGitHub/OpenColorIO-Configs at its tag Natron-v<version>, unpacked into DIR (which must not
#     exist), e.g. "ocio OpenColorIO-Configs": the version of the source tree that holds this script
#     (natron_ocio_configs_version in tools/jenkins/release-ref.sh, from Global/Macros.h: 2.6_r2 on
#     RB-2.6 and its branches); fails if the tree has no Global/Macros.h with a version.
#   download_test_data.sh plugins PLATFORM DIR
#     the OFX plug-in bundles of openfx-io and openfx-misc from their natron_testing pre-releases,
#     unzipped into DIR (created if needed), for PLATFORM:
#     - linux: openfx-io's ubuntu_24 bundle, openfx-misc's rocky9 one (openfx-misc no longer updates
#       its ubuntu_24 bundle);
#     - windows: the windows_ucrt64 bundles of both;
#     - macos_arm64: the macos_arm64 bundles of both (macOS 14 and later, arm64; openfx-io's libraries
#       are inside IO.ofx.bundle, openfx-misc's bundles need only the system's). openfx-misc refreshes
#       its macOS testing bundle weekly only, not on every push as its Linux and Windows ones: a test
#       that needs a newer openfx-misc can fail on macOS until its next weekly run.
#     Misc, CImg and Shadertoy (in openfx-misc's bundle) are needed by the RotoPaint, Tracker, Shuffle,
#     Merge... tests; the Shadertoy of openfx-misc's Linux and Windows testing bundles is built with
#     OSMesa, as in the packages, so it also renders without OpenGL (ShadertoyOSMesaTest.*); the one of
#     its macOS testing bundle is OpenGL only, so those tests skip there.
#     No checksum is checked (openfx-misc publishes none): curl -f and wget fail on an HTTP error, and
#     unzip on a truncated or corrupt archive (its CRCs).
#   download_test_data.sh large-project FILE
#     Natron-Tests' Spaceship_Natron_23.ntp at a pinned commit, written to FILE, its sha256 checked with
#     sha256sum, or shasum -a 256 where there is no sha256sum (the project of
#     ProjectFileFormat.LargeProject, NATRON_TEST_LARGE_PROJECT, in ci.yml's Linux, Windows and macOS
#     jobs and tsan.yml); on a mismatch FILE is removed.
#
# With wget where there is one (Linux, MSYS2), else curl (macOS), both retrying on network errors and on
# HTTP 429 and 5xx (raw.githubusercontent.com and the release downloads answer 503 under load; wget,
# unlike curl, retries an HTTP error only if it is listed). Exits non-zero on any failure. Runs under
# bash 3.2 (macOS). Test: .github/workflows/download_test_data_test.sh
set -euo pipefail

usage() {
    echo "usage: $0 ocio DIR | plugins linux|windows|macos_arm64 DIR | large-project FILE" >&2
    exit 2
}

fetch() {  # fetch URL FILE; on a failure, names the URL and exits with the downloader's status
    local status=0
    if command -v wget > /dev/null; then
        # -nv: one line per file, and the server's error
        wget --tries=10 --waitretry=10 --retry-on-host-error --retry-connrefused \
            --retry-on-http-error=429,500,502,503,504 -nv -O "$2" "$1" || status=$?
    else
        # (to a file: after a failed partial transfer, a retry would append a second copy to a pipe)
        curl -fsSL --retry 10 --retry-delay 10 --retry-all-errors -o "$2" "$1" || status=$?
    fi
    if [ "$status" != 0 ]; then
        echo "::error::$0: could not download $1 (status $status)" >&2
        exit "$status"
    fi
}

[ $# -ge 2 ] || usage
case $1 in
ocio)
    [ $# = 2 ] || usage
    dir=$2 root=$(cd "$(dirname "$0")/../.." && pwd)
    # shellcheck source=../../tools/jenkins/release-ref.sh
    . "$root/tools/jenkins/release-ref.sh"
    # (without a version, natron_ocio_configs_version would fall back to the 3.0 configs)
    natron_tree_version "$root" > /dev/null ||
        { echo "::error::$0: no version in $root/Global/Macros.h" >&2; exit 1; }
    version=$(natron_ocio_configs_version "" "$root")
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
    [ $# = 3 ] || usage
    case $2 in
    linux) bundles="openfx-io/openfx-io-build-ubuntu_24-testing openfx-misc/openfx-misc-build-rocky9-testing" ;;
    windows) bundles="openfx-io/openfx-io-build-windows_ucrt64-testing openfx-misc/openfx-misc-build-windows_ucrt64-testing" ;;
    macos_arm64) bundles="openfx-io/openfx-io-build-macos_arm64-testing openfx-misc/openfx-misc-build-macos_arm64-testing" ;;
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
large-project)
    [ $# = 2 ] || usage
    file=$2
    sha256=cee07bb8dc8f29d530ad798f228b4b822c1a30d7a6a2e17646b7d3dbf88d3c70
    fetch https://raw.githubusercontent.com/NatronGitHub/Natron-Tests/cd2f368f5d61166885d61a488d141500cbe98ba1/Spaceship/Spaceship_Natron_23.ntp "$file"
    actual=$({ if command -v sha256sum > /dev/null; then sha256sum; else shasum -a 256; fi; } < "$file")
    actual=${actual%% *}
    if [ "$actual" != "$sha256" ]; then
        echo "::error::$0: $file: sha256 $actual, expected $sha256" >&2
        rm -f "$file"
        exit 1
    fi
    ;;
*)
    usage
    ;;
esac
