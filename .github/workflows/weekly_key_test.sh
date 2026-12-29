#!/bin/bash
# Unit test of the key step of weekly_key.yml without GitHub: runs its script (taken from the
# workflow) on made-up asset lists (sdk_release.sh's SDK_RELEASE_ASSETS and SDK_RELEASE_FILES) and
# checks its outputs: unchanged, and builds, the published build of each PREFIX whose newest build
# has the key, which the rolling test jobs test on an unchanged week. Run it after changing
# weekly_key.yml. Needs jq (as the GitHub runners have).
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
yml=$root/.github/workflows/weekly_key.yml
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"; printf '  expected:\n%s\n  actual:\n%s\n' "$2" "$3"
        failed=1
    fi
}

# the run script of the step "id: key": the lines after its "run: |", without their indentation,
# up to the first non-blank line indented less
awk '/^      - id: key$/ { step = 1; next }
     step && /^        run: \|$/ { run = 1; next }
     run && /^ {0,9}[^ ]/ { exit }
     run { sub(/^          /, ""); print }' "$yml" > "$tmp/key.sh"
[ -s "$tmp/key.sh" ] || { echo "FAIL the key step's script of weekly_key.yml not found"; exit 1; }

# the workflow's checkout of NatronGitHub/Natron (natron-ci), here this one
mkdir -p "$tmp/work/natron-ci/.github/workflows"
ln -s "$root/.github/workflows/sdk_release.sh" "$tmp/work/natron-ci/.github/workflows/sdk_release.sh"
mkdir "$tmp/files"
export SDK_RELEASE_ASSETS=$tmp/assets SDK_RELEASE_FILES=$tmp/files TAG=natron_testing
export ID_REGEX='[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]+'
export KEY_INPUTS='self=1111111111111111111111111111111111111111
sdk.linux=natron-sdk-linux-x86_64-abc'
x86=openfx-io-master-Linux-x86_64-
arm=openfx-io-master-Linux-aarch64-
key=$("$root/.github/workflows/sdk_release.sh" key <<< "$KEY_INPUTS")

# run PATTERN: runs the step; its outputs in $tmp/out (NAME=VALUE lines)
run() {
    rm -rf "$tmp/runner" && mkdir "$tmp/runner"
    export PATTERN=$1 RUNNER_TEMP=$tmp/runner GITHUB_OUTPUT=$tmp/out GITHUB_STEP_SUMMARY=$tmp/summary
    : > "$GITHUB_OUTPUT"; : > "$GITHUB_STEP_SUMMARY"
    (cd "$tmp/work" && bash -eo pipefail "$tmp/key.sh") > "$tmp/log" 2>&1 || { echo "FAIL the step failed:"; cat "$tmp/log"; failed=1; }
}
out() { sed -n "s/^$1=//p" "$tmp/out"; }

# the newest builds of both prefixes (the older ones have another key), each asset with its .sha256
sed 'p; s/$/.sha256/' > "$SDK_RELEASE_ASSETS" <<'EOF'
2026-12-13T08:00:00Z openfx-io-master-Linux-x86_64-20261213-aaaaaaa.tar.xz
2026-12-13T08:00:01Z openfx-io-master-Linux-x86_64-20261213-aaaaaaa-build-key.txt
2026-12-20T08:00:00Z openfx-io-master-Linux-x86_64-20261220-bbbbbbb.tar.xz
2026-12-20T08:00:01Z openfx-io-master-Linux-x86_64-20261220-bbbbbbb-build-key.txt
2026-12-20T08:00:00Z openfx-io-master-Linux-aarch64-20261220-bbbbbbb.tar.xz
2026-12-20T08:00:01Z openfx-io-master-Linux-aarch64-20261220-bbbbbbb-build-key.txt
EOF
echo old > "$tmp/files/${x86}20261213-aaaaaaa-build-key.txt"
echo "$key" > "$tmp/files/${x86}20261220-bbbbbbb-build-key.txt"
echo "$key" > "$tmp/files/${arm}20261220-bbbbbbb-build-key.txt"

run "$x86 $arm"
check "both prefixes have the key: unchanged" true "$(out unchanged)"
check "both prefixes have the key: their newest builds" \
    "{\"$x86\":\"${x86}20261220-bbbbbbb\",\"$arm\":\"${arm}20261220-bbbbbbb\"}" "$(out builds)"
check "the workflow expression's lookup of a prefix" "${arm}20261220-bbbbbbb" "$(out builds | jq -r --arg p "$arm" '.[$p]')"
check "the summary says the rolling tests test these builds" 1 "$(grep -c 'the rolling tests test these builds' "$tmp/summary")"
check "the key" "$key" "$(out key)"

echo other > "$tmp/files/${arm}20261220-bbbbbbb-build-key.txt"
run "$x86 $arm"
check "one prefix with another key: changed" false "$(out unchanged)"
check "one prefix with another key: the build of the other" "{\"$x86\":\"${x86}20261220-bbbbbbb\"}" "$(out builds)"
check "changed: no summary" 0 "$(wc -l < "$tmp/summary" | tr -d ' ')"

run ""
check "no pattern: changed" false "$(out unchanged)"
check "no pattern: no build" '{}' "$(out builds)"

if [ $failed != 0 ]; then echo "Some weekly_key.yml tests FAILED."; exit 1; fi
echo "All weekly_key.yml tests passed."
