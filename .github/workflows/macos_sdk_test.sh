#!/bin/bash
# Unit test of macos_sdk.sh without GitHub: pin (missing, duplicate, malformed, stale and current
# pins, another branch's: sdk_pins.sh, which linux_sdk_test.sh tests through linux_sdk.sh too),
# branch, the flavours (keys, platforms, ids, pins), where (the macos-sdk
# release, or the run of an artifact), download of an artifact (a fake gh: checked against a
# SHA-256, or the artifact's own .sha256; never one of a fork's run), and the commands that run
# without macos_sdk_definition.sh and release-ref.sh (the plug-in repositories' sparse checkouts).
# Run it after changing macos_sdk.sh:
# .github/workflows/macos_sdk_test.sh
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/macos_sdk.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
export SDK_PINS=$tmp/pins SDK_BRANCH=RB-2.6 SDK_RELEASE_ASSETS=$tmp/assets SDK_RELEASE_NOW=1796040000

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"; printf '  expected:\n%s\n  actual:\n%s\n' "$2" "$3"
        failed=1
    fi
}
# the status and the first word of the output (the error marker or the id)
pin() { "$script" pin "$1" 2>&1 | head -1 | cut -c1-40; echo "status ${PIPESTATUS[0]}"; }

key=$("$script" key)
sum=$(printf '%064d' 1)
id=natron-sdk-macos-arm64-$key-20261214-123456789

: > "$SDK_PINS"
check "pin: no line, an error" "::error::tools/sdk-pins.txt pins no macO
status 1" "$(pin arm64)"
echo "RB-2.6 macos-arm64 $id $sum" > "$SDK_PINS"
check "pin: the current definition" "$id $sum" "$("$script" pin arm64)"
check "pin: another arch is not pinned" "status 1" "$(pin x86_64 | tail -1)"
# the lines of the other branches are ignored: RB-2.6's, of any key, whatever comes first
printf '%s\n' "RB-2.7 macos-arm64 natron-sdk-macos-arm64-0123456789abcdef-20261214-1 $sum" "RB-2.6 macos-arm64 $id $sum" > "$SDK_PINS"
check "pin: the line of this branch, another branch's ignored" "$id $sum" "$("$script" pin arm64)"
check "pin: a branch without a line" "status 1" "$(SDK_BRANCH=RB-2.8 pin arm64 | tail -1)"
printf '%s\n' "RB-2.6 macos-arm64 $id $sum" "RB-2.6 macos-arm64 $id $sum" > "$SDK_PINS"
check "pin: two lines of the arch" "::error::tools/sdk-pins.txt has more tha
status 1" "$(pin arm64)"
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
echo "RB-2.6 macos-arm64 natron-sdk-macos-arm64-0123456789abcdef-20261214-123456789 $sum" > "$SDK_PINS"
check "pin: stale" "::error::the pinned macOS arm64 SDK natr
status 1" "$(pin arm64)"
echo "RB-2.6 macos-arm64 $id 0123" > "$SDK_PINS"
check "pin: no SHA-256, its own error" "::error::the RB-2.6 macos-arm64 line of 
status 1" "$(pin arm64)"
echo "RB-2.6 macos-arm64 natron-sdk-macos-arm64-$key $sum" > "$SDK_PINS"
check "pin: an id without date and run" "status 1" "$(pin arm64 | tail -1)"

echo "RB-2.6 macos-arm64 natron-sdk-macos-arm64-0123456789abcdef-20261214-123456789 $sum" > "$SDK_PINS"
check "pin any: a stale pin, for an update" "natron-sdk-macos-arm64-0123456789abcdef-20261214-123456789 $sum" "$("$script" pin arm64 any)"
check "pin: a second argument that isn't any" "2" "$("$script" pin arm64 all > /dev/null 2>&1 || echo $?)"
check "check: the current definition" "0" "$("$script" check arm64 "$id" > /dev/null 2>&1; echo $?)"
check "check: stale" "1" "$("$script" check arm64 natron-sdk-macos-arm64-0123456789abcdef-20261214-1 > /dev/null 2>&1; echo $?)"
check "check: another arch" "1" "$("$script" check x86_64 "$id" > /dev/null 2>&1; echo $?)"

# where: complete archives of the release (with their .sha256)
printf '%s\n' "2026-12-14T00:00:00Z $id.tar.zst" "2026-12-14T00:00:00Z $id.tar.zst.sha256" \
    "2026-12-14T00:00:00Z $id-full.tar.zst" "2026-12-14T00:00:00Z $id-full.tar.zst.sha256" > "$SDK_RELEASE_ASSETS"
check "where: on the release" "release" "$("$script" where "$id")"
check "where: an artifact of its run" "987" "$("$script" where "natron-sdk-macos-arm64-$key-20261215-987")"
printf '%s\n' "2026-12-14T00:00:00Z $id.tar.zst" > "$SDK_RELEASE_ASSETS"
check "where: an incomplete archive (no .sha256) is not on the release" "123456789" "$("$script" where "$id")"
printf '%s\n' "2026-12-14T00:00:00Z $id-full.tar.zst" "2026-12-14T00:00:00Z $id-full.tar.zst.sha256" \
    "2026-12-14T00:00:00Z $id.SOURCES.txt" "2026-12-14T00:00:00Z $id.SOURCES.txt.sha256" > "$SDK_RELEASE_ASSETS"
check "where: only the full archive and the sources are not the SDK" "123456789" "$("$script" where "$id")"

# download of an artifact: a fake gh run download copies $tmp/artifact/* into the -D directory
mkdir -p "$tmp/bin" "$tmp/artifact"
cat > "$tmp/bin/gh" <<'EOF'
#!/bin/bash
# gh api repos/REPO/actions/runs/RUN --jq ...: the head repository of the run, FAKE_HEAD (else REPO);
# with FAKE_API_FAIL, gh's error JSON on stdout and exit status 1, as gh does for an HTTP error
if [ "$1" = api ]; then
    [ -z "${FAKE_API_FAIL:-}" ] || { echo '{"message":"Server Error","status":"500"}'; exit 1; }
    r=${2#repos/}; echo "${FAKE_HEAD:-${r%%/actions/*}}"; exit 0
fi
# gh run download RUN -R REPO -n NAME -D DIR
[ "$1 $2" = "run download" ] || exit 2
while [ $# -gt 0 ]; do case $1 in -D) dir=$2; shift ;; esac; shift; done
cp "$FAKE_ARTIFACT"/* "$dir/"
EOF
chmod +x "$tmp/bin/gh"
printf 'an SDK\n' > "$tmp/artifact/natron-sdk.tar.zst"
good=$({ if command -v sha256sum > /dev/null; then sha256sum; else shasum -a 256; fi; } < "$tmp/artifact/natron-sdk.tar.zst" | cut -d' ' -f1)
dl() { PATH=$tmp/bin:$PATH FAKE_ARTIFACT=$tmp/artifact GITHUB_REPOSITORY=o/r SDK_RETRY_SECONDS=0 \
    "$script" download "$@" > /dev/null 2>&1; echo $?; }
check "download: the pin's SHA-256" "0" "$(dl "$id" 123 "$tmp/d" "$good")"
check "download: another SHA-256 fails" "1" "$(dl "$id" 123 "$tmp/d" "$sum")"
rm -rf "$tmp/d"
check "download: never from a run of a fork's pull request" "1
::error::run 123 is a run of fork/r, not of o/r (a pull request from a fork): its artifact $id is not used
no download" "$(FAKE_HEAD=fork/r dl "$id" 123 "$tmp/d" "$good"; FAKE_HEAD=fork/r PATH=$tmp/bin:$PATH FAKE_ARTIFACT=$tmp/artifact \
    GITHUB_REPOSITORY=o/r SDK_RETRY_SECONDS=0 "$script" download "$id" 123 "$tmp/d" "$good" 2>&1 > /dev/null
    [ -e "$tmp/d/natron-sdk.tar.zst" ] || echo no download)"
check "download: never when the run can't be looked up (gh api fails)" "1
no download" "$(FAKE_API_FAIL=1 dl "$id" 123 "$tmp/d" "$good"; [ -e "$tmp/d/natron-sdk.tar.zst" ] || echo no download)"
mv "$tmp/artifact/natron-sdk.tar.zst" "$tmp/artifact/natron-sdk-full.tar.zst"
echo "$good" > "$tmp/artifact/natron-sdk-full.tar.zst.sha256"
check "download: a full SDK, with its own .sha256" "0" "$(dl "$id-full" 123 "$tmp/d" "" natron-sdk-full.tar.zst)"
echo "$sum" > "$tmp/artifact/natron-sdk-full.tar.zst.sha256"
check "download: a full SDK whose .sha256 differs fails" "1" "$(dl "$id-full" 123 "$tmp/d" "" natron-sdk-full.tar.zst)"
check "download: after the last attempt, an error that names the 30-day expiry and the scratch rebuild" "1" \
    "$(PATH=$tmp/bin:$PATH FAKE_ARTIFACT=$tmp/artifact GITHUB_REPOSITORY=o/r SDK_RETRY_SECONDS=0 \
        "$script" download "$id-full" 123 "$tmp/d" "" natron-sdk-full.tar.zst 2>&1 > /dev/null |
        grep -c '^::error::cannot download the artifact .* expire 30 days after their build.*mode scratch')"
check "where: an unreadable release (gh fails): the artifact, with a warning" "::warning::cannot read the macos-sdk release of o/r: looking for the SDK $id as an artifact of its run
123456789" "$(SDK_RELEASE_ASSETS='' PATH=$tmp/bin:$PATH GITHUB_REPOSITORY=o/r "$script" where "$id" 2>&1)"

# the plug-in repositories' jobs check out this script with sdk_release.sh, sdk_pins.sh (and
# tools/sdk-pins.txt) only: the commands that don't need macos_sdk_definition.sh work without it
mkdir -p "$tmp/sparse/.github/workflows"
cp "$script" "$(dirname "$script")/sdk_release.sh" "$tmp/sparse/.github/workflows/"
sparse=$tmp/sparse/.github/workflows/macos_sdk.sh
echo "RB-2.6 macos-arm64 $id $sum" > "$SDK_PINS"
# (without sdk_pins.sh, the commands that read no pin and take no flavour from the branch still work)
check "without sdk_pins.sh: where" "123456789" "$(env -u SDK_FLAVOUR "$sparse" where "$id" 2>&1)"
check "without sdk_pins.sh: pin fails, and names it" "1" "$("$sparse" pin arm64 any 2>&1 | grep -c 'sdk_pins.sh is missing')"
cp "$(dirname "$script")/sdk_pins.sh" "$tmp/sparse/.github/workflows/"
check "without macos_sdk_definition.sh: pin any" "$id $sum" "$("$sparse" pin arm64 any 2>&1)"
check "without release-ref.sh: the qt5 flavour" "qt5" "$(env -u SDK_FLAVOUR "$sparse" flavour 2>&1)"
check "without release-ref.sh: pin, SDK_BRANCH=RB-2.6" "$id $sum" "$(env -u SDK_FLAVOUR SDK_BRANCH=RB-2.6 "$sparse" pin arm64 any 2>&1)"
check "without macos_sdk_definition.sh: where" "123456789" "$("$sparse" where "$id" 2>&1)"
printf 'an SDK\n' > "$tmp/artifact/natron-sdk.tar.zst"
rm -f "$tmp/artifact/natron-sdk-full.tar.zst" "$tmp/artifact/natron-sdk-full.tar.zst.sha256"
check "without macos_sdk_definition.sh: download" "0" "$(PATH=$tmp/bin:$PATH FAKE_ARTIFACT=$tmp/artifact GITHUB_REPOSITORY=o/r \
    SDK_RETRY_SECONDS=0 "$sparse" download "$id" 123 "$tmp/d" "$good" > /dev/null 2>&1; echo $?)"
check "without macos_sdk_definition.sh: steps fails" "1" "$("$sparse" steps > /dev/null 2>&1 || echo 1)"
# shellcheck disable=SC1091
check "steps: those of macos_sdk_definition.sh" "$(. "$(dirname "$script")/macos_sdk_definition.sh" && echo "$SDK_STEPS")" "$("$script" steps)"

# the flavours (SDK_FLAVOUR): qt5, the default, keeps the names of before; qt6 has its own key,
# platform field and ids, and each one ignores the lines of the other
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
check "flavour: not qt5 or qt6" "2" "$(SDK_FLAVOUR=qt7 "$script" key > /dev/null 2>&1 || echo $?)"
check "key: an unknown commit fails" "2" "$("$script" key 0123456789abcdef0123456789abcdef01234567 > /dev/null 2>&1 || echo $?)"
check "key: HEAD by name" "$key" "$("$script" key HEAD)"
check "flavour: qt5 and qt6 keys differ" "yes" "$([ "$key" != "$key6" ] && echo yes)"
check "platform and prefix: qt5" "macos-arm64 natron-sdk-macos-arm64-" "$("$script" platform arm64) $("$script" prefix arm64)"
check "platform and prefix: qt6" "macos-qt6-x86_64 natron-sdk-macos-qt6-x86_64-" \
    "$(SDK_FLAVOUR=qt6 "$script" platform x86_64) $(SDK_FLAVOUR=qt6 "$script" prefix x86_64)"
id6=natron-sdk-macos-qt6-arm64-$key6-20261217-42
printf '%s\n' "RB-2.6 macos-qt6-arm64 $id6 $sum" "RB-2.6 macos-arm64 $id $sum" > "$SDK_PINS"
check "pin: qt5 ignores the qt6 line" "$id $sum" "$("$script" pin arm64)"
check "pin: qt6 takes its own line" "$id6 $sum" "$(SDK_FLAVOUR=qt6 "$script" pin arm64)"
echo "RB-2.6 macos-arm64 $id $sum" > "$SDK_PINS"
check "pin: qt6, only a qt5 line" "status 1" "$(SDK_FLAVOUR=qt6 pin arm64 | tail -1)"
check "check: a qt6 id, flavour qt6" "0" "$(SDK_FLAVOUR=qt6 "$script" check arm64 "$id6" > /dev/null 2>&1; echo $?)"
check "check: a qt6 id, flavour qt5" "1" "$("$script" check arm64 "$id6" > /dev/null 2>&1; echo $?)"
check "check: a qt5 id, flavour qt6" "1" "$(SDK_FLAVOUR=qt6 "$script" check arm64 "$id" > /dev/null 2>&1; echo $?)"
# a commit that changes only a port of the other flavour keeps the key (a throw-away commit of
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
c=$(fake_commit tools/MacPorts/python/py-pyside6/files/test.diff)
check "key: a qt6 port changes the qt6 key, not the qt5 one" "$key changed" \
    "$("$script" key "$c") $([ "$(SDK_FLAVOUR=qt6 "$script" key "$c")" != "$key6" ] && echo changed)"
c=$(fake_commit tools/MacPorts/aqua/qt5/files/test.diff)
check "key: a qt5 port changes the qt5 key, not the qt6 one" "$key6 changed" \
    "$(SDK_FLAVOUR=qt6 "$script" key "$c") $([ "$("$script" key "$c")" != "$key" ] && echo changed)"
c=$(fake_commit tools/MacPorts/graphics/test/Portfile)
check "key: a shared port changes both keys" "changed changed" \
    "$([ "$("$script" key "$c")" != "$key" ] && echo changed) $([ "$(SDK_FLAVOUR=qt6 "$script" key "$c")" != "$key6" ] && echo changed)"

# check-runner: the runner's macOS and the Xcode's SDK at most one macOS release above the
# deployment target (14.0: 15; after 15 comes 26), and an Xcode SDK that accepts the target
runner() { env RUNNER_MACOS="$1" XCODE_SDK_VERSION="$2" XCODE_SDK_MIN="$3" "$script" check-runner > /dev/null 2>&1; echo $?; }
check "check-runner: macOS 15, Xcode 16.4's macOS 15.5 SDK" "0" "$(runner 15.7.2 15.5 11.0)"
check "check-runner: macOS 14, its own SDK" "0" "$(runner 14.8.7 14.4 11.0)"
check "check-runner: macOS 26, two releases above 14" "1" "$(runner 26.2 15.5 11.0)"
check "check-runner: the macOS 26 SDK" "1" "$(runner 15.7.2 26.2 11.0)"
check "check-runner: an SDK that no longer targets 14.0" "1" "$(runner 15.7.2 15.5 14.2)"
check "check-runner: an SDK whose minimum is the target" "0" "$(runner 15.7.2 15.5 14.0)"
check "check-runner: an SDK older than the target" "1" "$(runner 15.7.2 13.3 11.0)"
# 14 is 14.0, as an SDK version and as an SDK minimum
check "check-runner: the macOS 14 SDK written 14" "0" "$(runner 14.8.7 14 11.0)"
check "check-runner: an SDK minimum written 14" "0" "$(runner 15.7.2 15.5 14)"
check "check-runner: an unreadable runner version" "1" "$(runner abc 15.5 11.0)"
check "check-runner: an unreadable SDK version" "1" "$(runner 15.7.2 15.x 11.0)"
check "check-runner: an unreadable SDK minimum" "1" "$(runner 15.7.2 15.5 'n/a')"
# the release after 15 is 26, then 27
check "check-runner: target 15.0, a macOS 26 runner and SDK" "0" "$(DEPLOYMENT_TARGET=15.0 runner 26.2 26.2 11.0)"
check "check-runner: target 15.0, a macOS 27 runner" "1" "$(DEPLOYMENT_TARGET=15.0 runner 27.1 26.2 11.0)"
check "check-runner: target 26.0, a macOS 27 runner and SDK" "0" "$(DEPLOYMENT_TARGET=26.0 runner 27.1 27.0 11.0)"
check "check-runner: target 26.0, a macOS 28 runner" "1" "$(DEPLOYMENT_TARGET=26.0 runner 28.0 27.0 11.0)"
check "check-runner: the error names the limit" "::error::this runner runs macOS 26.2, more than one release above the deployment target 14.0 (at most macOS 15)" \
    "$(RUNNER_MACOS=26.2 XCODE_SDK_VERSION=15.5 XCODE_SDK_MIN=11.0 "$script" check-runner 2>&1 | head -1 | sed 's/: build on .*//')"

[ "$failed" = 0 ] && echo "all passed"
exit "$failed"
