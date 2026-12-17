#!/bin/bash
# Helpers of the Linux SDK workflow (linux_sdk.yml) and of its users (linux_packages.yml, ci.yml):
# the Rocky Linux 9 SDK image of one architecture (x86_64 or aarch64) and one flavour
# (SDK_FLAVOUR: qt5, Qt 5.15, PySide2 and Python 3.11, the SDK of RB-2.6's packages; qt6, Qt 6.12,
# PySide6 and Python 3.13, for RB-2.7's Qt 6 packages; default: the flavour of the branch,
# natron_sdk_flavour), built by
# tools/docker/natron-sdk-rockylinux in the stages of linux_sdk_stage.yml, only by linux_sdk.yml.
# The packages build in the image that tools/sdk-pins.txt pins, by its digest, and never build or
# update it. The SDK of ARCH is natron-sdk-linux-ARCH-<key>-<YYYYMMDD>-<run> (qt6:
# natron-sdk-linux-qt6-ARCH-..., so that a consumer that takes the newest natron-sdk-linux-ARCH-
# never gets a Qt 6 SDK; its definition key, linux_sdk_hash.sh, and the UTC date and the run of
# linux_sdk.yml that pinned it): the image
# ghcr.io/<owner>/natron-sdk-rockylinux9:[qt6-]<key>-<YYYYMMDD>-<run>-<docker arch>, a tag that is
# never moved, of the digest that the pin records; and, once pinned on RB-2.6, its archive (the
# image's SDK_HOME) <id>.tar.zst on the linux-sdk release.
#
#   linux_sdk.sh key [COMMIT]     print the definition key of the SDK of the flavour at COMMIT
#                                 (linux_sdk_hash.sh)
#   linux_sdk.sh image-key        print the key of the image tags of this commit's SDK:
#                                 <key> (qt5) or qt6-<key>
#   linux_sdk.sh flavour          print the flavour (SDK_FLAVOUR, default the branch's:
#                                 natron_sdk_flavour of tools/jenkins/release-ref.sh, of
#                                 SDK_BRANCH or of natron_sdk_branch below)
#   linux_sdk.sh platform ARCH    print the platform field of its pin lines, linux-ARCH (qt5) or
#                                 linux-qt6-ARCH
#   linux_sdk.sh prefix ARCH      print the start of its SDK ids, natron-sdk-<platform>-
#   linux_sdk.sh branch           print the branch whose lines of tools/sdk-pins.txt this build
#                                 uses (SDK_BRANCH, else natron_sdk_branch of
#                                 tools/jenkins/release-ref.sh: of the base branch of a pull
#                                 request, of the branch or tag of a run, else of Global/Macros.h;
#                                 for a flavour that is not that branch's, the flavour's: qt5
#                                 RB-2.6, qt6 RB-2.7)
#   linux_sdk.sh pin ARCH [any]   print "ID DIGEST" of the SDK of ARCH that the line
#                                 "<branch> <platform> <id> <digest>" of tools/sdk-pins.txt pins
#                                 (DIGEST: the 64 hex digits of the sha256 digest of its image;
#                                 the lines of the other branches and flavours are ignored);
#                                 fail if there is
#                                 none or more than one, or if it is stale (unless any: the
#                                 publish job, which archives the pinned SDK whatever the key of
#                                 the commit)
#   linux_sdk.sh check ARCH ID    fail if ID isn't an SDK id of ARCH, or if it is stale
#   linux_sdk.sh image [ID DIGEST]  print the image of the SDK: <image>@sha256:DIGEST; with no
#                                 argument, <image> (the repository, ghcr.io/<owner, lowercase>/
#                                 natron-sdk-rockylinux9; owner: GITHUB_REPOSITORY_OWNER, else
#                                 NatronGitHub)
#   linux_sdk.sh tag ARCH ID      print the tag of the image of the SDK ID that is never moved
#                                 ([qt6-]<key>-<YYYYMMDD>-<run>-<docker arch>)
#   linux_sdk.sh docker-arch ARCH print the docker architecture of ARCH (amd64, arm64)
# Without SDK_FLAVOUR, every command but docker-arch and image needs tools/jenkins/release-ref.sh
# (and, without SDK_BRANCH, Global/Macros.h) in the checkout: a sparse checkout without them sets
# SDK_FLAVOUR and SDK_BRANCH.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
doc="https://natron.readthedocs.io/en/rb-2.6/maintainers/github-builds.html#the-sdk-image"

arch_ok() {
    case $1 in x86_64|aarch64) ;; *) echo "linux_sdk.sh: ARCH is x86_64 or aarch64, not $1" >&2; exit 2 ;; esac
}
docker_arch() { case $1 in x86_64) echo amd64 ;; aarch64) echo arm64 ;; esac; }
# release-ref.sh (only here: the jobs that check out this script alone, for the commands that don't
# read the pins nor take the flavour from the branch, need neither it nor Global/Macros.h)
release_ref() {
    # shellcheck source=../../tools/jenkins/release-ref.sh disable=SC1091
    . "$here/../../tools/jenkins/release-ref.sh"
}
# the branch of this checkout (SDK_BRANCH, else natron_sdk_branch)
tree_branch() {
    if [ -n "${SDK_BRANCH:-}" ]; then
        [[ $SDK_BRANCH =~ ^RB-[0-9]+\.[0-9]+$ ]] || { echo "::error::linux_sdk.sh: SDK_BRANCH is a release branch, RB-X.Y, not $SDK_BRANCH" >&2; exit 2; }
        echo "$SDK_BRANCH"; return
    fi
    release_ref
    natron_sdk_branch "${GITHUB_BASE_REF:-${GITHUB_REF_NAME:-}}" "$here/../.." ||
        { echo "::error::linux_sdk.sh: no branch for the SDK pins (not a release branch or tag, and no version in Global/Macros.h): set SDK_BRANCH" >&2; exit 1; }
}
# the branch of the pins: SDK_BRANCH, else this checkout's, unless the flavour is another branch's
# (a qt6 SDK built on RB-2.6: the lines of RB-2.7, its first branch; a qt5 SDK on a newer branch:
# RB-2.6's)
branch() {
    local b
    b=$(tree_branch)
    if [ -z "${SDK_BRANCH:-}" ] && [ "$(release_ref; natron_sdk_flavour "$b")" != "$FLAVOUR" ]; then
        b=$(release_ref; natron_flavour_branch "$FLAVOUR")
    fi
    echo "$b"
}

# the flavour: qt5 (the only one before 2026-12-17, whose ids, tags and pin lines keep their
# names) or qt6, whose suffix goes after "linux" in the platform field and the ids. Without
# SDK_FLAVOUR, the flavour of the branch (natron_sdk_flavour: qt5 on RB-2.6, qt6 after it), so that
# the workflows that use the pinned SDK are the same files on every branch; the commands that
# don't depend on it take qt5 then, and need no release-ref.sh.
FLAVOUR=${SDK_FLAVOUR:-}
if [ -z "$FLAVOUR" ]; then
    case ${1:-} in
        docker-arch|image) FLAVOUR=qt5 ;;
        *)
            fbranch=$(tree_branch)
            FLAVOUR=$(release_ref; natron_sdk_flavour "$fbranch") ||
                { echo "::error::linux_sdk.sh: no SDK flavour for the branch $fbranch: set SDK_FLAVOUR" >&2; exit 1; } ;;
    esac
fi
case $FLAVOUR in
    qt5) FTAG='' ;;
    qt6) FTAG=-qt6 ;;
    *) echo "::error::linux_sdk.sh: SDK_FLAVOUR is qt5 or qt6, not $FLAVOUR" >&2; exit 2 ;;
esac
export SDK_FLAVOUR=$FLAVOUR
PREFIX=natron-sdk-linux$FTAG-

cmd=${1:-}; shift || true
case $cmd in
key)
    exec "$here/linux_sdk_hash.sh" "$@"
    ;;
image-key)
    echo "${FTAG#-}${FTAG:+-}$("$here/linux_sdk_hash.sh")"
    ;;
flavour)
    echo "$FLAVOUR"
    ;;
platform|prefix)
    arch=${1:-}; arch_ok "$arch"
    if [ "$cmd" = platform ]; then echo "linux$FTAG-$arch"; else echo "$PREFIX$arch-"; fi
    ;;
branch)
    branch
    ;;
pin|check)
    arch=${1:-}; arch_ok "$arch"
    if [ "$cmd" = pin ]; then
        # (SDK_PINS: another pin file, for linux_sdk_test.sh)
        any=${2:-}
        [ -z "$any" ] || [ "$any" = any ] || { echo "linux_sdk.sh pin: the second argument is any, not $any" >&2; exit 2; }
        b=$(branch)
        p=linux$FTAG-$arch
        line=$(awk -v b="$b" -v p="$p" '$1 == b && $2 == p {print $3, $4}' "${SDK_PINS:-$here/../../tools/sdk-pins.txt}")
        if [ "$(grep -c . <<< "$line")" -gt 1 ]; then
            echo "::error::tools/sdk-pins.txt has more than one $b $p line: keep one ($doc)" >&2
            exit 1
        fi
        read -r id digest <<< "$line"
        if [ -z "${id:-}" ]; then
            echo "::error::tools/sdk-pins.txt pins no Linux $arch${FTAG:+ qt6} SDK for $b (a line \"$b $p <SDK id> <image digest>\"): run linux_sdk.yml (flavour $FLAVOUR) on this branch and commit the line it prints (the lines of a branch newer than RB-2.6: in a pull request on RB-2.6, $doc)" >&2
            exit 1
        fi
        [[ ${digest:-} =~ ^[0-9a-f]{64}$ ]] ||
            { echo "::error::the $b $p line of tools/sdk-pins.txt has no image digest (64 hex digits, without sha256:): ${digest:-none} ($doc)" >&2; exit 1; }
        what=pinned
    else
        id=${2:-} digest='' what=given
    fi
    [[ $id =~ ^$PREFIX$arch-([0-9a-f]{16})-[0-9]{8}-[0-9]+$ ]] ||
        { echo "::error::$id is not a Linux $arch${FTAG:+ qt6} SDK id ($PREFIX$arch-<key>-<YYYYMMDD>-<run>)" >&2; exit 1; }
    sdk_key=${BASH_REMATCH[1]}
    key=$("$here/linux_sdk_hash.sh")
    if [ "$sdk_key" != "$key" ] && [ "${any:-}" != any ]; then
        echo "::error::the $what Linux $arch${FTAG:+ qt6} SDK $id is stale: it was built from the SDK definition $sdk_key, and this commit's is $key (tools/docker/natron-sdk-rockylinux, build-Linux-sdk.sh, ... changed). Run linux_sdk.yml (flavour $FLAVOUR) on this branch and commit the line it prints in tools/sdk-pins.txt ($doc)" >&2
        exit 1
    fi
    if [ "$cmd" = pin ]; then echo "$id $digest"; fi
    ;;
image)
    owner=$(echo "${GITHUB_REPOSITORY_OWNER:-NatronGitHub}" | tr '[:upper:]' '[:lower:]')
    image=ghcr.io/$owner/natron-sdk-rockylinux9
    if [ $# = 0 ]; then echo "$image"; exit 0; fi
    [[ ${2:-} =~ ^[0-9a-f]{64}$ ]] || { echo "linux_sdk.sh image: DIGEST is 64 hex digits, not ${2:-nothing}" >&2; exit 2; }
    echo "$image@sha256:$2"
    ;;
tag)
    arch=${1:-}; arch_ok "$arch"
    id=${2:-}
    [[ $id =~ ^$PREFIX$arch-([0-9a-f]{16}-[0-9]{8}-[0-9]+)$ ]] ||
        { echo "linux_sdk.sh tag: $id is not a Linux $arch${FTAG:+ qt6} SDK id" >&2; exit 2; }
    echo "${FTAG#-}${FTAG:+-}${BASH_REMATCH[1]}-$(docker_arch "$arch")"
    ;;
docker-arch)
    arch=${1:-}; arch_ok "$arch"
    docker_arch "$arch"
    ;;
*)
    sed -n '2,/^set -e/{/^#/p;}' "$0" >&2
    exit 2
    ;;
esac
