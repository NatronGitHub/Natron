#!/bin/bash
# Unit test of macos_sdk.sh without GitHub: pin (missing, malformed, stale and current pins),
# where (the macos-sdk release, or the run of an artifact) and download of an artifact (a fake gh:
# checked against a SHA-256, or the artifact's own .sha256). Run it after changing macos_sdk.sh:
# .github/workflows/macos_sdk_test.sh
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/macos_sdk.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
export SDK_PINS=$tmp/pins SDK_RELEASE_ASSETS=$tmp/assets SDK_RELEASE_NOW=1796040000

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
echo "macos-arm64 $id $sum" > "$SDK_PINS"
check "pin: the current definition" "$id $sum" "$("$script" pin arm64)"
check "pin: another arch is not pinned" "status 1" "$(pin x86_64 | tail -1)"
echo "macos-arm64 natron-sdk-macos-arm64-0123456789abcdef-20261214-123456789 $sum" > "$SDK_PINS"
check "pin: stale" "::error::the pinned macOS arm64 SDK natr
status 1" "$(pin arm64)"
echo "macos-arm64 $id 0123" > "$SDK_PINS"
check "pin: no SHA-256" "status 1" "$(pin arm64 | tail -1)"
echo "macos-arm64 natron-sdk-macos-arm64-$key $sum" > "$SDK_PINS"
check "pin: an id without date and run" "status 1" "$(pin arm64 | tail -1)"

echo "macos-arm64 natron-sdk-macos-arm64-0123456789abcdef-20261214-123456789 $sum" > "$SDK_PINS"
check "pin any: a stale pin, for an update" "natron-sdk-macos-arm64-0123456789abcdef-20261214-123456789 $sum" "$("$script" pin arm64 any)"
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
mv "$tmp/artifact/natron-sdk.tar.zst" "$tmp/artifact/natron-sdk-full.tar.zst"
echo "$good" > "$tmp/artifact/natron-sdk-full.tar.zst.sha256"
check "download: a full SDK, with its own .sha256" "0" "$(dl "$id-full" 123 "$tmp/d" "" natron-sdk-full.tar.zst)"
echo "$sum" > "$tmp/artifact/natron-sdk-full.tar.zst.sha256"
check "download: a full SDK whose .sha256 differs fails" "1" "$(dl "$id-full" 123 "$tmp/d" "" natron-sdk-full.tar.zst)"
check "where: an unreadable release (gh fails): the artifact, with a warning" "::warning::cannot read the macos-sdk release of o/r: looking for the SDK $id as an artifact of its run
123456789" "$(SDK_RELEASE_ASSETS='' PATH=$tmp/bin:$PATH GITHUB_REPOSITORY=o/r "$script" where "$id" 2>&1)"

[ "$failed" = 0 ] && echo "all passed"
exit "$failed"
