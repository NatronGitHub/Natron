#!/bin/bash
# Tests of publish_weekly.sh, with a fake gh that logs its calls (no network): the asset names
# uploaded to natron_testing and natron-weekly, and the deletion of stale macOS 15 results.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/publish_weekly_test.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/bin"
# gh release view TAG [--json assets ...]: the assets in $tmp/assets-TAG ("<date> <name>" lines;
# none if missing), its isPrerelease in $tmp/prerelease-TAG (true if missing); gh release upload/delete-asset/edit:
# logged as "TAG upload|delete NAME", "TAG edit ARGS" (an uploaded LATEST_WEEKLY-*.txt is kept in $tmp; the upload
# of a file named GH_FAKE_FAIL fails); a release with a $tmp/missing-TAG file doesn't exist (view fails) until
# "gh release create TAG", logged as "TAG create ARGS"; gh api repos/{owner}/{repo}/commits/TAG: the
# commit in $tmp/commit-TAG (fails if missing); gh release download TAG -p PATTERN... -D DIR: the
# files of $tmp/dl-TAG that match (fails if none, or no such directory); with GH_FAKE_IDS=1, the
# assets have ids (their line numbers, for sdk_release.sh replace), an upload adds its file to
# them, and gh api -X PATCH .../ID -f name=NAME is logged as "rename ID NAME"
cat > "$tmp/bin/gh" << 'EOF'
#!/bin/bash
if [ "$1" = api ]; then
    case $2 in
    -X) [ "$3" = PATCH ] || exit 1; echo "rename ${4##*/} ${6#name=}" >> "$GH_FAKE/log" ;;
    "repos/{owner}/{repo}/commits/"*) cat "$GH_FAKE/commit-${2##*/}" 2> /dev/null || exit 1 ;;
    *) exit 1 ;;
    esac
    exit 0
fi
[ "$1" = release ] || exit 1
cmd=$2 tag=$3
shift 3
case $cmd in
view)
    [ ! -e "$GH_FAKE/missing-$tag" ] || exit 1
    case "$*" in
    *createdAt*) cat "$GH_FAKE/assets-$tag" 2> /dev/null || true ;;
    *isPrerelease*) cat "$GH_FAKE/prerelease-$tag" 2> /dev/null || echo true ;;
    *apiUrl*) if [ "${GH_FAKE_IDS:-}" = 1 ]; then awk '{print NR, $2}' "$GH_FAKE/assets-$tag" 2> /dev/null || true
              else awk '{print $2}' "$GH_FAKE/assets-$tag" 2> /dev/null || true; fi ;;
    *--json*) awk '{print $2}' "$GH_FAKE/assets-$tag" 2> /dev/null || true ;;
    esac ;;
create) rm -f "$GH_FAKE/missing-$tag"; echo "$tag create $*" >> "$GH_FAKE/log" ;;
upload) for f in "$@"; do
        [ "$f" != --clobber ] || continue
        [ "$(basename "$f")" != "${GH_FAKE_FAIL:-}" ] || exit 1
        echo "$tag upload $(basename "$f")" >> "$GH_FAKE/log"
        [ "${GH_FAKE_IDS:-}" != 1 ] || echo "2026-12-06T00:00:00Z $(basename "$f")" >> "$GH_FAKE/assets-$tag"
        case $(basename "$f") in LATEST_WEEKLY*) cp "$f" "$GH_FAKE/" ;; esac
    done ;;
edit) echo "$tag edit $*" >> "$GH_FAKE/log" ;;
download) pats=() dir=.
    while [ $# -gt 0 ]; do case $1 in -p) pats+=("$2"); shift 2 ;; -D) dir=$2; shift 2 ;; *) shift ;; esac; done
    [ -d "$GH_FAKE/dl-$tag" ] || exit 1
    mkdir -p "$dir"; n=0
    for g in "$GH_FAKE/dl-$tag"/*; do
        for p in "${pats[@]}"; do
            # shellcheck disable=SC2053 # a glob
            if [[ ${g##*/} == $p ]]; then cp "$g" "$dir/"; n=1; fi
        done
    done
    [ $n = 1 ] ;;
delete-asset) echo "$tag delete $1" >> "$GH_FAKE/log" ;;
*) exit 1 ;;
esac
EOF
chmod +x "$tmp/bin/gh"
export PATH=$tmp/bin:$PATH GH_FAKE=$tmp GITHUB_REF_NAME=RB-2.6 GITHUB_SHA=0123456789abcdef0123456789abcdef01234567 \
    BUILD_DATE=20261206 GITHUB_SERVER_URL=https://github.com GITHUB_REPOSITORY=o/r GITHUB_RUN_ID=1
fails=0
check() { # NAME EXPECTED_LINES...: every line is in the log
    local name=$1 l
    shift
    for l in "$@"; do
        grep -qxF -- "$l" "$tmp/log" || { echo "FAIL $name: no '$l' in:"; cat "$tmp/log"; fails=$((fails + 1)); return; }
    done
    echo "PASS $name"
}
before() { # NAME FIRST LATER: the log line FIRST comes before the log line LATER
    local i j
    # (|| true: a missing line is a FAIL below, not the end of the tests under set -e and pipefail)
    i=$(grep -m1 -nxF -- "$2" "$tmp/log" | cut -d: -f1) || true
    j=$(grep -nxF -- "$3" "$tmp/log" | tail -1 | cut -d: -f1) || true
    if [ -n "$i" ] && [ -n "$j" ] && [ "$i" -lt "$j" ]; then echo "PASS $1"; else echo "FAIL $1: '$2' not before '$3' in:"; cat "$tmp/log"; fails=$((fails + 1)); fi
}
absent() { # NAME PATTERN: no log line matches the ERE
    if grep -qE -- "$2" "$tmp/log"; then echo "FAIL $1: '$2' in:"; cat "$tmp/log"; fails=$((fails + 1)); else echo "PASS $1"; fi
}

b=Natron-RB-2.6-202612060317-0123456-Linux-x86_64
f=$tmp/files
mkdir -p "$f"
for s in .tar.xz -commits.txt -tests.txt -tests-summary.txt -unit_tests_failures.zip -build-inputs.txt -build-key.txt; do echo x > "$f/$b$s"; done
: > "$tmp/log"
"$here/publish_weekly.sh" "$b" Linux-x86_64 "$f/$b.tar.xz" "$f/$b-commits.txt" "$f/$b-tests.txt" \
    "$f/$b-tests-summary.txt" "$f/$b-unit_tests_failures.zip" "$f/$b-build-inputs.txt" "$f/$b-build-key.txt" > /dev/null
check "Linux: stable names on natron_testing" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64.tar.xz" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64.tar.xz.sha256" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64-commit.txt" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64-commits.txt" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64-tests-failures.zip" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64-build-key.txt"
w=Natron-RB-2.6-Linux-x86_64-20261206-0123456
check "Linux: dated names on natron-weekly" \
    "natron-weekly upload $w.tar.xz" "natron-weekly upload $w.tar.xz.sha256" \
    "natron-weekly upload $w-tests.txt" "natron-weekly upload $w-tests-failures.zip" "natron-weekly upload $w-commits.txt"
absent "Linux: no macOS 15 handling" 'macos15'
before "Linux: the update feed of the platform after the package" "natron-weekly upload $w.tar.xz" \
    "natron-weekly upload LATEST_WEEKLY-Linux-x86_64.txt"
fl=$tmp/LATEST_WEEKLY-Linux-x86_64.txt
if grep -qxF "Development status: Snapshot" "$fl" && grep -qxF "Build date: 20261206" "$fl" &&
    grep -qxF "Git commit: $GITHUB_SHA" "$fl" && grep -qE '^Software version: [0-9]+\.[0-9]+\.[0-9]+$' "$fl"; then
    echo "PASS Linux: LATEST_WEEKLY-Linux-x86_64.txt"
else
    echo "FAIL Linux: LATEST_WEEKLY-Linux-x86_64.txt:"; cat "$fl"; fails=$((fails + 1))
fi
absent "Linux: natron-weekly already a pre-release" 'edit'
echo false > "$tmp/prerelease-natron-weekly"
: > "$tmp/log"
"$here/publish_weekly.sh" "$b" Linux-x86_64 "$f/$b.tar.xz" > /dev/null
check "natron-weekly made a pre-release again" "natron-weekly edit --prerelease"
if GH_FAKE_FAIL=LATEST_WEEKLY-Linux-x86_64.txt "$here/publish_weekly.sh" "$b" Linux-x86_64 "$f/$b.tar.xz" \
    > /dev/null 2>&1; then
    echo "FAIL a failed feed upload: the job passed"; fails=$((fails + 1))
else
    echo "PASS a failed feed upload fails the job"
fi
rm "$tmp/prerelease-natron-weekly"

# a dated build older than 30 days, two newer ones: only the old one is pruned
for d in 20261001-aaaaaaa 20261108-bbbbbbb 20261115-ccccccc; do
    echo "2026-${d:4:2}-${d:6:2}T00:00:00Z Natron-RB-2.6-macOS-arm64-$d.dmg"
    echo "2026-${d:4:2}-${d:6:2}T00:00:00Z Natron-RB-2.6-macOS-arm64-$d.dmg.sha256"
done > "$tmp/assets-natron-weekly"
# the stable-name feeds, uploaded long ago: never pruned
printf '%s\n' "2026-10-01T00:00:00Z LATEST_WEEKLY-macOS-arm64.txt" \
    "2026-10-01T00:00:00Z LATEST_WEEKLY-Linux-x86_64.txt" >> "$tmp/assets-natron-weekly"
printf '%s\n' "2026-11-29T00:00:00Z Natron-RB-2.6-macOS-arm64-macos15-tests.txt" \
    "2026-11-29T00:00:00Z Natron-RB-2.6-macOS-arm64-macos15-tests-summary.txt" > "$tmp/assets-natron_testing"
b=Natron-RB-2.6-202612060317-0123456-macOS-arm64
for s in .dmg -tests.txt -tests-summary.txt -build-inputs.txt -build-key.txt -macos15-tests.txt -macos15-tests-summary.txt -macos15-unit_tests_failures.zip; do
    echo x > "$f/$b$s"
done
: > "$tmp/log"
SDK_RELEASE_NOW=$(date -u +%s) "$here/publish_weekly.sh" "$b" macOS-arm64 "$f/$b.dmg" "$f/$b-tests.txt" "$f/$b-tests-summary.txt" > /dev/null
check "macOS without -m: stale macOS 15 results deleted" \
    "natron_testing delete Natron-RB-2.6-macOS-arm64-macos15-tests.txt" \
    "natron_testing delete Natron-RB-2.6-macOS-arm64-macos15-tests-summary.txt" \
    "natron_testing upload Natron-RB-2.6-macOS-arm64.dmg"
check "macOS: old dated build pruned" \
    "natron-weekly delete Natron-RB-2.6-macOS-arm64-20261001-aaaaaaa.dmg.sha256" \
    "natron-weekly delete Natron-RB-2.6-macOS-arm64-20261001-aaaaaaa.dmg"
check "macOS: the feed of macOS-arm64" "natron-weekly upload LATEST_WEEKLY-macOS-arm64.txt"
absent "macOS: the feeds never pruned" 'delete LATEST_WEEKLY'
absent "macOS: no other platform's feed" 'upload LATEST_WEEKLY-Linux'
absent "macOS: newest dated builds and stable names kept" 'delete Natron-RB-2.6-macOS-arm64-202611|natron-weekly delete .*arm64(\.dmg|-macos15)'

: > "$tmp/log"
"$here/publish_weekly.sh" -m "$f/$b-macos15-tests.txt" -m "$f/$b-macos15-tests-summary.txt" \
    -m "$f/$b-macos15-unit_tests_failures.zip" "$b" macOS-arm64 "$f/$b.dmg" "$f/$b-tests.txt" "$f/$b-tests-summary.txt" \
    "$f/$b-build-inputs.txt" "$f/$b-build-key.txt" > /dev/null
check "macOS with -m: macOS 15 results on both releases" \
    "natron_testing upload Natron-RB-2.6-macOS-arm64-macos15-tests.txt" \
    "natron_testing upload Natron-RB-2.6-macOS-arm64-macos15-tests-failures.zip" \
    "natron-weekly upload Natron-RB-2.6-macOS-arm64-20261206-0123456-macos15-tests.txt" \
    "natron-weekly upload Natron-RB-2.6-macOS-arm64-20261206-0123456-macos15-tests-failures.zip"
absent "macOS with -m: nothing deleted from natron_testing" 'natron_testing delete .*macos15-tests(-summary)?\.txt'
w=Natron-RB-2.6-macOS-arm64-20261206-0123456
before "macOS with -m: the key last on natron-weekly" "natron-weekly upload $w-macos15-tests.txt" "natron-weekly upload $w-build-key.txt"
before "macOS with -m: the macOS 15 results before the package on natron_testing" "natron_testing upload Natron-RB-2.6-macOS-arm64-macos15-tests.txt" \
    "natron_testing upload Natron-RB-2.6-macOS-arm64-build-key.txt"

# a partial macOS 15 set: the earlier run's summary is deleted, this run's tests.txt is not
: > "$tmp/log"
"$here/publish_weekly.sh" -m "$f/$b-macos15-tests.txt" "$b" macOS-arm64 "$f/$b.dmg" "$f/$b-tests.txt" "$f/$b-tests-summary.txt" > /dev/null
check "macOS with a partial -m set: stale summary deleted" \
    "natron_testing upload Natron-RB-2.6-macOS-arm64-macos15-tests.txt" \
    "natron_testing delete Natron-RB-2.6-macOS-arm64-macos15-tests-summary.txt"
absent "macOS with a partial -m set: this run's tests.txt kept" 'natron_testing delete .*macos15-tests\.txt'

if "$here/publish_weekly.sh" -m "$f/$b-macos15-tests.txt" "$b" Linux-x86_64 "$f/$b.dmg" > /dev/null 2>&1; then
    echo "FAIL -m on Linux: accepted"; fails=$((fails + 1))
else
    echo "PASS -m on Linux: refused"
fi

# new releases: their notes say where the source code is, and natron-weekly's link to the latest build of each platform
src=https://sourceforge.net/projects/natron/files/Third_Party/Sources
b=Natron-RB-2.6-202612060317-0123456-Linux-x86_64
touch "$tmp/missing-natron_testing" "$tmp/missing-natron-weekly"
: > "$tmp/log"
"$here/publish_weekly.sh" "$b" Linux-x86_64 "$f/$b.tar.xz" > /dev/null
if grep -q -F "natron_testing create --prerelease --title Natron RB-2.6 builds for testing --notes " "$tmp/log" &&
    grep "^natron_testing create" "$tmp/log" | grep -q -F "Source code: SOURCES.txt in each package; the assets Natron-<commit>-* (the commit of its -commit.txt) of the natron-sources release, with the upstream files on the natron-sources-upstream-<N> releases, uploaded with the packages; and the folder Natron-<commit> of $src/." &&
    grep -q "^natron-weekly create --prerelease --title Natron weekly builds --notes " "$tmp/log" &&
    grep -q -F "says where its source code is: the assets \`Natron-<commit>-*\` (the commit in its name) of the [natron-sources](https://github.com/NatronGitHub/Natron/releases/tag/natron-sources) release, with the upstream files on the \`natron-sources-upstream-<N>\` releases, uploaded with the packages; and the folder \`Natron-<commit>\` of $src/." "$tmp/log"; then
    echo "PASS new natron_testing and natron-weekly: the source code in their notes"
else
    echo "FAIL new releases' notes:"; cat "$tmp/log"; fails=$((fails + 1))
fi
links=$(grep -o 'https://github.com/NatronGitHub/Natron/releases/download/natron_testing/[^)]*' "$tmp/log" | sed 's,.*/,,' || true)
if [ "$links" = "$(printf 'Natron-RB-2.6-%s\n' Windows-x86_64-Setup.exe Windows-x86_64.zip Windows-arm64-Setup.exe \
    Windows-arm64.zip macOS-arm64.dmg macOS-x86_64.dmg Linux-x86_64.tar.xz Linux-aarch64.tar.xz)" ]; then
    echo "PASS new natron-weekly: the links to the latest builds"
else
    echo "FAIL new natron-weekly: the links to the latest builds: $links"; fails=$((fails + 1))
fi
touch "$tmp/missing-v2.6.0-rc1"
: > "$tmp/log"
"$here/attach_to_prerelease.sh" v2.6.0-rc1 "$f/$b.tar.xz" > "$tmp/out"
if grep -q -F "::warning::cannot resolve the commit of v2.6.0-rc1" "$tmp/out"; then
    echo "PASS a tag whose commit is unknown: a warning"
else
    echo "FAIL no warning for a tag whose commit is unknown:"; cat "$tmp/out"; fails=$((fails + 1))
fi
check "a new pre-release of a tag, its commit unknown: GITHUB_SHA's source code in its notes" \
    "v2.6.0-rc1 create --verify-tag --prerelease --title v2.6.0-rc1 --notes Natron v2.6.0-rc1 (pre-release). Source code: SOURCES.txt in each package; the assets Natron-$GITHUB_SHA-* of the release sources-v2.6.0-rc1 (https://github.com/o/r/releases/tag/sources-v2.6.0-rc1), with the upstream files on the natron-sources-upstream-<N> releases; and $src/Natron-$GITHUB_SHA/" \
    "v2.6.0-rc1 upload $b.tar.xz"
# (a dispatched run on a branch: GITHUB_SHA is the branch's head, not the tag's commit)
touch "$tmp/missing-v2.6.0-rc2"
echo fedcba9876543210fedcba9876543210fedcba98 > "$tmp/commit-v2.6.0-rc2"
: > "$tmp/log"
"$here/attach_to_prerelease.sh" v2.6.0-rc2 "$f/$b.tar.xz" > "$tmp/out"
if grep -q -F "::warning::" "$tmp/out"; then
    echo "FAIL a warning for a tag whose commit is known:"; cat "$tmp/out"; fails=$((fails + 1))
else
    echo "PASS a tag whose commit is known: no warning"
fi
check "a new pre-release of a tag: the source code of the tag's commit in its notes" \
    "v2.6.0-rc2 create --verify-tag --prerelease --title v2.6.0-rc2 --notes Natron v2.6.0-rc2 (pre-release). Source code: SOURCES.txt in each package; the assets Natron-fedcba9876543210fedcba9876543210fedcba98-* of the release sources-v2.6.0-rc2 (https://github.com/o/r/releases/tag/sources-v2.6.0-rc2), with the upstream files on the natron-sources-upstream-<N> releases; and $src/Natron-fedcba9876543210fedcba9876543210fedcba98/"

# -S: the package's corresponding source to GitHub (a stub of source-archive.sh, whose command
# SA_FAKE_FAIL fails with "SA_FAKE_FAIL: <command> failed" on stderr), then the prune of
# natron-sources with the published commits (gh release download: the files of $tmp/dl-TAG)
cat > "$tmp/bin/source-archive.sh" << 'EOF'
#!/bin/bash
echo "source-archive $*" >> "$GH_FAKE/log"
[ "$1" != sources-release ] || echo "sources-$2"
if [ "$1" = "${SA_FAKE_FAIL:-}" ]; then echo "SA_FAKE_FAIL: $1 failed" >&2; exit 1; fi
EOF
chmod +x "$tmp/bin/source-archive.sh"
export SOURCE_ARCHIVE_SH=$tmp/bin/source-archive.sh
mkdir -p "$tmp/src" "$tmp/dl-natron_testing"
echo id > "$tmp/src/SOURCES-MANIFEST.txt"
printf '%s\n' "$GITHUB_SHA" x > "$tmp/dl-natron_testing/Natron-RB-2.6-Linux-x86_64-commit.txt"
echo "2026-12-01T00:00:00Z Natron-RB-2.6-Linux-x86_64-20261201-bbbbbbb.tar.xz" > "$tmp/assets-natron-weekly"
b=Natron-RB-2.6-202612060317-0123456-Linux-x86_64
: > "$tmp/log"
"$here/publish_weekly.sh" -S "$tmp/src" "$b" Linux-x86_64 "$f/$b.tar.xz" > /dev/null
check "-S: the source to GitHub, then natron-sources pruned with the published commits" \
    "source-archive publish -n https://github.com/o/r $tmp/src" \
    "source-archive prune -G -d 30 $GITHUB_SHA bbbbbbb"
before "-S: the source before the package" "source-archive publish -n https://github.com/o/r $tmp/src" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64.tar.xz"
before "-S: the prune after the package's feed" "natron-weekly upload LATEST_WEEKLY-Linux-x86_64.txt" \
    "source-archive prune -G -d 30 $GITHUB_SHA bbbbbbb"
: > "$tmp/log"
if SA_FAKE_FAIL=publish "$here/publish_weekly.sh" -S "$tmp/src" "$b" Linux-x86_64 "$f/$b.tar.xz" > /dev/null 2>&1; then
    echo "FAIL -S, the source not published: the job passed"; fails=$((fails + 1))
else
    echo "PASS -S, the source not published: the job fails"
fi
absent "-S, the source not published: no package published" 'upload'
# this run's commit is kept even when natron_testing doesn't list it yet
printf '%s\n' aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa > "$tmp/dl-natron_testing/Natron-RB-2.6-Linux-x86_64-commit.txt"
: > "$tmp/log"
"$here/publish_weekly.sh" -S "$tmp/src" "$b" Linux-x86_64 "$f/$b.tar.xz" > /dev/null
check "-S: this run's commit kept with the published ones" \
    "source-archive prune -G -d 30 $GITHUB_SHA aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa bbbbbbb"
: > "$tmp/log"
if SA_FAKE_FAIL=prune "$here/publish_weekly.sh" -S "$tmp/src" "$b" Linux-x86_64 "$f/$b.tar.xz" > "$tmp/out" 2>&1; then
    echo "FAIL -S, a failed prune: the job passed"; fails=$((fails + 1))
elif grep -qxF "SA_FAKE_FAIL: prune failed" "$tmp/out" && [ "$(tail -1 "$tmp/out")" = "SA_FAKE_FAIL: prune failed" ]; then
    echo "PASS -S, a failed prune fails the job"
else
    echo "FAIL -S, a failed prune: the job failed, not in the prune:"; cat "$tmp/out"; fails=$((fails + 1))
fi
before "-S, a failed prune: the prune ran last, after the feed" "natron-weekly upload LATEST_WEEKLY-Linux-x86_64.txt" \
    "source-archive prune -G -d 30 $GITHUB_SHA aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa bbbbbbb"
# list_fails NAME: the published list fails or is empty: the job fails with the error, the
# source published, nothing pruned
list_fails() {
    : > "$tmp/log"
    if "$here/publish_weekly.sh" -S "$tmp/src" "$b" Linux-x86_64 "$f/$b.tar.xz" > "$tmp/out" 2>&1; then
        echo "FAIL -S, $1: the job passed"; fails=$((fails + 1))
    else
        echo "PASS -S, $1: the job fails"
    fi
    check "-S, $1: the source published" "source-archive publish -n https://github.com/o/r $tmp/src"
    absent "-S, $1: nothing pruned" 'prune'
    if grep -q "^::error::cannot list the published commits: natron-sources not pruned" "$tmp/out"; then
        echo "PASS -S, $1: an error"
    else
        echo "FAIL -S, $1: no error:"; cat "$tmp/out"; fails=$((fails + 1))
    fi
}
rm -r "$tmp/dl-natron_testing"
list_fails "a list that can't be read"
# an empty list: no dated package on natron-weekly, a natron_testing commit file whose first line
# is empty (awk prints an empty line: a non-empty file without a commit)
mkdir "$tmp/dl-natron_testing"
printf '\n' > "$tmp/dl-natron_testing/Natron-RB-2.6-Linux-x86_64-commit.txt"
: > "$tmp/assets-natron-weekly"
list_fails "an empty list"
: > "$tmp/log"
"$here/publish_weekly.sh" "$b" Linux-x86_64 "$f/$b.tar.xz" > /dev/null
absent "without -S: no source published" 'source-archive'
: > "$tmp/log"
"$here/attach_to_prerelease.sh" -S "$tmp/src" v2.6.0-rc2 "$f/$b.tar.xz" > /dev/null
before "a tag with -S: the source (source-archive.sh -t: on sources-<tag>), before the package" \
    "source-archive publish -t v2.6.0-rc2 -n https://github.com/o/r $tmp/src" "v2.6.0-rc2 upload $b.tar.xz"
absent "a tag with -S: no source asset on the tag's release" 'v2\.6\.0-rc2 upload Natron-[0-9a-f]{40}-'
# a stable tag without -S (a release job that only attaches test results): its notes name its sources' release too
touch "$tmp/missing-v2.6.0"
: > "$tmp/log"
"$here/attach_to_prerelease.sh" v2.6.0 "$f/$b.tar.xz" > /dev/null 2>&1
if grep "^v2.6.0 create" "$tmp/log" | grep -q -F "the release sources-v2.6.0 (https://github.com/o/r/releases/tag/sources-v2.6.0)"; then
    echo "PASS a stable tag's notes: its sources' release"
else
    echo "FAIL a stable tag's notes:"; cat "$tmp/log"; fails=$((fails + 1))
fi
: > "$tmp/log"
if SA_FAKE_FAIL=publish "$here/attach_to_prerelease.sh" -S "$tmp/src" v2.6.0-rc2 "$f/$b.tar.xz" > /dev/null 2>&1; then
    echo "FAIL a tag with -S, the source not published: accepted"; fails=$((fails + 1))
else
    echo "PASS a tag with -S, the source not published: fails"
fi
absent "a tag with -S, the source not published: no package uploaded" 'upload'
touch "$tmp/missing-v2.6.0-rc3"
: > "$tmp/log"
SA_FAKE_FAIL=publish "$here/attach_to_prerelease.sh" -S "$tmp/src" v2.6.0-rc3 "$f/$b.tar.xz" > /dev/null 2>&1 || true
absent "a tag with -S, the source not published: its release not created either" 'create'
if "$here/attach_to_prerelease.sh" -S "$tmp/src" natron-weekly "$f/$b.tar.xz" > /dev/null 2>&1; then
    echo "FAIL -S with a tag other than vX.Y.Z: accepted"; fails=$((fails + 1))
else
    echo "PASS -S with a tag other than vX.Y.Z: refused"
fi
if "$here/attach_to_prerelease.sh" -S "$tmp/src" -r "$b" Natron-RB-2.6-Linux-x86_64 natron_testing "$f/$b.tar.xz" > /dev/null 2>&1; then
    echo "FAIL -S with -r: accepted"; fails=$((fails + 1))
else
    echo "PASS -S with -r: refused"
fi

# an asset that the release has is replaced once its new file is up (sdk_release.sh replace), never
# deleted first (gh release upload --clobber): the update feed, and a package attached again to a tag
printf '%s\n' "2026-10-01T00:00:00Z LATEST_WEEKLY-Linux-x86_64.txt" > "$tmp/assets-natron-weekly"
: > "$tmp/log"
GH_FAKE_IDS=1 "$here/publish_weekly.sh" "$b" Linux-x86_64 "$f/$b.tar.xz" > /dev/null
new=$(awk '$2 == "uploading-1-LATEST_WEEKLY-Linux-x86_64.txt" { print NR }' "$tmp/assets-natron-weekly")
before "the feed: the new one uploaded, then the old one put aside" "natron-weekly upload uploading-1-LATEST_WEEKLY-Linux-x86_64.txt" \
    "rename 1 replaced-1-LATEST_WEEKLY-Linux-x86_64.txt"
before "the feed: the new one renamed into place, then the old one deleted" "rename $new LATEST_WEEKLY-Linux-x86_64.txt" \
    "natron-weekly delete replaced-1-LATEST_WEEKLY-Linux-x86_64.txt"
rm -f "$tmp/missing-v2.6.0-rc2"
echo "2026-12-01T00:00:00Z $b.tar.xz" > "$tmp/assets-v2.6.0-rc2"
: > "$tmp/log"
GH_FAKE_IDS=1 "$here/attach_to_prerelease.sh" v2.6.0-rc2 "$f/$b.tar.xz" > /dev/null
before "a tag: a package attached again replaces its asset once the new one is up" "v2.6.0-rc2 upload uploading-1-$b.tar.xz" \
    "v2.6.0-rc2 delete replaced-1-$b.tar.xz"

if [ $fails = 0 ]; then echo "all passed"; else echo "$fails failed"; exit 1; fi
