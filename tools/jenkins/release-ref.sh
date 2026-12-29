# shellcheck shell=bash # sourced
# What the Natron branch or tag being built, and its source tree, select, for every platform:
# sourced by launchBuildMain.sh, build-natron.sh and .github/workflows/natron_key_inputs.sh, so
# that the packages and the build key agree, and by .github/workflows/linux_sdk.sh and
# macos_sdk.sh (the branch of the SDK pins).
# A REF is a branch or tag name, as given to launchBuildMain.sh or by GitHub (RB-2.6,
# origin/RB-2.6, v2.6.0-rc1, tags/v2.6.0-rc1, refs/tags/v2.6.0-rc1).
# Tested by release-ref_test.sh.

# natron_tree_version DIR: the MAJOR.MINOR version of the Natron source tree DIR, read from its
# Global/Macros.h as CMakeLists.txt reads it (#define NATRON_VERSION_MAJOR NATRON_VERSION_MAJOR_26,
# then #define NATRON_VERSION_MAJOR_26 2); returns 1 if it can't be read.
natron_tree_version() {
    local f=$1/Global/Macros.h part macro n v=
    [ -r "$f" ] || return 1
    for part in MAJOR MINOR; do
        macro=$(sed -n "s/^#define NATRON_VERSION_${part} \(NATRON_VERSION_${part}_[0-9][0-9]*\).*/\1/p" "$f" | head -n 1)
        [ -n "$macro" ] || return 1
        n=$(sed -n "s/^#define ${macro} \([0-9][0-9]*\).*/\1/p" "$f" | head -n 1)
        [ -n "$n" ] || return 1
        v=${v:+$v.}$n
    done
    echo "$v"
}

# natron_ocio_configs_version REF [DIR]: the OpenColorIO-Configs version (the Natron-v<version> tag
# of NatronGitHub/OpenColorIO-Configs) for REF: that of a version tag (v2.6.0-rc1: 2.6_r2) or of a
# release branch (RB-2.6 and RB-2.7: 2.6_r2); for any other branch (a pull request branch), that of
# its source tree DIR (natron_tree_version: 2.6_r2 on a branch made from RB-2.6 or RB-2.7, #2345);
# 3.0 as the last resort, when DIR is not given or has no version. Tag builds take it from the tag
# on every platform, whatever the build type (#2180). A Natron version whose configs were revised
# after their tag was published uses the revision's tag (natron_ocio_configs_revision: 2.6 and 2.7
# use Natron-v2.6_r2).
natron_ocio_configs_version() {
    local ref=${1#refs/} v
    ref=${ref#tags/}
    if [[ $ref =~ ^v([0-9]+\.[0-9]+) ]] || [[ $ref =~ RB-([0-9]+\.[0-9]+) ]]; then
        v=${BASH_REMATCH[1]}
    elif [ -z "${2:-}" ]; then
        v=3.0
    elif ! v=$(natron_tree_version "$2"); then
        echo "release-ref.sh: no version in $2/Global/Macros.h: OpenColorIO-Configs 3.0" >&2
        v=3.0
    fi
    natron_ocio_configs_revision "$v"
}

# natron_ocio_configs_revision VERSION: the OpenColorIO-Configs tag version of Natron VERSION: VERSION,
# or its revision when the configs changed after the Natron-v<VERSION> tag was published (a tag is never
# moved). 2.6: 2.6_r2, the configs of 2.6_r1 (the minimal default config "natron", with "blender" as a
# release asset, #3082) plus their BSD 3-Clause LICENSE (#3090) and, in "natron", aliases for the
# Natron 2.5 colour space names of "blender" and "nuke-default" that have the same transform.
# 2.7: 2.6_r2 as well, the same configs as 2.6, until 2.7 needs configs of its own (its Natron-v2.7
# tag, at the commit of Natron-v2.6, stays unused until then).
# The workflows' test data get it from .github/workflows/download_test_data.sh (its "ocio DIR").
# Keep in sync: the configs' sha256 and the bundled configs list in
# tools/jenkins/build-natron.sh, the expected values of tools/jenkins/release-ref_test.sh, and the tag in the
# blender config's URL (NATRON_OCIO_BLENDER_CONFIG_URL in Engine/Settings.cpp) and the links of
# Documentation/source/guide/compositing-ocio-configs.rst. (The install notes run
# download_test_data.sh, and name no version.)
natron_ocio_configs_revision() {
    case $1 in
        2.6|2.7) echo 2.6_r2 ;;
        *) echo "$1" ;;
    esac
}

# natron_sdk_branch REF [DIR]: the branch whose lines of tools/sdk-pins.txt (the file has the
# pins of every branch, "<branch> <platform>-<arch> <id> <sha256>") a build of REF uses, RB-X.Y:
# that of a version tag (v2.6.0-rc1: RB-2.6, the branch it was made from), of a release branch
# (RB-2.6) or of a merge queue's branch (gh-readonly-queue/RB-2.6/pr-...); for any other branch
# (a pull request branch, a branch of a dispatched run), that of its source tree DIR
# (natron_tree_version: RB-2.6 on a branch made from RB-2.6; a branch made from a newer release
# branch whose Global/Macros.h still has the older version gets the older one: set SDK_BRANCH).
# Returns 1 if there is none. (The workflows pass the base branch of a pull request,
# GITHUB_BASE_REF, as REF.)
natron_sdk_branch() {
    local ref=${1#refs/} v
    ref=${ref#tags/}
    ref=${ref#heads/}
    ref=${ref#origin/}
    ref=${ref#gh-readonly-queue/}
    ref=${ref%%/pr-*}
    if [[ $ref =~ ^v([0-9]+\.[0-9]+)\.[0-9] ]] || [[ $ref =~ ^RB-([0-9]+\.[0-9]+)$ ]]; then
        echo "RB-${BASH_REMATCH[1]}"
    elif [ -n "${2:-}" ] && v=$(natron_tree_version "$2"); then
        echo "RB-$v"
    else
        return 1
    fi
}

# natron_sdk_flavour BRANCH: the SDK flavour of the builds of the release branch BRANCH (RB-X.Y,
# natron_sdk_branch): qt5 (Qt 5.15, PySide2, Python 3.11) up to RB-2.6, qt6 (Qt 6, PySide6, Python
# 3.13) after it. The default of macos_sdk.sh and linux_sdk.sh, so that the workflows that use the
# pinned SDKs are the same files on every branch. Returns 1 if BRANCH is not RB-X.Y.
natron_sdk_flavour() {
    [[ ${1:-} =~ ^RB-([0-9]+)\.([0-9]+)$ ]] || return 1
    if [ "${BASH_REMATCH[1]}" -lt 2 ] || { [ "${BASH_REMATCH[1]}" = 2 ] && [ "${BASH_REMATCH[2]}" -le 6 ]; }; then
        echo qt5
    else
        echo qt6
    fi
}

# natron_flavour_branch FLAVOUR: the release branch whose lines of tools/sdk-pins.txt a build of
# the SDK flavour FLAVOUR on a branch of the other flavour uses: qt5 RB-2.6 (the last qt5 branch),
# qt6 RB-2.7 (the first qt6 one). Returns 1 for another flavour.
natron_flavour_branch() {
    case ${1:-} in qt5) echo RB-2.6 ;; qt6) echo RB-2.7 ;; *) return 1 ;; esac
}

# natron_release_tag REF: if REF is a Natron release tag, prints "VERSION STATUS NUMBER", the
# RELEASE_TAG, NATRON_DEV_STATUS and NATRON_BUILD_NUMBER of launchBuildMain.sh (v2.6.0-rc1:
# "2.6.0-rc1 RC 1"; -alphaN: ALPHA, -betaN: BETA, -rcN or -RCN: RC, also with a dot, -rc.1; no
# suffix, v2.6.0: "2.6.0 STABLE 1"); else returns 1. A release build of that tag builds the
# plug-ins at their Natron-VERSION tags (#2051).
natron_release_tag() {
    local ref=${1#refs/} status
    ref=${ref#tags/}
    [[ $ref =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-(alpha|beta|rc|RC)\.?([0-9]+))?$ ]] || return 1
    case ${BASH_REMATCH[2]} in
        alpha) status=ALPHA ;;
        beta) status=BETA ;;
        rc|RC) status=RC ;;
        *) status=STABLE ;;
    esac
    echo "${ref#v} $status ${BASH_REMATCH[3]:-1}"
}
