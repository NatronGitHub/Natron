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
#   linux_sdk.sh delete-stages [-x] [KEY]
#                                 list the stage images of the SDK of KEY (every key without KEY)
#                                 in the registry, the package versions whose tags are all stage
#                                 tags (<key>-<docker arch>-stage<N>), with the untagged platform
#                                 and attestation manifests of their image indexes; -x deletes them
#                                 (dry run without -x). A version that has any other tag is never
#                                 deleted. gh needs read:packages (and delete:packages for -x), or
#                                 a GITHUB_TOKEN with packages: write whose repository has the
#                                 Admin role in the package's Manage Actions access. The stages
#                                 are needed only until the final image of their build is pushed
#                                 (linux_sdk.yml deletes its own then). The children of a kept
#                                 index that has a stage tag (another key's) are kept; children are
#                                 deleted before their index, and a 404 counts as deleted. Run it
#                                 without KEY only while no linux_sdk.yml run is building
#                                 (gh run list -w linux_sdk.yml -s in_progress): it deletes the
#                                 stages that a running build still reads.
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
delete-stages)
    run=false
    if [ "${1:-}" = -x ]; then run=true; shift; fi
    key='[0-9a-f]{16}'
    if [ $# -gt 0 ]; then
        [[ $1 =~ ^[0-9a-f]{16}$ ]] || { echo "linux_sdk.sh delete-stages: KEY is 16 hex digits, not $1" >&2; exit 2; }
        key=$1
    fi
    any_stage='^[0-9a-f]{16}-(amd64|arm64)-stage[0-9]+$'
    stage_re="^$key-(amd64|arm64)-stage[0-9]+\$"
    owner=${GITHUB_REPOSITORY_OWNER:-NatronGitHub}
    pkg=natron-sdk-rockylinux9
    repo=$(echo "$owner" | tr '[:upper:]' '[:lower:]')/$pkg
    if [ "$(gh api "users/$owner" --jq .type)" = Organization ]; then api=orgs/$owner; else api=users/$owner; fi
    api=$api/packages/container/$pkg/versions
    # every version: "<id> <digest> <tags, comma-separated>"
    versions=$(gh api --paginate "$api?per_page=100" --jq '.[] | [.id, .name, ((.metadata.container.tags // []) | join(","))] | @tsv')
    # (the children of an index: anonymous pull token, the package being public)
    if ! token=$(curl -fsS "https://ghcr.io/token?scope=repository:$repo:pull" < /dev/null | jq -er .token) || [ -z "$token" ]; then
        echo "::error::no registry token for ghcr.io/$repo: nothing deleted (an index can't be deleted without its children)" >&2
        exit 1
    fi
    accept="application/vnd.oci.image.index.v1+json,application/vnd.docker.distribution.manifest.list.v2+json"
    children() {
        curl -fsS -H "Authorization: Bearer $token" -H "Accept: $accept" \
            "https://ghcr.io/v2/$repo/manifests/$1" < /dev/null | jq -r '.manifests[]?.digest'
    }
    # the stage indexes: those to delete (all their tags are stage tags of KEY), and those kept
    # that have a stage tag (another key's, or a version with another tag too), whose children
    # stay: two keys whose first stages are the same can share an image manifest
    sel="" shared=" "
    while IFS=$'\t' read -r vid digest tags; do
        [ -n "$tags" ] || continue
        t=$(tr ',' '\n' <<< "$tags")
        grep -Eq "$any_stage" <<< "$t" || continue
        if ! grep -Evq "$stage_re" <<< "$t"; then
            sel+="$vid $digest $tags"$'\n'
        else
            c=$(children "$digest") || { echo "::error::cannot read the manifest of the kept $tags ($digest): nothing deleted" >&2; exit 1; }
            shared+="$(tr '\n' ' ' <<< "$c")"
        fi
    done <<< "$versions"
    n=0 done_=" "
    # del "<id> <digest> <what>": delete one version (a 404, already gone, is done)
    del() {
        local id=${1%% *} err
        [[ $done_ != *" $id "* ]] || return 0
        done_+="$id "
        n=$((n + 1))
        if [ "$run" != true ]; then echo "would delete $1"; return 0; fi
        echo "deleting $1"
        if ! err=$(gh api -X DELETE "$api/$id" 2>&1 < /dev/null > /dev/null); then
            case $err in
            *"HTTP 404"*) echo "  already gone" ;;
            *)
                echo "::error::cannot delete the package version $id of ghcr.io/$repo: $err" >&2
                echo "(the token needs delete:packages; GITHUB_TOKEN, the Admin role of this repository in the package's Manage Actions access)" >&2
                exit 1 ;;
            esac
        fi
    }
    while read -r vid digest tags; do
        [ -n "$vid" ] || continue
        # the children first, the index last: a run stopped halfway leaves the index, which the
        # next run finds again with what is left of its children
        if ! c=$(children "$digest"); then
            echo "::warning::cannot read the manifest of $tags ($digest): kept, with its children" >&2
            continue
        fi
        for d in $c; do
            [[ $shared != *" $d "* ]] || continue
            # only an untagged version: a child that has a tag of its own is kept
            line=$(awk -F'\t' -v d="$d" -v t="$tags" '$2 == d && $3 == "" { print $1 " " $2 " (untagged, of " t ")" }' <<< "$versions")
            [ -z "$line" ] || del "$line"
        done
        del "$vid $digest $tags"
    done <<< "$sel"
    echo "$n package versions$([ "$run" = true ] || echo " (dry run: -x deletes them)")"
    ;;
*)
    sed -n '2,/^set -e/{/^#/p;}' "$0" >&2
    exit 2
    ;;
esac
