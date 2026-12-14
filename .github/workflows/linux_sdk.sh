#!/bin/bash
# Helpers of the Linux SDK workflow (linux_sdk.yml) and of its users (linux_packages.yml, ci.yml):
# the Rocky Linux 9 SDK image of one architecture (x86_64 or aarch64), built by
# tools/docker/natron-sdk-rockylinux in the stages of linux_sdk_stage.yml, only by linux_sdk.yml.
# The packages build in the image that tools/sdk-pins.txt pins, by its digest, and never build or
# update it. The SDK of ARCH is natron-sdk-linux-ARCH-<key>-<YYYYMMDD>-<run> (its definition key,
# linux_sdk_hash.sh, and the UTC date and the run of linux_sdk.yml that pinned it): the image
# ghcr.io/<owner>/natron-sdk-rockylinux9:<key>-<YYYYMMDD>-<run>-<docker arch>, a tag that is
# never moved, of the digest that the pin records; and, once pinned on RB-2.6, its archive (the
# image's SDK_HOME) <id>.tar.zst on the linux-sdk release.
#
#   linux_sdk.sh key [COMMIT]     print the definition key of the SDK at COMMIT (linux_sdk_hash.sh)
#   linux_sdk.sh branch           print the branch whose lines of tools/sdk-pins.txt this build
#                                 uses (SDK_BRANCH, else natron_sdk_branch of
#                                 tools/jenkins/release-ref.sh: of the base branch of a pull
#                                 request, of the branch or tag of a run, else of Global/Macros.h)
#   linux_sdk.sh pin ARCH [any]   print "ID DIGEST" of the SDK of ARCH that the line
#                                 "<branch> linux-ARCH <id> <digest>" of tools/sdk-pins.txt pins
#                                 (DIGEST: the 64 hex digits of the sha256 digest of its image;
#                                 the lines of the other branches are ignored); fail if there is
#                                 none or more than one, or if it is stale (unless any: the
#                                 publish job, which archives the pinned SDK whatever the key of
#                                 the commit)
#   linux_sdk.sh check ARCH ID    fail if ID isn't an SDK id of ARCH, or if it is stale
#   linux_sdk.sh image [ID DIGEST]  print the image of the SDK: <image>@sha256:DIGEST; with no
#                                 argument, <image> (the repository, ghcr.io/<owner, lowercase>/
#                                 natron-sdk-rockylinux9; owner: GITHUB_REPOSITORY_OWNER, else
#                                 NatronGitHub)
#   linux_sdk.sh tag ARCH ID      print the tag of the image of the SDK ID that is never moved
#                                 (<key>-<YYYYMMDD>-<run>-<docker arch>)
#   linux_sdk.sh docker-arch ARCH print the docker architecture of ARCH (amd64, arm64)
set -euo pipefail

PREFIX=natron-sdk-linux-
here=$(cd "$(dirname "$0")" && pwd)
doc="https://natron.readthedocs.io/en/rb-2.6/maintainers/github-builds.html#the-sdk-image"

arch_ok() {
    case $1 in x86_64|aarch64) ;; *) echo "linux_sdk.sh: ARCH is x86_64 or aarch64, not $1" >&2; exit 2 ;; esac
}
docker_arch() { case $1 in x86_64) echo amd64 ;; aarch64) echo arm64 ;; esac; }
branch() {
    if [ -n "${SDK_BRANCH:-}" ]; then
        [[ $SDK_BRANCH =~ ^RB-[0-9]+\.[0-9]+$ ]] || { echo "::error::linux_sdk.sh: SDK_BRANCH is a release branch, RB-X.Y, not $SDK_BRANCH" >&2; exit 2; }
        echo "$SDK_BRANCH"; return
    fi
    # (only here: the jobs that check out this script alone and don't read the pins need neither)
    # shellcheck source=../../tools/jenkins/release-ref.sh disable=SC1091
    . "$here/../../tools/jenkins/release-ref.sh"
    natron_sdk_branch "${GITHUB_BASE_REF:-${GITHUB_REF_NAME:-}}" "$here/../.." ||
        { echo "::error::linux_sdk.sh: no branch for the SDK pins (not a release branch or tag, and no version in Global/Macros.h): set SDK_BRANCH" >&2; exit 1; }
}

cmd=${1:-}; shift || true
case $cmd in
key)
    exec "$here/linux_sdk_hash.sh" "$@"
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
        line=$(awk -v b="$b" -v p="linux-$arch" '$1 == b && $2 == p {print $3, $4}' "${SDK_PINS:-$here/../../tools/sdk-pins.txt}")
        if [ "$(grep -c . <<< "$line")" -gt 1 ]; then
            echo "::error::tools/sdk-pins.txt has more than one $b linux-$arch line: keep one ($doc)" >&2
            exit 1
        fi
        read -r id digest <<< "$line"
        if [ -z "${id:-}" ]; then
            echo "::error::tools/sdk-pins.txt pins no Linux $arch SDK for $b (a line \"$b linux-$arch <SDK id> <image digest>\"): run linux_sdk.yml on this branch and commit the line it prints (the lines of a branch newer than RB-2.6: in a pull request on RB-2.6, $doc)" >&2
            exit 1
        fi
        [[ ${digest:-} =~ ^[0-9a-f]{64}$ ]] ||
            { echo "::error::the $b linux-$arch line of tools/sdk-pins.txt has no image digest (64 hex digits, without sha256:): ${digest:-none} ($doc)" >&2; exit 1; }
        what=pinned
    else
        id=${2:-} digest='' what=given
    fi
    [[ $id =~ ^$PREFIX$arch-([0-9a-f]{16})-[0-9]{8}-[0-9]+$ ]] ||
        { echo "::error::$id is not a Linux $arch SDK id ($PREFIX$arch-<key>-<YYYYMMDD>-<run>)" >&2; exit 1; }
    sdk_key=${BASH_REMATCH[1]}
    key=$("$here/linux_sdk_hash.sh")
    if [ "$sdk_key" != "$key" ] && [ "${any:-}" != any ]; then
        echo "::error::the $what Linux $arch SDK $id is stale: it was built from the SDK definition $sdk_key, and this commit's is $key (tools/docker/natron-sdk-rockylinux, build-Linux-sdk.sh, ... changed). Run linux_sdk.yml on this branch and commit the line it prints in tools/sdk-pins.txt ($doc)" >&2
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
        { echo "linux_sdk.sh tag: $id is not a Linux $arch SDK id" >&2; exit 2; }
    echo "${BASH_REMATCH[1]}-$(docker_arch "$arch")"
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
