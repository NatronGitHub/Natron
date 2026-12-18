#!/bin/bash
# The hash of the Linux SDK image, its definition key (linux_sdk.sh key: the key in the SDK ids
# of tools/sdk-pins.txt, and the ghcr.io tag natron-sdk-rockylinux9:<hash>): the first 16 hex
# digits of the sha256 of the git tree entries (mode, blob sha, path) of the files that build the
# SDK, at COMMIT (default HEAD). Only those:
# the Natron build scripts (common.sh, compiler-common.sh, launchBuildMain.sh...) run from the
# checkout of the package job, not from their copies in the image, so they are not part of it.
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
if command -v sha256sum > /dev/null; then sha256=(sha256sum); else sha256=(shasum -a 256); fi
git ls-tree -r "${1:-HEAD}" -- "${SDK_FILES[@]}" | "${sha256[@]}" | cut -c1-16
