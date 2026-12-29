#!/bin/bash
# The hash of the Linux SDK image, its definition key (linux_sdk.sh key: the key in the SDK ids
# of tools/sdk-pins.txt, and the ghcr.io tag natron-sdk-rockylinux9:<hash>): the first 16 hex
# digits of the sha256 of the git tree entries (mode, blob sha, path) of the files that build the
# SDK of the flavour SDK_FLAVOUR (default qt5; qt6), at COMMIT (default HEAD). Only those:
# the Natron build scripts (common.sh, compiler-common.sh, launchBuildMain.sh...) run from the
# checkout of the package job, not from their copies in the image, so they are not part of it.
# Nor are the files that only the other flavour builds (OTHER_ONLY), so that a change of Qt 5
# doesn't make the Qt 6 SDKs stale, nor the reverse; the qt5 key is the one that this
# computation gave before the flavours.
#
# Usage: linux_sdk_hash.sh [COMMIT]   (from anywhere in the repository)
set -euo pipefail
cd "$(dirname "$0")/../.."
SDK_FILES=(
    tools/jenkins/include/scripts/build-Linux-sdk.sh
    tools/jenkins/include/scripts/pkg
    tools/jenkins/include/patches
    tools/jenkins/sdk-common.sh
    tools/docker/natron-sdk-rockylinux
)
case ${SDK_FLAVOUR:-qt5} in
    qt5) OTHER_ONLY=(tools/jenkins/include/scripts/pkg/qt6.sh tools/jenkins/include/scripts/pkg/pyside6.sh) ;;
    qt6) OTHER_ONLY=(tools/jenkins/include/scripts/pkg/qt5.sh tools/jenkins/include/scripts/pkg/pyside2.sh
                     tools/jenkins/include/patches/Qt5/ tools/jenkins/include/patches/pyside2/) ;;
    *) echo "linux_sdk_hash.sh: SDK_FLAVOUR is qt5 or qt6, not $SDK_FLAVOUR" >&2; exit 2 ;;
esac
if command -v sha256sum > /dev/null; then sha256=(sha256sum); else sha256=(shasum -a 256); fi
# (an unknown COMMIT would hash an empty list: fail instead)
git rev-parse -q --verify "${1:-HEAD}^{commit}" > /dev/null ||
    { echo "linux_sdk_hash.sh: ${1:-HEAD} is not a commit of this repository" >&2; exit 2; }
# (an entry of OTHER_ONLY ending in / is a directory, else a file)
git ls-tree -r "${1:-HEAD}" -- "${SDK_FILES[@]}" |
    awk -F '\t' -v other="${OTHER_ONLY[*]}" '
        BEGIN { n = split(other, o, " ") }
        { for (i = 1; i <= n; i++) if ($2 == o[i] || o[i] ~ /\/$/ && index($2, o[i]) == 1) next }
        { print }' | "${sha256[@]}" | cut -c1-16
