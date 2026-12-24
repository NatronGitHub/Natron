#!/bin/bash
# Unit test of linux_sdk.sh without GitHub: pin (missing, duplicate, malformed, stale and current
# pins, another branch's, and any), branch, check, image, tag, docker-arch and delete-stages (stub
# gh and curl). Run it after changing linux_sdk.sh:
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

# delete-stages, with stub gh and curl: the package versions "<id> <digest> <tags>" and the
# children of each index (a child of i1 that has a tag of its own, one shared with i4, and the
# child of an index that has a final tag too)
k1=0123456789abcdef k2=fedcba9876543210
mkdir -p "$tmp/bin" "$tmp/manifests"
printf '%s\t%s\t%s\n' 1 sha256:i1 "$k1-amd64-stage1" 2 sha256:c1 "" 3 sha256:c2 "" 4 sha256:c4 foo \
    5 sha256:i2 "$k1-amd64-stage2,$k1-amd64" 6 sha256:c3 "" 7 sha256:i3 "$k1-amd64" \
    8 sha256:i4 "$k2-arm64-stage3" > "$tmp/versions"
echo '{"manifests":[{"digest":"sha256:c1"},{"digest":"sha256:c2"},{"digest":"sha256:c4"}]}' > "$tmp/manifests/sha256:i1"
echo '{"manifests":[{"digest":"sha256:c3"}]}' > "$tmp/manifests/sha256:i2"
echo '{"manifests":[{"digest":"sha256:c2"}]}' > "$tmp/manifests/sha256:i4"
api=orgs/NatronGitHub/packages/container/natron-sdk-rockylinux9/versions
# (the stubs' own variables, in single quotes)
# shellcheck disable=SC2016
{
    echo '#!/bin/bash'
    echo 'case "$*" in'
    echo '"api users/NatronGitHub --jq .type") echo Organization ;;'
    echo "\"api --paginate $api?per_page=100 \"*) cat '$tmp/versions' ;;"
    echo "\"api -X DELETE $api/\"*)"
    echo '    [ -z "${GH_REFUSE:-}" ] || { echo "gh: Forbidden (HTTP 403)" >&2; exit 1; }'
    echo '    [ "${GH_GONE:-}" != "${4##*/}" ] || { echo "gh: Not Found (HTTP 404)" >&2; exit 1; }'
    echo "    echo \"\${4##*/}\" >> '$tmp/deleted' ;;"
    echo '*) echo "gh stub: $*" >&2; exit 1 ;;'
    echo 'esac'
} > "$tmp/bin/gh"
# shellcheck disable=SC2016
{
    echo '#!/bin/bash'
    echo 'url=${!#}'
    echo 'case $url in'
    echo "*/token\\?*) [ -z \"\${NO_TOKEN:-}\" ] || exit 22; [ -z \"\${NULL_TOKEN:-}\" ] || { echo '{}'; exit 0; }; echo '{\"token\":\"t\"}' ;;"
    echo "*/manifests/*) cat '$tmp/manifests/'\"\${url##*/}\" 2> /dev/null || exit 22 ;;"
    echo '*) exit 22 ;;'
    echo 'esac'
} > "$tmp/bin/curl"
chmod +x "$tmp/bin/gh" "$tmp/bin/curl"
ds() { : > "$tmp/deleted"; env -u GITHUB_REPOSITORY_OWNER PATH="$tmp/bin:$PATH" "$script" delete-stages "$@" 2>&1; }
check "delete-stages: a dry run lists the stage-only versions, their untagged children first" "would delete 2 sha256:c1 (untagged, of $k1-amd64-stage1)
would delete 3 sha256:c2 (untagged, of $k1-amd64-stage1)
would delete 1 sha256:i1 $k1-amd64-stage1
would delete 8 sha256:i4 $k2-arm64-stage3
4 package versions (dry run: -x deletes them)" "$(ds)"
check "delete-stages: a dry run deletes nothing" "" "$(cat "$tmp/deleted")"
# c2 is also a child of i4, another key's stage, kept: so is c2
check "delete-stages: one key, a child that a kept stage shares is kept" "2 1" "$(ds -x "$k1" > /dev/null; tr '\n' ' ' < "$tmp/deleted" | sed 's/ $//')"
check "delete-stages: every key, each version once" "2 3 1 8" "$(ds -x > /dev/null; tr '\n' ' ' < "$tmp/deleted" | sed 's/ $//')"
check "delete-stages: not a key" "2" "$(ds -x 0123 > /dev/null; echo $?)"
# (3 is gone: the others are deleted, and the run succeeds)
check "delete-stages: a version already gone (404) counts as deleted" "0 2 1 8" \
    "$(GH_GONE=3 ds -x > /dev/null; echo "$? $(tr '\n' ' ' < "$tmp/deleted" | sed 's/ $//')")"
s=0; out=$(GH_REFUSE=1 ds -x) || s=$?
check "delete-stages: a refused deletion fails, with gh's message" "1 1" "$s $(grep -c 'HTTP 403' <<< "$out")"
check "delete-stages: no registry token, nothing deleted" "1 " "$(NO_TOKEN=1 ds -x > /dev/null; echo "$? $(cat "$tmp/deleted")")"
check "delete-stages: a token response without a token, nothing deleted" "1 " "$(NULL_TOKEN=1 ds -x > /dev/null; echo "$? $(cat "$tmp/deleted")")"
mv "$tmp/manifests/sha256:i4" "$tmp/i4"
check "delete-stages: an index whose manifest can't be read is kept, with its children" "2 3 1" \
    "$(ds -x > /dev/null; tr '\n' ' ' < "$tmp/deleted" | sed 's/ $//')"
mv "$tmp/i4" "$tmp/manifests/sha256:i4"
mv "$tmp/manifests/sha256:i2" "$tmp/i2"
check "delete-stages: a kept stage whose manifest can't be read: nothing deleted" "1 " "$(ds -x > /dev/null; echo "$? $(cat "$tmp/deleted")")"
mv "$tmp/i2" "$tmp/manifests/sha256:i2"

if [ "$failed" = 0 ]; then echo "all passed"; else echo "some failed"; fi
exit "$failed"
