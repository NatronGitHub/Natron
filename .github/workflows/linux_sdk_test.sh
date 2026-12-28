#!/bin/bash
# Unit test of linux_sdk.sh without GitHub: pin (missing, duplicate, malformed, stale and current
# pins, another branch's, and any), branch, check, image, tag, docker-arch, delete-stages and
# delete-unsourced (stub gh and curl, with fixtures in the format of the GitHub and registry APIs)
# and the flavours (keys, platforms, ids, tags, pins), and that macos_sdk.sh parses the pin file as
# it does (pin, branch).
# Run it after changing linux_sdk.sh, or the pin parsing of macos_sdk.sh:
# .github/workflows/linux_sdk_test.sh
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/linux_sdk.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
export SDK_PINS=$tmp/pins SDK_BRANCH=RB-2.6

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"; printf '  expected:\n%s\n  actual:\n%s\n' "$2" "$3"
        failed=1
    fi
}
# the status and the start of the first line of the output (the error marker or the id)
pin() { "$script" pin "$1" 2>&1 | head -1 | cut -c1-40; echo "status ${PIPESTATUS[0]}"; }

key=$("$script" key)
check "key: the hash of the SDK files" "$("$(dirname "$script")/linux_sdk_hash.sh")" "$key"
digest=$(printf '%064d' 1)
id=natron-sdk-linux-aarch64-$key-20261214-123456789

: > "$SDK_PINS"
check "pin: no line, an error" "::error::tools/sdk-pins.txt pins no Linu
status 1" "$(pin aarch64)"
printf '%s\n' "RB-2.6 macos-arm64 natron-sdk-macos-arm64-$key-20261214-1 $digest" "RB-2.6 linux-aarch64 $id $digest" > "$SDK_PINS"
check "pin: the current definition" "$id $digest" "$("$script" pin aarch64)"
check "pin: another arch is not pinned" "status 1" "$(pin x86_64 | tail -1)"
# the lines of the other branches are ignored: RB-2.6's, of any key, whatever comes first
printf '%s\n' "RB-2.7 linux-aarch64 natron-sdk-linux-aarch64-0123456789abcdef-20261214-1 $digest" "RB-2.6 linux-aarch64 $id $digest" > "$SDK_PINS"
check "pin: the line of this branch, another branch's ignored" "$id $digest" "$("$script" pin aarch64)"
check "pin: a branch without a line" "status 1" "$(SDK_BRANCH=RB-2.8 pin aarch64 | tail -1)"
# the branch: SDK_BRANCH, else that of the base branch of a pull request, of a release branch or
# tag, else of Global/Macros.h
check "branch: SDK_BRANCH" "RB-2.6" "$("$script" branch)"
check "branch: an SDK_BRANCH that isn't a release branch" "2" "$(SDK_BRANCH=main "$script" branch > /dev/null 2>&1 || echo $?)"
check "branch: a merge queue's branch" "RB-2.7" "$(env -u SDK_BRANCH -u GITHUB_BASE_REF GITHUB_REF_NAME=gh-readonly-queue/RB-2.7/pr-12-0123abcd "$script" branch)"
check "branch: a pull request's base branch" "RB-2.7" "$(env -u SDK_BRANCH GITHUB_BASE_REF=RB-2.7 GITHUB_REF_NAME=1234/merge "$script" branch)"
check "branch: a push to a release branch" "RB-2.7" "$(env -u SDK_BRANCH -u GITHUB_BASE_REF GITHUB_REF_NAME=RB-2.7 "$script" branch)"
check "branch: a tag" "RB-2.7" "$(env -u SDK_BRANCH GITHUB_BASE_REF= GITHUB_REF_NAME=v2.7.0-rc1 "$script" branch)"
# shellcheck disable=SC1091
tree=$(. "$(dirname "$script")/../../tools/jenkins/release-ref.sh" && natron_tree_version "$(dirname "$script")/../..")
check "branch: another branch, of Global/Macros.h" "RB-$tree" "$(env -u SDK_BRANCH -u GITHUB_BASE_REF GITHUB_REF_NAME=feature-x "$script" branch)"
check "pin: not an arch of Linux" "status 2" "$(pin arm64 | tail -1)"
echo "RB-2.6 linux-aarch64 natron-sdk-linux-aarch64-0123456789abcdef-20261214-123456789 $digest" > "$SDK_PINS"
check "pin: stale" "::error::the pinned Linux aarch64 SDK na
status 1" "$(pin aarch64)"
check "pin any: a stale pin" "natron-sdk-linux-aarch64-0123456789abcdef-20261214-123456789 $digest" "$("$script" pin aarch64 any)"
check "pin: a second argument that isn't any" "2" "$("$script" pin aarch64 all > /dev/null 2>&1 || echo $?)"
printf '%s\n' "RB-2.6 linux-aarch64 $id $digest" "RB-2.6 linux-aarch64 $id $digest" > "$SDK_PINS"
check "pin: two lines of the arch" "::error::tools/sdk-pins.txt has more tha
status 1" "$(pin aarch64)"
echo "RB-2.6 linux-aarch64 $id sha256:$digest" > "$SDK_PINS"
check "pin: a digest with its sha256: prefix" "::error::the RB-2.6 linux-aarch64 line o
status 1" "$(pin aarch64)"
echo "RB-2.6 linux-aarch64 natron-sdk-linux-aarch64-$key $digest" > "$SDK_PINS"
check "pin: an id without date and run" "status 1" "$(pin aarch64 | tail -1)"
echo "RB-2.6 linux-aarch64 natron-sdk-linux-x86_64-$key-20261214-1 $digest" > "$SDK_PINS"
check "pin: the id of another arch" "status 1" "$(pin aarch64 | tail -1)"

check "check: the current definition" "0" "$("$script" check aarch64 "$id" > /dev/null 2>&1; echo $?)"
check "check: stale" "1" "$("$script" check aarch64 natron-sdk-linux-aarch64-0123456789abcdef-20261214-1 > /dev/null 2>&1; echo $?)"
check "check: another arch" "1" "$("$script" check x86_64 "$id" > /dev/null 2>&1; echo $?)"

check "image: the repository" "ghcr.io/natrongithub/natron-sdk-rockylinux9" "$(env -u GITHUB_REPOSITORY_OWNER "$script" image)"
check "image: by digest, the owner in lowercase" "ghcr.io/someone/natron-sdk-rockylinux9@sha256:$digest" \
    "$(GITHUB_REPOSITORY_OWNER=SomeOne "$script" image "$id" "$digest")"
check "image: not a digest" "2" "$("$script" image "$id" "sha256:$digest" > /dev/null 2>&1 || echo $?)"
check "tag: the tag that is never moved" "$key-20261214-123456789-arm64" "$("$script" tag aarch64 "$id")"
check "tag: x86_64" "$key-20261214-7-amd64" "$("$script" tag x86_64 "natron-sdk-linux-x86_64-$key-20261214-7")"
check "tag: the id of another arch" "2" "$("$script" tag x86_64 "$id" > /dev/null 2>&1 || echo $?)"
check "docker-arch" "amd64 arm64" "$("$script" docker-arch x86_64) $("$script" docker-arch aarch64)"

# delete-stages, with stub gh and curl that answer from fixtures in the format of the GitHub and
# registry APIs (the script's own --jq filters run on them). The digest of version N is dg N.
#  1 i1 k1-amd64-stage1, old: c1 c2 c4          2 c1   3 c2   4 c4, tagged foo
#  5 i2 k1-amd64-stage2 and k1-amd64: c3        6 c3
#  7 i3 a final image (dated tag): c5           8 i4 k2-arm64-stage3, recent: c2
#  9 i5 k1-arm64-stage1, recent: c5 c6         10 c5  11 c6
# 12 u1 untagged (the older version of a moved tag): c6
# 13 i6 k2-amd64-stage1, old: c7                14 c7
# 15 i7 k2-amd64-stage2, old: c8                16 c8
# 17 the layer cache (buildcache-amd64-1), old: its layers, which are not versions
k1=0123456789abcdef k2=fedcba9876543210
dg() { printf 'sha256:%064x' "$1"; }
mkdir -p "$tmp/bin" "$tmp/manifests" "$tmp/fx"
old=2026-12-01T00:00:00Z new=2026-12-22T12:00:00Z
export STAGES_NOW=1797984000 # 2026-12-23T00:00:00Z
while read -r vid tags updated; do
    jq -n --argjson id "$vid" --arg name "$(dg "$vid")" --arg tags "$tags" --arg u "$updated" '{id: $id, name: $name,
        url: "https://api.github.com/orgs/NatronGitHub/packages/container/natron-sdk-rockylinux9/versions/\($id)",
        package_html_url: "https://github.com/orgs/NatronGitHub/packages/container/package/natron-sdk-rockylinux9",
        created_at: $u, updated_at: $u, metadata: {package_type: "container",
        container: {tags: (if $tags == "-" then [] else ($tags | split(",")) end)}}}'
done <<EOF | jq -s . > "$tmp/fx/versions.json"
1 $k1-amd64-stage1 $old
2 - $old
3 - $old
4 foo $old
5 $k1-amd64-stage2,$k1-amd64 $new
6 - $new
7 $k1-20261222-9-amd64 $new
8 $k2-arm64-stage3 $new
9 $k1-arm64-stage1 $new
10 - $new
11 - $new
12 - $old
13 $k2-amd64-stage1 $old
14 - $old
15 $k2-amd64-stage2 $old
16 - $old
17 buildcache-amd64-1 $old
EOF
# manifest N CHILD...: the index N lists the images CHILD (L: a layer, as the layer cache does)
manifest() {
    local n=$1 c; shift
    for c in "$@"; do
        if [ "$c" = L ]; then
            jq -n --arg d "sha256:$(printf 'f%.0s' {1..64})" '{mediaType: "application/vnd.oci.image.layer.v1.tar+gzip", digest: $d}'
        else
            jq -n --arg d "$(dg "$c")" '{mediaType: "application/vnd.oci.image.manifest.v1+json", digest: $d}'
        fi
    done | jq -s '{schemaVersion: 2, mediaType: "application/vnd.oci.image.index.v1+json", manifests: .}' > "$tmp/manifests/$(dg "$n")"
}
manifest 1 2 3 4; manifest 5 6; manifest 7 10; manifest 8 3; manifest 9 10 11; manifest 12 11; manifest 13 14
manifest 15 16; manifest 17 L
for n in 2 3 4 6 10 11 14 16; do
    jq -n '{schemaVersion: 2, mediaType: "application/vnd.oci.image.manifest.v1+json", config: {}, layers: []}' > "$tmp/manifests/$(dg "$n")"
done
echo '{"total_count":1,"workflow_runs":[{"id":42,"status":"queued","name":"Linux SDK"}]}' > "$tmp/fx/runs-42"
api=orgs/NatronGitHub/packages/container/natron-sdk-rockylinux9/versions
runs=repos/NatronGitHub/Natron/actions/workflows/linux_sdk.yml/runs
# (the stubs' own variables, in single quotes)
# shellcheck disable=SC2016
{
    echo '#!/bin/bash'
    echo "fx='$tmp/fx' deleted='$tmp/deleted'"
    echo 'method=GET filter=. ep=""'
    echo '[ "$1" = api ] || { echo "gh stub: $*" >&2; exit 1; }; shift'
    echo 'while [ $# -gt 0 ]; do'
    echo '    case $1 in -X) method=$2; shift 2 ;; -H) shift 2 ;; --paginate) shift ;; --jq) filter=$2; shift 2 ;; *) ep=$1; shift ;; esac'
    echo 'done'
    echo 'out() { jq -r "$filter" "$1"; }'
    echo 'fail() { echo "gh: $1" >&2; exit 1; }'
    echo 'case $method:$ep in'
    echo 'GET:users/NatronGitHub) echo "{\"type\":\"Organization\"}" > "$fx/user"; out "$fx/user" ;;'
    echo "GET:$api?per_page=100) out \"\$fx/versions.json\" ;;"
    echo "GET:$runs?status=*)"
    echo '    [ -z "${GH_NO_RUNS:-}" ] || fail "Server Error (HTTP 500)"'
    echo '    s=${ep#*status=}; s=${s%%&*}'
    echo '    if [ "${GH_RUN_STATUS:-}" = "$s" ]; then out "$fx/runs-42"; else echo "{\"total_count\":0,\"workflow_runs\":[]}" > "$fx/none"; out "$fx/none"; fi ;;'
    echo "DELETE:$api/*)"
    echo '    [ -z "${GH_REFUSE:-}" ] || fail "Forbidden (HTTP 403)"'
    echo '    [ -z "${GH_RATE:-}" ] || fail "API rate limit exceeded for installation ID 1. (HTTP 403)"'
    echo '    [ "${GH_GONE:-}" != "${ep##*/}" ] || fail "Not Found (HTTP 404)"'
    echo '    echo "${ep##*/}" >> "$deleted" ;;'
    echo '*) fail "stub: $method $ep" ;;'
    echo 'esac'
} > "$tmp/bin/gh"
# shellcheck disable=SC2016
{
    echo '#!/bin/bash'
    echo 'url=${!#}'
    echo 'case $url in'
    echo "*/token\\?*) [ -z \"\${NO_TOKEN:-}\" ] || exit 22; [ -z \"\${NULL_TOKEN:-}\" ] || { echo '{}'; exit 0; }; echo '{\"token\":\"t\"}' ;;"
    echo "*/manifests/*) cat '$tmp/manifests/'\"\${url##*/}\" 2> /dev/null || exit 22 ;;"
    echo "*/blobs/*) cat '$tmp/blobs/'\"\${url##*/}\" 2> /dev/null || exit 22 ;;"
    echo '*) exit 22 ;;'
    echo 'esac'
} > "$tmp/bin/curl"
chmod +x "$tmp/bin/gh" "$tmp/bin/curl"
ds() { : > "$tmp/deleted"; env -u GITHUB_REPOSITORY_OWNER -u GITHUB_REPOSITORY PATH="$tmp/bin:$PATH" "$script" delete-stages "$@" 2>&1; }
# "<status> <the ids deleted, in order>"
dsx() { local s=0; ds -x "$@" > "$tmp/out" || s=$?; echo "$s $(tr '\n' ' ' < "$tmp/deleted" | sed 's/ $//')"; }
# the output without the progress lines (stderr)
dsq() { ds "$@" | grep -Ev '^(reading the manifests of |  [0-9]+/)'; }
unset GITHUB_RUN_ID
check "delete-stages: a dry run, of KEY and of the stages 2 days old, children first" "kept 8 $(dg 8) $k2-arm64-stage3 (not of $k1, and less than 2 days old)
would delete 2 $(dg 2) (untagged, of $k1-amd64-stage1)
would delete 1 $(dg 1) $k1-amd64-stage1
would delete 9 $(dg 9) $k1-arm64-stage1
would delete 14 $(dg 14) (untagged, of $k2-amd64-stage1)
would delete 13 $(dg 13) $k2-amd64-stage1
would delete 16 $(dg 16) (untagged, of $k2-amd64-stage2)
would delete 15 $(dg 15) $k2-amd64-stage2
7 package versions (dry run: -x deletes them), 0 left for the next prune" "$(dsq -d 2 "$k1")"
# the progress, on stderr: every version counted once, a line at the end (not a terminal)
check "delete-stages: the progress on stderr, stdout unchanged" "reading the manifests of 17 package versions...
  17/17 package versions read
kept 8 $(dg 8) $k2-arm64-stage3 (not of $k1, and less than 2 days old)" \
    "$(env -u GITHUB_REPOSITORY_OWNER -u GITHUB_REPOSITORY PATH="$tmp/bin:$PATH" "$script" delete-stages -d 2 "$k1" 2>&1 > /dev/null)
$(env -u GITHUB_REPOSITORY_OWNER -u GITHUB_REPOSITORY PATH="$tmp/bin:$PATH" "$script" delete-stages -d 2 "$k1" 2> /dev/null | head -1)"
check "delete-stages: nothing to delete, 0 stages left" "0 package versions (dry run: -x deletes them), 0 left for the next prune" \
    "$(ds 0000000000000000 | tail -1)"
check "delete-stages: a dry run deletes nothing" "" "$(cat "$tmp/deleted")"
# kept: c2 (i4, a kept stage, lists it), c4 (a tag of its own), c5 (a final image lists it), c6
# (an untagged index lists it), the layer cache (no stage tag)
check "delete-stages: KEY and the old stages; what a kept version lists is kept" "0 2 1 9 14 13 16 15" "$(dsx -d 2 "$k1")"
check "delete-stages: KEY only" "0 2 1 9" "$(dsx "$k1")"
check "delete-stages: the old stages only" "0 2 1 14 13 16 15" "$(dsx -d 2)"
check "delete-stages: every stage, each version once" "0 2 3 1 8 9 14 13 16 15" "$(dsx)"
# the final image 7 also lists the stage 8: 8 is kept, and so is its child c2
manifest 7 10 8
check "delete-stages: a stage that a kept version lists is kept, with its children" "0 2 1 9 14 13 16 15 1" \
    "$(dsx) $(grep -c "kept 8 $(dg 8) $k2-arm64-stage3: a kept version lists it" "$tmp/out")"
manifest 7 10
# at most MAX versions, whole stages: i1 and its two children, then the 4 other stages are left
check "delete-stages: at most MAX versions, whole stages" "0 2 3 1 1 1" \
    "$(dsx -n 3) $(grep -c '4 stage images left for the next prune' "$tmp/out") $(grep -c '^3 package versions, 4 left for the next prune$' "$tmp/out")"
check "delete-stages: the first stage even if it has more than MAX versions" "0 2 3 1" "$(dsx -n 1)"
check "delete-stages: MAX large enough, nothing left" "0 2 3 1 8 9 14 13 16 15 0" "$(dsx -n 9) $(grep -c 'stage images left for the next prune' "$tmp/out" || true)"
check "delete-stages: MAX not a positive number" "2" "$(ds -x -n 0 > /dev/null; echo $?)"
check "delete-stages: not a key" "2" "$(ds -x 0123 > /dev/null; echo $?)"
check "delete-stages: not a number of days" "2" "$(ds -x -d 2d > /dev/null; echo $?)"
check "delete-stages: a version already gone (404) counts as deleted" "0 2 1 8 9 14 13 16 15" "$(GH_GONE=3 dsx)"
s=0; out=$(GH_REFUSE=1 ds -x) || s=$?
check "delete-stages: a refused deletion fails, with gh's message" "1 1" "$s $(grep -c 'HTTP 403' <<< "$out")"
s=0; out=$(GH_RATE=1 ds -x) || s=$?
check "delete-stages: a rate-limited deletion fails, without the token hint" "1 1 0" \
    "$s $(grep -c 'rate limited' <<< "$out") $(grep -c 'delete:packages' <<< "$out" || true)"
check "delete-stages: no registry token, nothing deleted" "1 " "$(NO_TOKEN=1 dsx)"
check "delete-stages: a token response without a token, nothing deleted" "1 " "$(NULL_TOKEN=1 dsx)"
check "delete-stages: the runs can't be listed, nothing deleted" "1 " "$(GH_NO_RUNS=1 dsx)"
check "delete-stages: a dry run doesn't read the runs" "0" "$(GH_NO_RUNS=1 ds > /dev/null; echo $?)"
# another linux_sdk.yml run (42) is queued or in progress; GITHUB_RUN_ID, the run itself
check "delete-stages: another run is queued, nothing deleted" "0  1" "$(GH_RUN_STATUS=queued dsx) $(grep -c 'run 42 is queued' "$tmp/out")"
check "delete-stages: another run is waiting, nothing deleted" "0 " "$(GH_RUN_STATUS=waiting dsx)"
check "delete-stages: the run itself doesn't count" "0 2 3 1 8 9 14 13 16 15" "$(GITHUB_RUN_ID=42 GH_RUN_STATUS=in_progress dsx)"
mv "$tmp/manifests/$(dg 8)" "$tmp/i4"
check "delete-stages: a stage whose manifest can't be read, nothing deleted" "1 " "$(dsx)"
mv "$tmp/i4" "$tmp/manifests/$(dg 8)"
mv "$tmp/manifests/$(dg 12)" "$tmp/u1"
check "delete-stages: a kept untagged index whose manifest can't be read, nothing deleted" "1 " "$(dsx -d 2)"
mv "$tmp/u1" "$tmp/manifests/$(dg 12)"
mv "$tmp/manifests/$(dg 7)" "$tmp/i3"
check "delete-stages: a kept final image whose manifest can't be read, nothing deleted" "1 " "$(dsx "$k1")"
mv "$tmp/i3" "$tmp/manifests/$(dg 7)"
# the qt6 flavour's stages (:qt6-<key>-<arch>-stage<N>, its image key): 18, old, with its child 19
cp "$tmp/fx/versions.json" "$tmp/versions-qt5.json"
jq --arg n18 "$(dg 18)" --arg n19 "$(dg 19)" --arg t "qt6-$k1-amd64-stage1" --arg u "$old" \
    '. + [(.[0] | .id = 18 | .name = $n18 | .metadata.container.tags = [$t] | .created_at = $u | .updated_at = $u),
          (.[1] | .id = 19 | .name = $n19 | .created_at = $u | .updated_at = $u)]' \
    "$tmp/versions-qt5.json" > "$tmp/fx/versions.json"
manifest 18 19
jq -n '{schemaVersion: 2, mediaType: "application/vnd.oci.image.manifest.v1+json", config: {}, layers: []}' > "$tmp/manifests/$(dg 19)"
check "delete-stages: a qt6 KEY, only its stages" "0 19 18" "$(dsx "qt6-$k1")"
check "delete-stages: a qt5 KEY leaves the qt6 stages of the same key" "0 2 1 9" "$(dsx "$k1")"
check "delete-stages: the old stages, qt6 ones included" "0 2 1 14 13 16 15 19 18" "$(dsx -d 2)"
check "delete-stages: not an image key (qt5-)" "2" "$(ds -x "qt5-$k1" > /dev/null; echo $?)"
mv "$tmp/versions-qt5.json" "$tmp/fx/versions.json"

# delete-unsourced: the SDK images without the label org.natrongithub.sdk.sources (the config
# blob B90 has none, B91 has it); A: an attestation (platform unknown/unknown)
# 21 k1, an index: 22 23A     22 k1-20261222-9-amd64,k1-amd64: B91     23 untagged
# 31 k2, an index: 32 33A     32 k2-20261201-5-amd64,k2-amd64: B90     33 untagged
# 41 qt6-k1-20261202-7-arm64: B90                                       42 k1-arm64, an index: 43
# 43 untagged: B90            51 latest: 22     61 k2-arm64-stage1: 62 (B90)     71 foo,k2-arm64: 62
cp "$tmp/fx/versions.json" "$tmp/versions-stages.json"
while read -r vid tags; do
    jq -n --argjson id "$vid" --arg name "$(dg "$vid")" --arg tags "$tags" --arg u "$old" '{id: $id, name: $name,
        created_at: $u, updated_at: $u, metadata: {package_type: "container",
        container: {tags: (if $tags == "-" then [] else ($tags | split(",")) end)}}}'
done <<EOF2 | jq -s . > "$tmp/fx/versions.json"
21 $k1
22 $k1-20261222-9-amd64,$k1-amd64
23 -
31 $k2
32 $k2-20261201-5-amd64,$k2-amd64
33 -
41 qt6-$k1-20261202-7-arm64
42 $k1-arm64
43 -
51 latest
61 $k2-arm64-stage1
62 -
71 foo,$k2-arm64
EOF2
mkdir -p "$tmp/blobs"
echo '{"config":{"Labels":{"foo":"bar"}}}' > "$tmp/blobs/$(dg 90)"
echo '{"config":{"Labels":{"org.natrongithub.sdk.sources":"/opt/Natron-sdk/SOURCES.txt: ..."}}}' > "$tmp/blobs/$(dg 91)"
image() { jq -n --arg c "$(dg "$2")" '{schemaVersion: 2, mediaType: "application/vnd.oci.image.manifest.v1+json", config: {digest: $c}, layers: []}' > "$tmp/manifests/$(dg "$1")"; }
attested() { # attested N IMAGE ATTESTATION: the index N of an image and its attestation
    jq -n --arg i "$(dg "$2")" --arg a "$(dg "$3")" '{schemaVersion: 2, mediaType: "application/vnd.oci.image.index.v1+json", manifests: [
        {mediaType: "application/vnd.oci.image.manifest.v1+json", digest: $a, platform: {os: "unknown", architecture: "unknown"}},
        {mediaType: "application/vnd.oci.image.manifest.v1+json", digest: $i, platform: {os: "linux", architecture: "amd64"}}]}' > "$tmp/manifests/$(dg "$1")"
}
attested 21 22 23; attested 31 32 33; manifest 42 43; manifest 51 22; manifest 61 62; manifest 71 62
image 22 91; image 32 90; image 41 90; image 43 90; image 62 90
jq -n '{schemaVersion: 2, mediaType: "application/vnd.oci.image.manifest.v1+json", config: {}, layers: []}' > "$tmp/manifests/$(dg 23)"
cp "$tmp/manifests/$(dg 23)" "$tmp/manifests/$(dg 33)"
dun() { : > "$tmp/deleted"; env -u GITHUB_REPOSITORY_OWNER -u GITHUB_REPOSITORY PATH="$tmp/bin:$PATH" "$script" delete-unsourced "$@" 2>&1; }
dux() { local s=0; dun -x "$@" > "$tmp/out" || s=$?; echo "$s $(tr '\n' ' ' < "$tmp/deleted" | sed 's/ $//')"; }
check "delete-unsourced: a dry run, kept the labelled and the pinned, an index's attestation with it" "kept 21 $(dg 21) $k1 (has the label org.natrongithub.sdk.sources)
kept 22 $(dg 22) $k1-20261222-9-amd64,$k1-amd64 (has the label org.natrongithub.sdk.sources)
kept 41 $(dg 41) qt6-$k1-20261202-7-arm64 (pinned)
kept 42 $(dg 42) $k1-arm64 (pinned)
would delete 33 $(dg 33) (untagged, of $k2)
would delete 31 $(dg 31) $k2
would delete 32 $(dg 32) $k2-20261201-5-amd64,$k2-amd64
3 package versions (dry run: -x deletes them), 0 left for the next prune" \
    "$(dun -k "$(dg 41)" -k "$(dg 43)" | grep -Ev '^(reading the manifests of |  [0-9]+/)')"
check "delete-unsourced: a dry run deletes nothing" "" "$(cat "$tmp/deleted")"
check "delete-unsourced: children first; latest, the stages and the other tags kept" "0 33 31 32" "$(dux -k "$(dg 41)" -k "$(dg 43)")"
check "delete-unsourced: -k of something else, nothing pinned" "0 33 31 32 41 43 42" "$(dux -k "$(dg 99)")"
check "delete-unsourced: -x without -k refuses, nothing deleted" "2 " "$(dux)"
check "delete-unsourced: -k is a digest" "2" "$(dun -k 0123 > /dev/null; echo $?)"
check "delete-unsourced: no KEY" "2" "$(dun "$k1" > /dev/null; echo $?)"
check "delete-unsourced: no -d" "2" "$(dun -d 2 > /dev/null; echo $?)"
check "delete-stages: no -k" "2" "$(ds -k "$(dg 41)" > /dev/null; echo $?)"
mv "$tmp/blobs/$(dg 90)" "$tmp/b90"
check "delete-unsourced: an image whose config can't be read, nothing deleted" "1 " "$(dux -k "$(dg 99)")"
mv "$tmp/b90" "$tmp/blobs/$(dg 90)"
# 41, an image manifest without a config (another kind of manifest): it can't say the label is missing
cp "$tmp/manifests/$(dg 41)" "$tmp/m41"
jq -n '{schemaVersion: 2, mediaType: "application/vnd.oci.image.manifest.v1+json", config: {}, layers: []}' > "$tmp/manifests/$(dg 41)"
check "delete-unsourced: a manifest with no image for a platform and no config, nothing deleted" "1  1" \
    "$(dux -k "$(dg 99)") $(grep -c 'nothing deleted' "$tmp/out")"
mv "$tmp/m41" "$tmp/manifests/$(dg 41)"
mv "$tmp/versions-stages.json" "$tmp/fx/versions.json"

# the flavours (SDK_FLAVOUR): qt5, the default, keeps the names of before; qt6 has its own key,
# platform field, ids and image tags, and each one ignores the lines of the other
key6=$(SDK_FLAVOUR=qt6 "$script" key)
check "flavour: the default, RB-2.6's" "qt5" "$(env -u SDK_FLAVOUR "$script" flavour)"
# the default flavour is the branch's (natron_sdk_flavour): qt6 after RB-2.6, of SDK_BRANCH or of the branch of the run
check "flavour: RB-2.7's (SDK_BRANCH)" "qt6" "$(env -u SDK_FLAVOUR SDK_BRANCH=RB-2.7 "$script" flavour)"
check "flavour: RB-2.7's (a push)" "qt6" "$(env -u SDK_FLAVOUR -u SDK_BRANCH -u GITHUB_BASE_REF GITHUB_REF_NAME=RB-2.7 "$script" flavour)"
check "flavour: a v2.6 tag's" "qt5" "$(env -u SDK_FLAVOUR -u SDK_BRANCH -u GITHUB_BASE_REF GITHUB_REF_NAME=v2.6.1 "$script" flavour)"
# the pins of a flavour that isn't the branch's are those of the flavour's branch, unless SDK_BRANCH says
check "branch: qt6 on RB-2.6, RB-2.7's lines" "RB-2.7" "$(env -u SDK_BRANCH -u GITHUB_BASE_REF GITHUB_REF_NAME=RB-2.6 SDK_FLAVOUR=qt6 "$script" branch)"
check "branch: qt5 on RB-2.7, RB-2.6's lines" "RB-2.6" "$(env -u SDK_BRANCH -u GITHUB_BASE_REF GITHUB_REF_NAME=RB-2.7 SDK_FLAVOUR=qt5 "$script" branch)"
check "branch: qt6 on RB-2.8, its own lines" "RB-2.8" "$(env -u SDK_BRANCH -u GITHUB_BASE_REF GITHUB_REF_NAME=RB-2.8 SDK_FLAVOUR=qt6 "$script" branch)"
check "branch: qt6, SDK_BRANCH=RB-2.6 is kept" "RB-2.6" "$(SDK_BRANCH=RB-2.6 SDK_FLAVOUR=qt6 "$script" branch)"
# a command that doesn't depend on the flavour runs without release-ref.sh (a sparse checkout of
# the script and the sdk_pins.sh that it sources)
mkdir -p "$tmp/alone" && cp "$script" "$(dirname "$script")/sdk_pins.sh" "$tmp/alone/"
check "docker-arch: without SDK_FLAVOUR nor release-ref.sh" "amd64" "$(env -u SDK_FLAVOUR -u SDK_BRANCH "$tmp/alone/linux_sdk.sh" docker-arch x86_64)"
# the plug-in repositories' jobs check out this script with linux_sdk_hash.sh and tools/sdk-pins.txt
# only (a git checkout: linux_sdk_hash.sh reads its tree), and set SDK_BRANCH: they read the qt5 pins
mkdir -p "$tmp/sparse/.github/workflows" && cp "$script" "$(dirname "$script")/linux_sdk_hash.sh" "$(dirname "$script")/sdk_pins.sh" "$tmp/sparse/.github/workflows/"
git -C "$tmp/sparse" init -q && git -C "$tmp/sparse" add . &&
    git -C "$tmp/sparse" -c user.name=t -c user.email=t@t -c commit.gpgsign=false commit -q -m sparse
echo "RB-2.6 linux-aarch64 $id $digest" > "$tmp/sparse-pins"
check "without release-ref.sh: the qt5 flavour" "qt5" "$(env -u SDK_FLAVOUR SDK_BRANCH=RB-2.6 "$tmp/sparse/.github/workflows/linux_sdk.sh" flavour 2>&1)"
check "without release-ref.sh: pin any, SDK_BRANCH=RB-2.6" "$id $digest" \
    "$(env -u SDK_FLAVOUR SDK_BRANCH=RB-2.6 SDK_PINS="$tmp/sparse-pins" "$tmp/sparse/.github/workflows/linux_sdk.sh" pin aarch64 any 2>&1)"
check "flavour: not qt5 or qt6" "2" "$(SDK_FLAVOUR=qt7 "$script" flavour > /dev/null 2>&1 || echo $?)"
check "flavour: qt5 and qt6 keys differ" "yes" "$([ "$key" != "$key6" ] && echo yes)"
check "image-key: qt5, qt6" "$key qt6-$key6" "$("$script" image-key) $(SDK_FLAVOUR=qt6 "$script" image-key)"
check "platform and prefix: qt5" "linux-x86_64 natron-sdk-linux-x86_64-" "$("$script" platform x86_64) $("$script" prefix x86_64)"
check "platform and prefix: qt6" "linux-qt6-aarch64 natron-sdk-linux-qt6-aarch64-" \
    "$(SDK_FLAVOUR=qt6 "$script" platform aarch64) $(SDK_FLAVOUR=qt6 "$script" prefix aarch64)"
id6=natron-sdk-linux-qt6-aarch64-$key6-20261217-42
printf '%s\n' "RB-2.6 linux-qt6-aarch64 $id6 $digest" "RB-2.6 linux-aarch64 $id $digest" > "$SDK_PINS"
check "pin: qt5 ignores the qt6 line" "$id $digest" "$("$script" pin aarch64)"
check "pin: qt6 takes its own line" "$id6 $digest" "$(SDK_FLAVOUR=qt6 "$script" pin aarch64)"
echo "RB-2.6 linux-aarch64 $id $digest" > "$SDK_PINS"
check "pin: qt6, only a qt5 line" "status 1" "$(SDK_FLAVOUR=qt6 pin aarch64 | tail -1)"
check "check: a qt6 id, flavour qt6" "0" "$(SDK_FLAVOUR=qt6 "$script" check aarch64 "$id6" > /dev/null 2>&1; echo $?)"
check "check: a qt6 id, flavour qt5" "1" "$("$script" check aarch64 "$id6" > /dev/null 2>&1; echo $?)"
check "check: a qt5 id, flavour qt6" "1" "$(SDK_FLAVOUR=qt6 "$script" check aarch64 "$id" > /dev/null 2>&1; echo $?)"
check "tag: qt6" "qt6-$key6-20261217-42-arm64" "$(SDK_FLAVOUR=qt6 "$script" tag aarch64 "$id6")"
check "tag: a qt5 id, flavour qt6" "2" "$(SDK_FLAVOUR=qt6 "$script" tag aarch64 "$id" > /dev/null 2>&1 || echo $?)"
# a commit that changes only a file of the other flavour keeps the key (a throw-away commit of
# HEAD's tree with one more file, made in a temporary index: nothing in the checkout changes)
fake_commit() { # PATH: HEAD's tree with a new file PATH
    local idx=$tmp/index blob tree
    blob=$(echo "a change" | git -C "$root" hash-object -w --stdin)
    GIT_INDEX_FILE=$idx git -C "$root" read-tree HEAD
    GIT_INDEX_FILE=$idx git -C "$root" update-index --add --cacheinfo "100644,$blob,$1"
    tree=$(GIT_INDEX_FILE=$idx git -C "$root" write-tree)
    rm -f "$idx"
    echo "test" | git -C "$root" -c user.name=t -c user.email=t@t commit-tree "$tree" -p HEAD
}
root=$(cd "$(dirname "$script")/../.." && pwd)
c=$(fake_commit tools/jenkins/include/scripts/pkg/pyside6.sh)
check "key: a qt6 file changes the qt6 key, not the qt5 one" "$key changed" \
    "$("$script" key "$c") $([ "$(SDK_FLAVOUR=qt6 "$script" key "$c")" != "$key6" ] && echo changed)"
c=$(fake_commit tools/jenkins/include/patches/Qt5/test.patch)
check "key: a qt5 patch changes the qt5 key, not the qt6 one" "$key6 changed" \
    "$(SDK_FLAVOUR=qt6 "$script" key "$c") $([ "$("$script" key "$c")" != "$key" ] && echo changed)"
c=$(fake_commit tools/jenkins/include/scripts/pkg/test.sh)
check "key: a shared file changes both keys" "changed changed" \
    "$([ "$("$script" key "$c")" != "$key" ] && echo changed) $([ "$(SDK_FLAVOUR=qt6 "$script" key "$c")" != "$key6" ] && echo changed)"

# linux_sdk.sh and macos_sdk.sh each parse tools/sdk-pins.txt (pin, branch): two copies, so that
# the plug-in repositories' jobs check out one script. They must choose the same line, and fail on
# the same pin files: the same pin file for both, with the Linux platform and id of each line
# turned into macOS's (aarch64 is arm64 there), gives the same status and the same "ID SUM" with
# the same rewriting. "any": the definition keys differ, and only the parsing is compared.
mac=$(dirname "$script")/macos_sdk.sh
to_mac() { sed -e 's/natron-sdk-linux/natron-sdk-macos/g' -e 's/ linux\(-qt6\)*-/ macos\1-/g' -e 's/aarch64/arm64/g'; }
both_pin() { # NAME [ENV ARGUMENTS...]: compare the two scripts' "pin aarch64 any" on $SDK_PINS
    local name=$1 l m; shift
    to_mac < "$SDK_PINS" > "$tmp/mac-pins"
    l=$(env "$@" "$script" pin aarch64 any 2> /dev/null; echo "status $?")
    m=$(env "$@" SDK_PINS="$tmp/mac-pins" "$mac" pin arm64 any 2> /dev/null; echo "status $?")
    check "pin parsing, Linux and macOS: $name" "$(to_mac <<< "$l")" "$m"
}
id5=natron-sdk-linux-aarch64-$key-20261214-1
: > "$SDK_PINS"; both_pin "no line"
echo "RB-2.6 linux-aarch64 $id5 $digest" > "$SDK_PINS"; both_pin "the line of the branch"
printf '%s\n' "RB-2.7 linux-aarch64 $id5 $digest" "RB-2.6 linux-x86_64 $id5 $digest" "RB-2.6 linux-aarch64 $id $digest" > "$SDK_PINS"
both_pin "another branch's and another arch's lines first"
both_pin "SDK_BRANCH RB-2.7" SDK_BRANCH=RB-2.7
both_pin "a branch without a line" SDK_BRANCH=RB-2.8
both_pin "SDK_BRANCH not a release branch" SDK_BRANCH=master
printf '%s\n' "RB-2.6 linux-aarch64 $id $digest" "RB-2.6 linux-aarch64 $id5 $digest" > "$SDK_PINS"; both_pin "two lines"
echo "RB-2.6 linux-aarch64 $id sha256:$digest" > "$SDK_PINS"; both_pin "a digest with its sha256: prefix"
echo "RB-2.6 linux-aarch64 $id" > "$SDK_PINS"; both_pin "no digest"
echo "RB-2.6 linux-aarch64 natron-sdk-linux-aarch64-$key $digest" > "$SDK_PINS"; both_pin "an id without date and run"
echo "RB-2.6 linux-aarch64 natron-sdk-linux-x86_64-$key-20261214-1 $digest" > "$SDK_PINS"; both_pin "the id of another arch"
printf '%s\n' "RB-2.6 linux-qt6-aarch64 $id6 $digest" "RB-2.6 linux-aarch64 $id5 $digest" > "$SDK_PINS"
both_pin "qt5 ignores the qt6 line"
both_pin "qt6 takes its own line" SDK_FLAVOUR=qt6
echo "RB-2.6 linux-qt6-aarch64 $id5 $digest" > "$SDK_PINS"; both_pin "a qt5 id on the qt6 line" SDK_FLAVOUR=qt6
# without SDK_BRANCH: the branch of the run (or of Global/Macros.h), and the flavour's branch
printf '%s\n' "RB-2.6 linux-aarch64 $id5 $digest" "RB-2.7 linux-qt6-aarch64 $id6 $digest" "RB-2.7 linux-aarch64 $id $digest" > "$SDK_PINS"
for vars in "GITHUB_REF_NAME=RB-2.6" "GITHUB_REF_NAME=RB-2.7" "GITHUB_BASE_REF=RB-2.7" "GITHUB_REF_NAME=RB-2.6 SDK_FLAVOUR=qt6" "GITHUB_REF_NAME=RB-2.7 SDK_FLAVOUR=qt5"; do
    # shellcheck disable=SC2086 # one word per variable
    both_pin "$vars, no SDK_BRANCH" -u SDK_BRANCH -u SDK_FLAVOUR $vars
    # shellcheck disable=SC2086
    check "branch, Linux and macOS: $vars" "$(env -u SDK_BRANCH -u SDK_FLAVOUR $vars "$script" branch 2>&1)" \
        "$(env -u SDK_BRANCH -u SDK_FLAVOUR $vars "$mac" branch 2>&1)"
done

# one copy of the pin code: sdk_pins.sh, which both scripts source (neither defines its functions,
# nor reads tools/sdk-pins.txt or checks an id or a key itself)
for f in "$script" "$mac"; do
    check "$(basename "$f") sources sdk_pins.sh" 1 "$(grep -c '^\. .*/sdk_pins\.sh"$' "$f")"
    check "$(basename "$f") has no copy of sdk_pins.sh's code" "" \
        "$(grep -nE '^ *(release_ref|tree_branch|branch|sdk_flavour|sdk_pin_line|sdk_id_key|sdk_fresh) *\(\)|-v b=|is stale: it was built|is not a .* SDK id \(|has more than one .* line: keep one' "$f")"
done

if [ "$failed" = 0 ]; then echo "all passed"; else echo "some failed"; fi
exit "$failed"
