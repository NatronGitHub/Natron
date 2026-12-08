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
# of a file named GH_FAKE_FAIL fails)
cat > "$tmp/bin/gh" << 'EOF'
#!/bin/bash
[ "$1" = release ] || exit 1
cmd=$2 tag=$3
shift 3
case $cmd in
view)
    case "$*" in
    *createdAt*) cat "$GH_FAKE/assets-$tag" 2> /dev/null || true ;;
    *isPrerelease*) cat "$GH_FAKE/prerelease-$tag" 2> /dev/null || echo true ;;
    *--json*) awk '{print $2}' "$GH_FAKE/assets-$tag" 2> /dev/null || true ;;
    esac ;;
create) ;;
upload) for f in "$@"; do
        [ "$f" != --clobber ] || continue
        [ "$(basename "$f")" != "${GH_FAKE_FAIL:-}" ] || exit 1
        echo "$tag upload $(basename "$f")" >> "$GH_FAKE/log"
        case $(basename "$f") in LATEST_WEEKLY*) cp "$f" "$GH_FAKE/" ;; esac
    done ;;
edit) echo "$tag edit $*" >> "$GH_FAKE/log" ;;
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
    i=$(grep -nxF -- "$2" "$tmp/log" | head -1 | cut -d: -f1)
    j=$(grep -nxF -- "$3" "$tmp/log" | tail -1 | cut -d: -f1)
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

[ $fails = 0 ] && echo "all passed" || { echo "$fails failed"; exit 1; }
