#!/bin/bash
# Tests of publish_weekly.sh, with a fake gh that logs its calls (no network): the asset names
# uploaded to natron_testing and natron-weekly, and the deletion of stale macOS 15 results.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/publish_weekly_test.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/bin"
# gh release view TAG [--json assets ...]: the assets in $tmp/assets-TAG ("<date> <name>" lines;
# none if missing); gh release upload/delete-asset: logged as "TAG upload|delete NAME"
cat > "$tmp/bin/gh" << 'EOF'
#!/bin/bash
[ "$1" = release ] || exit 1
cmd=$2 tag=$3
shift 3
case $cmd in
view)
    case "$*" in
    *createdAt*) cat "$GH_FAKE/assets-$tag" 2> /dev/null || true ;;
    *--json*) awk '{print $2}' "$GH_FAKE/assets-$tag" 2> /dev/null || true ;;
    esac ;;
create) ;;
upload) for f in "$@"; do [ "$f" = --clobber ] || echo "$tag upload $(basename "$f")" >> "$GH_FAKE/log"; done ;;
delete-asset) echo "$tag delete $1" >> "$GH_FAKE/log" ;;
*) exit 1 ;;
esac
EOF
chmod +x "$tmp/bin/gh"
export PATH=$tmp/bin:$PATH GH_FAKE=$tmp GITHUB_REF_NAME=RB-2.6 GITHUB_SHA=0123456789abcdef \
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
absent() { # NAME PATTERN: no log line matches the ERE
    if grep -qE -- "$2" "$tmp/log"; then echo "FAIL $1: '$2' in:"; cat "$tmp/log"; fails=$((fails + 1)); else echo "PASS $1"; fi
}

b=Natron-RB-2.6-202612060317-0123456-Linux-x86_64
f=$tmp/files
mkdir -p "$f"
for s in .tar.xz -tests.txt -tests-summary.txt -unit_tests_failures.zip -build-key.txt; do echo x > "$f/$b$s"; done
: > "$tmp/log"
"$here/publish_weekly.sh" "$b" Linux-x86_64 "$f/$b.tar.xz" "$f/$b-tests.txt" "$f/$b-tests-summary.txt" \
    "$f/$b-unit_tests_failures.zip" "$f/$b-build-key.txt" > /dev/null
check "Linux: stable names on natron_testing" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64.tar.xz" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64.tar.xz.sha256" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64-commit.txt" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64-tests-failures.zip" \
    "natron_testing upload Natron-RB-2.6-Linux-x86_64-build-key.txt"
w=Natron-RB-2.6-Linux-x86_64-20261206-0123456
check "Linux: dated names on natron-weekly" \
    "natron-weekly upload $w.tar.xz" "natron-weekly upload $w.tar.xz.sha256" \
    "natron-weekly upload $w-tests.txt" "natron-weekly upload $w-tests-failures.zip"
absent "Linux: no macOS 15 handling" 'macos15'

# a dated build older than 30 days, two newer ones: only the old one is pruned
for d in 20261001-aaaaaaa 20261108-bbbbbbb 20261115-ccccccc; do
    echo "2026-${d:4:2}-${d:6:2}T00:00:00Z Natron-RB-2.6-macOS-arm64-$d.dmg"
    echo "2026-${d:4:2}-${d:6:2}T00:00:00Z Natron-RB-2.6-macOS-arm64-$d.dmg.sha256"
done > "$tmp/assets-natron-weekly"
printf '%s\n' "2026-11-29T00:00:00Z Natron-RB-2.6-macOS-arm64-macos15-tests.txt" \
    "2026-11-29T00:00:00Z Natron-RB-2.6-macOS-arm64-macos15-tests-summary.txt" > "$tmp/assets-natron_testing"
b=Natron-RB-2.6-202612060317-0123456-macOS-arm64
for s in .dmg -tests.txt -tests-summary.txt -macos15-tests.txt -macos15-tests-summary.txt -macos15-unit_tests_failures.zip; do
    echo x > "$f/$b$s"
done
: > "$tmp/log"
SDK_RELEASE_NOW=$(date -u +%s) "$here/publish_weekly.sh" "$b" macOS-arm64 "$f/$b.dmg" "$f/$b-tests.txt" "$f/$b-tests-summary.txt" > /dev/null
check "macOS without -m: stale macOS 15 results deleted" \
    "natron_testing delete Natron-RB-2.6-macOS-arm64-macos15-tests.txt" \
    "natron_testing delete Natron-RB-2.6-macOS-arm64-macos15-tests-summary.txt" \
    "natron_testing upload Natron-RB-2.6-macOS-arm64.dmg"
check "macOS: old dated build pruned" \
    "natron-weekly delete Natron-RB-2.6-macOS-arm64-20261001-aaaaaaa.dmg.sha256"
absent "macOS: newest dated builds and stable names kept" 'delete Natron-RB-2.6-macOS-arm64-202611|natron-weekly delete .*arm64(\.dmg|-macos15)'

: > "$tmp/log"
"$here/publish_weekly.sh" -m "$f/$b-macos15-tests.txt" -m "$f/$b-macos15-tests-summary.txt" \
    -m "$f/$b-macos15-unit_tests_failures.zip" "$b" macOS-arm64 "$f/$b.dmg" "$f/$b-tests.txt" "$f/$b-tests-summary.txt" > /dev/null
check "macOS with -m: macOS 15 results on both releases" \
    "natron_testing upload Natron-RB-2.6-macOS-arm64-macos15-tests.txt" \
    "natron_testing upload Natron-RB-2.6-macOS-arm64-macos15-tests-failures.zip" \
    "natron-weekly upload Natron-RB-2.6-macOS-arm64-20261206-0123456-macos15-tests.txt" \
    "natron-weekly upload Natron-RB-2.6-macOS-arm64-20261206-0123456-macos15-tests-failures.zip"
absent "macOS with -m: nothing deleted from natron_testing" 'natron_testing delete .*macos15-tests(-summary)?\.txt'

if "$here/publish_weekly.sh" -m "$f/$b-macos15-tests.txt" "$b" Linux-x86_64 "$f/$b.dmg" > /dev/null 2>&1; then
    echo "FAIL -m on Linux: accepted"; fails=$((fails + 1))
else
    echo "PASS -m on Linux: refused"
fi

[ $fails = 0 ] && echo "all passed" || { echo "$fails failed"; exit 1; }
