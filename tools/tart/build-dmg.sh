#!/bin/bash
# Builds Natron, the plug-ins and the DMG with the MacPorts SDK of provision.sh: the "build" step
# of provision.sh runs it (in a tart VM, natron-build.sh, or on a GitHub runner, macos_dmg.yml).
# It is not part of the SDK, so it is not in the SDK key (macos_sdk.yml): a change here doesn't
# rebuild the SDK.
#
# Expects, from provision.sh: NATRON (the Natron checkout), WORKSPACE, MKJOBS, NATRON_MACOS_MIN
# (the release target), SDK_FLAVOUR if it is set (qt6: Qt 6 and PySide6, QT_VERSION_MAJOR=6 of
# tools/jenkins; else Qt 5 and PySide2), and the proxy environment. The other variables of launchBuildMain.sh
# (GIT_BRANCH, GIT_COMMIT, UNIT_TESTS, NATRON_LICENSE, NATRON_EXTRA_CMAKE_FLAGS, the plug-in
# commits...) are passed through.
set -euo pipefail
: "${NATRON:?}" "${WORKSPACE:?}" "${MKJOBS:?}" "${NATRON_MACOS_MIN:?}"
if [ "${NATRON_LICENSE:-GPL}" = "COMMERCIAL" ]; then
    # step_libs and step_update of provision.sh install them: fail now rather than after building Natron
    for p in ffmpeg-lgpl libraw-lgpl libheif-lgpl; do
        if ! port -q installed "$p" 2>/dev/null | grep -q '(active)'; then
            echo "Error: $p is not installed in this image, update it with: tools/tart/natron-sdk.sh update"
            exit 1
        fi
    done
fi
case ${SDK_FLAVOUR:-qt5} in
    qt5) qt_major=5 ;;
    qt6) qt_major=6 ;;
    *) echo "Error: SDK_FLAVOUR is qt5 or qt6, not $SDK_FLAVOUR"; exit 1 ;;
esac
mkdir -p "$WORKSPACE"
cd "$NATRON/tools/jenkins"
env NOUPDATE=1 WORKSPACE="$WORKSPACE" NATRON_MACOS_MIN="$NATRON_MACOS_MIN" NATRON_LICENSE="${NATRON_LICENSE:-GPL}" \
    GIT_URL=https://github.com/NatronGitHub/Natron.git GIT_BRANCH="${GIT_BRANCH:-RB-2.6}" \
    UNIT_TESTS="${UNIT_TESTS:-false}" BUILD_NAME=natron_github_RB2 BUILD_NUMBER=1 \
    COMPILE_TYPE=release MKJOBS="$MKJOBS" QT_VERSION_MAJOR="$qt_major" NATRON_EXTRA_CMAKE_FLAGS="${NATRON_EXTRA_CMAKE_FLAGS:-}" \
    ./launchBuildMain.sh
# launchBuildMain.sh can exit 0 after a failed sub-step: require the DMG
ls -l "$WORKSPACE/builds_archive/natron_github_RB2/1/"
ls "$WORKSPACE"/builds_archive/natron_github_RB2/1/*.dmg
