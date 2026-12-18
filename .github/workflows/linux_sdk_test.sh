#!/bin/bash
# Unit test of linux_sdk.sh without GitHub: pin (missing, duplicate, malformed, stale and current
# pins, another branch's, and any), branch, check, image, tag, docker-arch and the flavours (keys,
# platforms, ids, tags, pins). Run it after changing linux_sdk.sh:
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
# a command that doesn't depend on the flavour runs without release-ref.sh (a sparse checkout)
mkdir -p "$tmp/alone" && cp "$script" "$tmp/alone/"
check "docker-arch: without SDK_FLAVOUR nor release-ref.sh" "amd64" "$(env -u SDK_FLAVOUR -u SDK_BRANCH "$tmp/alone/linux_sdk.sh" docker-arch x86_64)"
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

if [ "$failed" = 0 ]; then echo "all passed"; else echo "some failed"; fi
exit "$failed"
