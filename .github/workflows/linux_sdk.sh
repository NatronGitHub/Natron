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
#   linux_sdk.sh delete-stages [-x] [-d DAYS] [-n MAX] [KEY]
#                                 list the stage images (:<key>-<docker arch>-stage<N>, KEY and
#                                 <key> being image keys: image-key, qt6-<key> for qt6) in the
#                                 registry: the package versions whose tags are all stage tags, of
#                                 KEY, or last pushed DAYS days ago or more (with neither: every
#                                 stage), with the untagged platform and attestation manifests of
#                                 their image indexes; -x deletes them (dry run without -x), at
#                                 most MAX versions (whole stages; the first one even if it has
#                                 more); its last line is "<n> package versions, <m> left for the
#                                 next prune" (m: the stages that -n stopped before), and the
#                                 progress of its manifest reads goes to stderr. Kept: every version
#                                 that has another tag (final and dated images, :latest, the layer
#                                 cache), and every manifest that a kept version lists (tagged or
#                                 not), a stage included. Children are deleted before their index,
#                                 and a 404 counts as deleted. Nothing is deleted if a manifest or
#                                 the runs can't be read, or while another linux_sdk.yml run is
#                                 queued or in progress (it may read the stages; GITHUB_RUN_ID,
#                                 the run itself, doesn't count). gh needs read:packages (and
#                                 delete:packages for -x), or a GITHUB_TOKEN with packages: write
#                                 and actions: read whose repository has the Admin role in the
#                                 package's Manage Actions access. linux_sdk_prune.yml runs it.
#   linux_sdk.sh delete-unsourced [-x] [-n MAX] [-k DIGEST]...
#                                 the same, for the SDK images built before they had the
#                                 directions to their source: the package versions whose tags are
#                                 all SDK image tags (<key>, [qt6-]<key>[-<YYYYMMDD>-<run>]-<docker
#                                 arch>) and whose image (the first one that an index lists for a
#                                 platform) has no label org.natrongithub.sdk.sources, except the
#                                 DIGESTs (the sha256:<hex> digests that tools/sdk-pins.txt pins,
#                                 of every branch and release tag) and the indexes that list one;
#                                 dry run without -x, and -x refuses to run without -k (the pins:
#                                 sdk-source-mirror.rst gives the commands that list them).
#                                 :latest and every version with another tag (a stage, the layer
#                                 cache) is kept, as is what a kept version lists. A version whose
#                                 image or config can't be read, or whose manifest lists no image
#                                 for a platform and has no config, stops it: nothing deleted.
# Without SDK_FLAVOUR, every command but docker-arch and image takes the flavour of the branch from
# tools/jenkins/release-ref.sh (and, without SDK_BRANCH, Global/Macros.h); a sparse checkout without
# release-ref.sh (the plug-in repositories' jobs, which build with the qt5 SDKs) takes qt5, and sets
# SDK_BRANCH.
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
# don't depend on it take qt5 then, and need no release-ref.sh, as does a checkout without
# release-ref.sh (the plug-in repositories' sparse checkouts).
FLAVOUR=${SDK_FLAVOUR:-}
if [ -z "$FLAVOUR" ]; then
    case ${1:-} in
        docker-arch|image) FLAVOUR=qt5 ;;
        *)
            if [ ! -f "$here/../../tools/jenkins/release-ref.sh" ]; then
                FLAVOUR=qt5
            else
                fbranch=$(tree_branch)
                FLAVOUR=$(release_ref; natron_sdk_flavour "$fbranch") ||
                    { echo "::error::linux_sdk.sh: no SDK flavour for the branch $fbranch: set SDK_FLAVOUR" >&2; exit 1; }
            fi ;;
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
        # (SDK_PINS: another pin file, for linux_sdk_test.sh). macos_sdk.sh parses the pins the
        # same way (a copy, so that the plug-in repositories check out one script there):
        # linux_sdk_test.sh compares the two.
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
delete-stages|delete-unsourced)
    run=false days='' max='' pinned=' '
    while getopts xd:n:k: opt; do
        case $opt in
        x) run=true ;;
        k) [ "$cmd" = delete-unsourced ] && [[ $OPTARG =~ ^sha256:[0-9a-f]{64}$ ]] ||
                { echo "linux_sdk.sh $cmd: -k is a digest (sha256:<64 hex digits>) of delete-unsourced, not $OPTARG" >&2; exit 2; }
            pinned+="$OPTARG " ;;
        d) [[ $OPTARG =~ ^[0-9]+$ ]] || { echo "linux_sdk.sh delete-stages: DAYS is a number of days, not $OPTARG" >&2; exit 2; }
            days=$OPTARG ;;
        n) [[ $OPTARG =~ ^[1-9][0-9]*$ ]] || { echo "linux_sdk.sh delete-stages: MAX is a number of versions, not $OPTARG" >&2; exit 2; }
            max=$OPTARG ;;
        *) exit 2 ;;
        esac
    done
    shift $((OPTIND - 1))
    key=''
    if [ "$cmd" = delete-unsourced ] && { [ $# -gt 0 ] || [ -n "$days" ]; }; then
        echo "linux_sdk.sh delete-unsourced: no KEY and no -d (every SDK image without the label is deleted)" >&2; exit 2
    fi
    if [ "$cmd" = delete-unsourced ] && [ "$run" = true ] && [ "$pinned" = ' ' ]; then
        echo "linux_sdk.sh delete-unsourced: -x deletes only with the pinned digests as -k (none given): nothing deleted" >&2; exit 2
    fi
    if [ $# -gt 0 ]; then
        [[ $1 =~ ^(qt6-)?[0-9a-f]{16}$ ]] || { echo "linux_sdk.sh delete-stages: KEY is an image key (16 hex digits, after qt6- for qt6), not $1" >&2; exit 2; }
        key=$1
    fi
    # (neither KEY nor -d: every stage, whatever its age)
    [ -n "$key" ] || [ -n "$days" ] || [ "$cmd" = delete-unsourced ] || days=0
    # (STAGES_NOW: the time, in seconds since 1970, for linux_sdk_test.sh)
    cutoff=$(( ${STAGES_NOW:-$(date +%s)} - ${days:-0} * 86400 ))
    any_stage='^(qt6-)?[0-9a-f]{16}-(amd64|arm64)-stage[0-9]+$'
    any_sdk='^(qt6-)?[0-9a-f]{16}((-[0-9]{8}-[0-9]+)?-(amd64|arm64))?$'
    key_stage="^$key-(amd64|arm64)-stage[0-9]+\$"
    owner=${GITHUB_REPOSITORY_OWNER:-NatronGitHub}
    gh_repo=${GITHUB_REPOSITORY:-$owner/Natron}
    pkg=natron-sdk-rockylinux9
    repo=$(echo "$owner" | tr '[:upper:]' '[:lower:]')/$pkg
    if [ "$(gh api "users/$owner" --jq .type)" = Organization ]; then api=orgs/$owner; else api=users/$owner; fi
    api=$api/packages/container/$pkg/versions
    # every version: "<id> <digest> <last update, in seconds since 1970> <tags, comma-separated>"
    versions=$(gh api --paginate "$api?per_page=100" --jq '.[] | [.id, .name, (.updated_at | fromdateiso8601), ((.metadata.container.tags // []) | join(","))] | @tsv')
    [ -n "$versions" ] || { echo "::error::no package versions in ghcr.io/$repo: nothing deleted" >&2; exit 1; }
    # busy: exit (nothing deleted) while another linux_sdk.yml run may read the stages
    busy() {
        local s other
        for s in queued in_progress requested waiting pending; do
            other=$(gh api "repos/$gh_repo/actions/workflows/linux_sdk.yml/runs?status=$s&per_page=100" \
                --jq ".workflow_runs[] | select(.id != ${GITHUB_RUN_ID:-0}) | .id" < /dev/null) ||
                { echo "::error::cannot list the linux_sdk.yml runs of $gh_repo: nothing deleted" >&2; exit 1; }
            if [ -n "$other" ]; then
                echo "::notice::the linux_sdk.yml run $(tr '\n' ' ' <<< "$other")is $s, and may read the stages: nothing deleted (the next prune deletes them)"
                exit 0
            fi
        done
    }
    # (first before the reads, which take a while; again just before the deletions)
    [ "$run" != true ] || busy
    # (the manifests: an anonymous pull token, the package being public; --retry: also on HTTP 429 and 5xx)
    if ! token=$(curl -fsS --retry 5 --retry-delay 10 "https://ghcr.io/token?scope=repository:$repo:pull" < /dev/null | jq -er .token) || [ -z "$token" ]; then
        echo "::error::no registry token for ghcr.io/$repo: nothing deleted (an index can't be deleted without its children)" >&2
        exit 1
    fi
    accept="application/vnd.oci.image.index.v1+json,application/vnd.docker.distribution.manifest.list.v2+json,application/vnd.oci.image.manifest.v1+json,application/vnd.docker.distribution.manifest.v2+json"
    # children DIGEST: "<digest> <media type>" of each manifest that DIGEST lists (none: an image)
    children() {
        curl -fsS --retry 5 --retry-delay 10 -H "Authorization: Bearer $token" -H "Accept: $accept" \
            "https://ghcr.io/v2/$repo/manifests/$1" < /dev/null | jq -r '.manifests[]? | "\(.digest) \(.mediaType)"'
    }
    # sources_label DIGEST: the label org.natrongithub.sdk.sources of the image DIGEST, or of the
    # first image for a platform that the index DIGEST lists (not an attestation, unknown/unknown)
    sources_label() {
        local m d
        m=$(curl -fsS --retry 5 --retry-delay 10 -H "Authorization: Bearer $token" -H "Accept: $accept" \
            "https://ghcr.io/v2/$repo/manifests/$1" < /dev/null) || return 1
        d=$(jq -r '[.manifests[]? | select(.platform.os != "unknown")][0].digest // empty' <<< "$m")
        if [ -n "$d" ]; then sources_label "$d"; return; fi
        d=$(jq -r '.config.digest // empty' <<< "$m")
        # (neither an image for a platform nor a config: a manifest of another kind, which can't
        # say that the label is missing)
        [ -n "$d" ] || return 1
        curl -fsSL --retry 5 --retry-delay 10 -H "Authorization: Bearer $token" "https://ghcr.io/v2/$repo/blobs/$d" < /dev/null |
            jq -r '.config.Labels["org.natrongithub.sdk.sources"] // empty'
    }
    # progress, on stderr (stdout is unchanged): a counter of the versions done (their manifest
    # read, or not needed), in place on a terminal, else a line every 25 and at the end
    count=$(grep -c . <<< "$versions") done_n=0
    tty=false; [ ! -t 2 ] || tty=true
    echo "reading the manifests of $count package versions..." >&2
    progress() {
        done_n=$((done_n + 1))
        if [ "$tty" = true ]; then
            printf '\r  %d/%d' "$done_n" "$count" >&2
            [ "$done_n" -lt "$count" ] || echo >&2
        elif [ $((done_n % 25)) = 0 ] || [ "$done_n" = "$count" ]; then
            echo "  $done_n/$count package versions read" >&2
        fi
    }
    # (before an error in the middle of the count: end the terminal's counter line)
    mid_count() { [ "$tty" != true ] || [ "$done_n" = 0 ] || echo >&2; }
    # The stage versions to delete: all their tags are stage tags, of KEY, or last pushed DAYS
    # days ago or more (a build of another branch may still read the newer ones: a stage job that
    # is re-run reads the stage before it).
    sel="" images=" " n=0 kept=""
    while IFS=$'\t' read -r vid digest updated tags; do
        [ -n "$tags" ] || continue
        t=$(tr ',' '\n' <<< "$tags")
        if [ "$cmd" = delete-unsourced ]; then
            grep -Evq "$any_sdk" <<< "$t" && continue
            c=$(children "$digest") || { mid_count; echo "::error::cannot read the manifest of $tags ($digest): nothing deleted" >&2; exit 1; }
            why=''
            for d in $digest $(awk '{print $1}' <<< "$c"); do [[ $pinned != *" $d "* ]] || why=pinned; done
            if [ -z "$why" ]; then
                l=$(sources_label "$digest") || { mid_count; echo "::error::cannot read the image of $tags ($digest): nothing deleted" >&2; exit 1; }
                [ -z "$l" ] || why="has the label org.natrongithub.sdk.sources"
            fi
            if [ -n "$why" ]; then
                kept+="kept $vid $digest $tags ($why)"$'\n'
                continue
            fi
            sel+="$vid $digest $tags $(awk '{print $1}' <<< "$c" | tr '\n' ' ')"$'\n'
            images+="$(awk '$2 !~ /index|list/ {print $1}' <<< "$c" | tr '\n' ' ')"
            progress
            continue
        fi
        grep -Evq "$any_stage" <<< "$t" && continue
        if [ -n "$key" ] && ! grep -Evq "$key_stage" <<< "$t"; then
            :
        elif [ -n "$days" ] && [ "$updated" -le "$cutoff" ]; then
            :
        else
            # (printed once the counter is done)
            kept+="kept $vid $digest $tags (${key:+not of $key${days:+, and }}${days:+less than $days days old})"$'\n'
            continue
        fi
        c=$(children "$digest") || { mid_count; echo "::error::cannot read the manifest of $tags ($digest): nothing deleted" >&2; exit 1; }
        sel+="$vid $digest $tags $(awk '{print $1}' <<< "$c" | tr '\n' ' ')"$'\n'
        images+="$(awk '$2 !~ /index|list/ {print $1}' <<< "$c" | tr '\n' ' ')"
        progress
    done <<< "$versions"
    # The manifests that every other version lists are kept: the tagged ones (final and dated
    # images, other stages, :latest, the layer cache), then the untagged ones (the older versions
    # of a moved tag), except the images that an index lists, which list nothing.
    shared=" "
    for tagged in yes no; do
        while IFS=$'\t' read -r vid digest updated tags; do
            [[ $sel != *"$vid $digest "* ]] || continue
            if [ $tagged = yes ]; then [ -n "$tags" ] || continue; else [ -z "$tags" ] || continue; fi
            progress
            [ $tagged = yes ] || [[ $images != *" $digest "* ]] || continue
            c=$(children "$digest") || { mid_count; echo "::error::cannot read the manifest of the kept version $vid ($digest${tags:+, $tags}): nothing deleted" >&2; exit 1; }
            shared+="$(awk '{print $1}' <<< "$c" | tr '\n' ' ')"
            images+="$(awk '$2 !~ /index|list/ {print $1}' <<< "$c" | tr '\n' ' ')"
        done <<< "$versions"
    done
    printf '%s' "$kept"
    # A stage that a kept version lists is kept too, with what it lists (until nothing changes:
    # it may list another stage).
    changed=true
    while [ "$changed" = true ]; do
        changed=false left=""
        while read -r vid digest tags c; do
            [ -n "$vid" ] || continue
            if [[ $shared == *" $digest "* ]]; then
                echo "::warning::kept $vid $digest $tags: a kept version lists it" >&2
                shared+="$c "
                changed=true
            else
                left+="$vid $digest $tags $c"$'\n'
            fi
        done <<< "$sel"
        sel=$left
    done
    [ "$run" != true ] || [ -z "$sel" ] || busy
    done_=" "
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
            *"rate limit"*|*"HTTP 429"*)
                echo "::error::the GitHub API refused to delete the package version $id: rate limited ($err); the next prune resumes" >&2
                exit 1 ;;
            *)
                echo "::error::cannot delete the package version $id of ghcr.io/$repo: $err" >&2
                echo "(the token needs delete:packages; GITHUB_TOKEN, the Admin role of this repository in the package's Manage Actions access)" >&2
                exit 1 ;;
            esac
        fi
    }
    total=$(grep -c . <<< "$sel" || true) i=0
    while read -r vid digest tags c; do
        [ -n "$vid" ] || continue
        # only the untagged children that no kept version lists: a child that has a tag of its
        # own is kept
        lines=""
        for d in $c; do
            [[ $shared != *" $d "* ]] || continue
            lines+=$(awk -F'\t' -v d="$d" -v t="$tags" '$2 == d && $4 == "" { print $1 " " $2 " (untagged, of " t ")" }' <<< "$versions")$'\n'
        done
        # (whole stages, at most MAX versions; the first stage even if it has more)
        if [ -n "$max" ] && [ "$n" -gt 0 ] && [ $((n + $(grep -c . <<< "$lines" || true) + 1)) -gt "$max" ]; then
            break
        fi
        i=$((i + 1))
        # the children first, the index last: a run stopped halfway leaves the index, which the
        # next run finds again with what is left of its children
        while read -r line; do
            [ -z "$line" ] || del "$line"
        done <<< "$lines"
        del "$vid $digest $tags"
    done <<< "$sel"
    if [ "$i" -lt "$total" ]; then
        echo "::notice::stopped at $max package versions (-n): $((total - i)) $([ "$cmd" = delete-stages ] && echo stage || echo SDK) images left for the next prune"
    fi
    echo "$n package versions$([ "$run" = true ] || echo " (dry run: -x deletes them)"), $((total - i)) left for the next prune"
    ;;
*)
    sed -n '2,/^set -e/{/^#/p;}' "$0" >&2
    exit 2
    ;;
esac
