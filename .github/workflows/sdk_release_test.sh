#!/bin/bash
# Unit test of sdk_release.sh without GitHub: the retention rule (prune -n and find on made-up
# asset lists) and the build keys (key, unchanged). Run it after changing sdk_release.sh:
# .github/workflows/sdk_release_test.sh (BASH_UNDER_TEST=/bin/bash runs sdk_release.sh with
# another bash, e.g. macOS' bash 3.2).
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/sdk_release.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
# 2026-11-30T12:00:00Z: the cutoff is 2026-10-31T12:00:00Z
export SDK_RELEASE_NOW=1796040000 SDK_RELEASE_ASSETS=$tmp/assets
# the dated ids of the weekly builds, <YYYYMMDD>-<sha> (as the workflows give it)
WEEKLY='[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]+'
# the versions of the Windows package repository, <YYYYMMDD>-<n>
VERSION='[0-9]+-[0-9]+'

run() { "${BASH_UNDER_TEST:-bash}" "$script" "$@"; }

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"; printf '  expected:\n%s\n  actual:\n%s\n' "$2" "$3"
        failed=1
    fi
}

# the assets that prune -n would delete, in order (.sha256 first), and sorted
deleting() { run prune -n "$@" | sed -n 's/^would delete asset //p'; }
deleted() { deleting "$@" | sort; }

# a list of assets: "DATE NAME" lines on stdin; a NAME with its .sha256 ("+" after it)
assets() { while read -r d n s; do echo "$d $n"; [ "$s" != + ] || echo "$d $n.sha256"; done > "$SDK_RELEASE_ASSETS"; }

# 1. Windows: the zips of 2026-11-30 (all recent, their .sha256 uploaded once by hand), two
# environments whose prefixes overlap
assets <<'EOF'
2026-11-25T15:32:58Z natron_package_repo-20261124-1.zip +
2026-11-28T08:19:07Z natron_package_repo-20261126-2.zip +
2026-11-28T19:07:29Z natron_package_repo-20261127-1.zip +
2026-11-30T14:16:17Z natron_package_repo-20261130-1.zip +
2026-11-28T08:19:07Z natron_package_repo-clangarm64-20261126-2.zip +
2026-11-28T19:07:29Z natron_package_repo-clangarm64-20261127-1.zip +
2026-11-30T14:16:17Z natron_package_repo-clangarm64-20261130-1.zip +
EOF
win=(-u "$VERSION" windows-mingw-package-repo natron_package_repo- natron_package_repo-clangarm64-)
check "windows: nothing older than 30 days, nothing deleted" "" "$(deleted "${win[@]}")"
# 2. the same list 60 days later: the 2 newest of each environment stay, and -k keeps a pinned version
later=$((SDK_RELEASE_NOW + 60 * 86400))
check "windows +60 days: the 2 newest of each environment kept" "natron_package_repo-20261124-1.zip
natron_package_repo-20261124-1.zip.sha256
natron_package_repo-20261126-2.zip
natron_package_repo-20261126-2.zip.sha256
natron_package_repo-clangarm64-20261126-2.zip
natron_package_repo-clangarm64-20261126-2.zip.sha256" "$(SDK_RELEASE_NOW=$later deleted "${win[@]}")"
check "windows +60 days, -k: a pinned zip kept" "natron_package_repo-20261124-1.zip
natron_package_repo-20261124-1.zip.sha256
natron_package_repo-clangarm64-20261126-2.zip
natron_package_repo-clangarm64-20261126-2.zip.sha256" \
    "$(SDK_RELEASE_NOW=$later deleted -k natron_package_repo-20261126-2 "${win[@]}")"
# 3. only the UCRT64 prefix given: without the version ERE, the newer clangarm64 zips would
# count as UCRT64 ones, and a UCRT64 zip among its 2 newest would be deleted
check "windows +60 days, one prefix: the clangarm64 zips are not UCRT64 ones" "natron_package_repo-20261124-1.zip
natron_package_repo-20261124-1.zip.sha256
natron_package_repo-20261126-2.zip
natron_package_repo-20261126-2.zip.sha256" \
    "$(SDK_RELEASE_NOW=$later deleted -u "$VERSION" windows-mingw-package-repo natron_package_repo-)"
check "deletion order: the .sha256 first" "natron_package_repo-20261124-1.zip.sha256" \
    "$(SDK_RELEASE_NOW=$later deleting -u "$VERSION" windows-mingw-package-repo natron_package_repo- | head -1)"
# 4. zips without their .sha256 are incomplete: never among the 2 newest, deleted after 30 days
# unless pinned (why the .sha256 of the zips published before #2156 must be uploaded first)
assets <<'EOF'
2026-09-01T00:00:00Z natron_package_repo-20260901-1.zip
2026-09-02T00:00:00Z natron_package_repo-20260902-1.zip
2026-09-03T00:00:00Z natron_package_repo-20260903-1.zip +
EOF
check "windows: zips without .sha256 are deleted after 30 days, unless pinned" "natron_package_repo-20260901-1.zip" \
    "$(deleted -k natron_package_repo-20260902-1 -u "$VERSION" windows-mingw-package-repo natron_package_repo-)"

# 5. macOS: split archives with their .sha256; an incomplete upload (parts, no .sha256) isn't
# one of the 2 newest, nor an orphan .sha256 (an interrupted prune); another architecture and
# unrelated assets are left alone
assets <<'EOF'
2026-09-01T10:00:00Z natron-sdk-macos-arm64-aaaa.tar.zst.partaa
2026-09-01T10:05:00Z natron-sdk-macos-arm64-aaaa.tar.zst.partab
2026-09-01T10:06:00Z natron-sdk-macos-arm64-aaaa.tar.zst.sha256
2026-10-01T10:00:00Z natron-sdk-macos-arm64-bbbb.tar.zst.partaa
2026-10-01T10:05:00Z natron-sdk-macos-arm64-bbbb.tar.zst.partab
2026-10-01T10:06:00Z natron-sdk-macos-arm64-bbbb.tar.zst.sha256
2026-10-15T10:00:00Z natron-sdk-macos-arm64-cccc.tar.zst.partaa
2026-10-15T10:06:00Z natron-sdk-macos-arm64-cccc.tar.zst.sha256
2026-10-20T10:00:00Z natron-sdk-macos-arm64-dddd.tar.zst.partaa
2026-10-21T10:00:00Z natron-sdk-macos-arm64-ffff.tar.zst.sha256
2026-08-01T10:00:00Z natron-sdk-macos-x86_64-eeee.tar.zst.partaa
2026-08-01T10:06:00Z natron-sdk-macos-x86_64-eeee.tar.zst.sha256
2026-01-01T00:00:00Z README.txt
EOF
check "macos: the newest two older than 30 days are kept, the rest and the incomplete ones deleted" \
"natron-sdk-macos-arm64-aaaa.tar.zst.partaa
natron-sdk-macos-arm64-aaaa.tar.zst.partab
natron-sdk-macos-arm64-aaaa.tar.zst.sha256
natron-sdk-macos-arm64-dddd.tar.zst.partaa
natron-sdk-macos-arm64-ffff.tar.zst.sha256" \
    "$(deleted macos-sdk natron-sdk-macos-arm64- natron-sdk-macos-x86_64-)"
check "macos: an architecture that isn't given is left alone" "" "$(deleted macos-sdk natron-sdk-macos-x86_64-)"
check "find: complete archives of the prefix, newest first" "2026-10-15T10:06:00Z natron-sdk-macos-arm64-cccc
2026-10-01T10:06:00Z natron-sdk-macos-arm64-bbbb
2026-09-01T10:06:00Z natron-sdk-macos-arm64-aaaa" "$(run find macos-sdk natron-sdk-macos-arm64-)"

# 6. Linux: archives in the last 30 days are all kept, however many; a whole file without its
# .sha256 (a failed upload) is incomplete: find doesn't return it
assets <<'EOF'
2026-11-01T00:00:00Z natron-sdk-linux-x86_64-1111.tar.zst +
2026-11-10T00:00:00Z natron-sdk-linux-x86_64-2222.tar.zst +
2026-11-20T00:00:00Z natron-sdk-linux-x86_64-3333.tar.zst +
2026-11-25T00:00:00Z natron-sdk-linux-x86_64-4444.tar.zst
2026-10-01T00:00:00Z natron-sdk-linux-x86_64-0000.tar.zst +
EOF
check "linux: all recent archives kept, the older one deleted" "natron-sdk-linux-x86_64-0000.tar.zst
natron-sdk-linux-x86_64-0000.tar.zst.sha256" "$(deleted linux-sdk natron-sdk-linux-x86_64- natron-sdk-linux-aarch64-)"
check "find: a whole file without its .sha256 is not found" "natron-sdk-linux-x86_64-3333" \
    "$(run find linux-sdk natron-sdk-linux-x86_64- | head -1 | cut -d' ' -f2)"
# 6b. the directions to an SDK's source, <id>.SOURCES.txt and <id>.sources.tar.xz (source-archive.sh
# collect -S), go with their archive: find returns the archive once, prune deletes them with it.
# (<id>-SOURCES.txt would be an archive of its own, <id>-SOURCES, with the default ERE.)
assets <<'EOF'
2026-09-01T00:00:00Z natron-sdk-linux-x86_64-1111.tar.zst +
2026-09-01T00:00:10Z natron-sdk-linux-x86_64-1111.SOURCES.txt +
2026-09-01T00:00:20Z natron-sdk-linux-x86_64-1111.sources.tar.xz +
2026-09-10T00:00:00Z natron-sdk-linux-x86_64-2222.tar.zst +
2026-09-20T00:00:00Z natron-sdk-linux-x86_64-3333.tar.zst +
2026-09-20T00:00:10Z natron-sdk-linux-x86_64-3333.SOURCES.txt +
2026-09-20T00:00:20Z natron-sdk-linux-x86_64-3333.sources.tar.xz +
2026-09-20T00:00:00Z natron_package_repo-20260920-1.zip +
2026-09-20T00:00:10Z natron_package_repo-20260920-1.SOURCES.txt +
2026-09-20T00:00:20Z natron_package_repo-20260920-1.sources.tar.xz +
EOF
check "sources: find returns each archive once, its SOURCES files included" "2026-09-20T00:00:20Z natron-sdk-linux-x86_64-3333
2026-09-10T00:00:00Z natron-sdk-linux-x86_64-2222
2026-09-01T00:00:20Z natron-sdk-linux-x86_64-1111" "$(run find linux-sdk natron-sdk-linux-x86_64-)"
check "sources: prune deletes them with their archive" "natron-sdk-linux-x86_64-1111.SOURCES.txt
natron-sdk-linux-x86_64-1111.SOURCES.txt.sha256
natron-sdk-linux-x86_64-1111.sources.tar.xz
natron-sdk-linux-x86_64-1111.sources.tar.xz.sha256
natron-sdk-linux-x86_64-1111.tar.zst
natron-sdk-linux-x86_64-1111.tar.zst.sha256" "$(deleted linux-sdk natron-sdk-linux-x86_64- | LC_ALL=C sort)"
check "sources: with the zips' version ERE too" "natron_package_repo-20260920-1" \
    "$(run find -u "$VERSION" windows-mingw-package-repo natron_package_repo- | cut -d' ' -f2)"
# 7. an empty release
: > "$SDK_RELEASE_ASSETS"
check "empty release: nothing to delete" "" "$(deleted linux-sdk natron-sdk-linux-x86_64-)"
check "empty release: nothing found" "" "$(run find linux-sdk natron-sdk-linux-x86_64-)"

# 8. weekly packages: one archive is all the assets of one build (<date>-<sha>), the package and
# its test results; the stable names on the same release are never deleted, with the dated ERE
assets <<'EOF'
2026-09-06T08:00:00Z Natron-RB-2.6-Linux-x86_64-20260906-1111111.tar.xz +
2026-09-06T08:00:20Z Natron-RB-2.6-Linux-x86_64-20260906-1111111-tests.txt +
2026-09-13T08:00:00Z Natron-RB-2.6-Linux-x86_64-20260913-2222222.tar.xz +
2026-09-13T08:00:20Z Natron-RB-2.6-Linux-x86_64-20260913-2222222-tests.txt +
2026-09-20T08:00:00Z Natron-RB-2.6-Linux-x86_64-20260920-3333333.tar.xz +
2026-09-20T08:00:20Z Natron-RB-2.6-Linux-x86_64-20260920-3333333-tests-summary.txt +
2026-09-20T08:00:30Z Natron-RB-2.6-Linux-x86_64-20260920-3333333-build-key.txt +
2026-09-20T08:00:00Z Natron-RB-2.6-Linux-x86_64.tar.xz +
2026-09-20T08:00:00Z Natron-RB-2.6-Linux-x86_64-build-key.txt
2026-09-20T08:00:00Z Natron-RB-2.6-Linux-x86_64-latest.tar.xz +
2026-09-20T08:00:00Z Natron-RB-2.6-Linux-x86_64-20260920-cafe.txt
2026-09-20T08:00:00Z Natron-RB-2.6-Linux-aarch64-20260920-3333333.tar.xz +
EOF
weekly=(-u "$WEEKLY" natron-weekly)
check "weekly: the 2 newest builds kept with all their assets, the stable names untouched" \
"Natron-RB-2.6-Linux-x86_64-20260906-1111111-tests.txt
Natron-RB-2.6-Linux-x86_64-20260906-1111111-tests.txt.sha256
Natron-RB-2.6-Linux-x86_64-20260906-1111111.tar.xz
Natron-RB-2.6-Linux-x86_64-20260906-1111111.tar.xz.sha256" \
    "$(deleted "${weekly[@]}" Natron-RB-2.6-Linux-x86_64- Natron-RB-2.6-Linux-aarch64-)"
check "weekly +60 days: only dated names deleted (-latest, the stable and odd names stay)" "" \
    "$(SDK_RELEASE_NOW=$later deleted "${weekly[@]}" Natron-RB-2.6-Linux-x86_64- | grep -v -- '-2026[0-9]*-[0-9a-f]\{7\}' || true)"
check "weekly find: builds newest first" "2026-09-20T08:00:30Z Natron-RB-2.6-Linux-x86_64-20260920-3333333
2026-09-13T08:00:20Z Natron-RB-2.6-Linux-x86_64-20260913-2222222
2026-09-06T08:00:20Z Natron-RB-2.6-Linux-x86_64-20260906-1111111" \
    "$(run find "${weekly[@]}" Natron-RB-2.6-Linux-x86_64-)"
# 9. a plug-in repository's natron_testing: stable names next to dated builds
assets <<'EOF'
2026-08-01T00:00:00Z openfx-io-master-Linux-x86_64-20260801-abcdef1.tar.xz +
2026-08-08T00:00:00Z openfx-io-master-Linux-x86_64-20260808-abcdef2.tar.xz +
2026-08-15T00:00:00Z openfx-io-master-Linux-x86_64-20260815-abcdef3.tar.xz +
2026-08-15T00:00:00Z openfx-io-master-Linux-x86_64-latest.tar.xz +
2026-08-15T00:00:00Z openfx-io-build-ubuntu_24-testing.zip
EOF
check "plug-in release: only the old dated build deleted, not -latest" "openfx-io-master-Linux-x86_64-20260801-abcdef1.tar.xz
openfx-io-master-Linux-x86_64-20260801-abcdef1.tar.xz.sha256" \
    "$(deleted "${weekly[@]}" openfx-io-master-Linux-x86_64- openfx-io-)"

# 10. build keys: the order of the inputs doesn't matter, any change of one does
k1=$(run key -i "$tmp/i1" natron=abc openfx-io=def sdk=123)
k2=$(printf '%s\n' sdk=123 openfx-io=def natron=abc | run key)
k3=$(run key natron=abc openfx-io=deg sdk=123)
check "key: independent of the order" "$k1" "$k2"
check "key: a SHA-256" yes "$([[ "$k1" =~ ^[0-9a-f]{64}$ ]] && echo yes || echo no)"
check "key: the inputs file" "natron=abc
openfx-io=def
sdk=123" "$(cat "$tmp/i1")"
check "key: a changed input changes the key" different "$([ "$k1" = "$k3" ] && echo same || echo different)"
check "key: not NAME=VALUE is an error" 2 "$(run key natron=abc oops 2> /dev/null; echo $?)"
check "key: no input is an error" 2 "$(run key < /dev/null > /dev/null 2>&1; echo $?)"
# unchanged: the key of the newest weekly build of the prefix
assets <<'EOF'
2026-09-13T08:00:00Z Natron-RB-2.6-Linux-x86_64-20260913-2222222.tar.xz +
2026-09-13T08:00:01Z Natron-RB-2.6-Linux-x86_64-20260913-2222222-build-key.txt +
2026-09-20T08:00:00Z Natron-RB-2.6-Linux-x86_64-20260920-3333333.tar.xz +
2026-09-20T08:00:01Z Natron-RB-2.6-Linux-x86_64-20260920-3333333-build-key.txt +
EOF
mkdir "$tmp/files"
export SDK_RELEASE_FILES=$tmp/files
lin=("${weekly[@]}" Natron-RB-2.6-Linux-x86_64-)
check "unchanged: no key recorded, changed" 1 "$(run unchanged "${lin[@]}" "$k1" > /dev/null; echo $?)"
echo "$k1" > "$tmp/files/Natron-RB-2.6-Linux-x86_64-20260913-2222222-build-key.txt"
check "unchanged: the key of an older build only, changed" 1 "$(run unchanged "${lin[@]}" "$k1" > /dev/null; echo $?)"
echo "$k1" > "$tmp/files/Natron-RB-2.6-Linux-x86_64-20260920-3333333-build-key.txt"
check "unchanged: the key of the newest build" 0 "$(run unchanged "${lin[@]}" "$k1" > /dev/null; echo $?)"
check "unchanged: says since when" "unchanged since 2026-09-20T08:00:01Z ($k1): Natron-RB-2.6-Linux-x86_64-20260920-3333333 on natron-weekly" \
    "$(run unchanged "${lin[@]}" "$k1")"
check "unchanged: another key, changed" 1 "$(run unchanged "${lin[@]}" "$k3" > /dev/null; echo $?)"
check "unchanged: no build of the prefix, changed" 1 "$(run unchanged "${weekly[@]}" Natron-RB-2.6-Linux-aarch64- "$k1" > /dev/null; echo $?)"

# 11. ids: the archives of the files to upload
check "ids" "Natron-RB-2.6-macOS-arm64-20261206-f5b14d4" "$(printf '%s\n' dist/Natron-RB-2.6-macOS-arm64-20261206-f5b14d4.dmg Natron-RB-2.6-macOS-arm64-20261206-f5b14d4-tests.txt other.txt | run ids -u "$WEEKLY" Natron-RB-2.6-macOS-arm64-)"

# 12. upload creates a missing release without --target (a tag at GITHUB_SHA can be refused,
# #2370), and stops with the command to create it by hand when it can't; with a fake gh that logs
# its arguments ("release view" fails until the release has been created)
mkdir "$tmp/bin"
cat > "$tmp/bin/gh" <<'GH'
#!/bin/bash
echo "gh $*" >> "$FAKE_GH_LOG"
case "$1 $2" in
"release view") [ -e "$FAKE_GH_LOG.created" ] ;;
"release create")
    # race: another job creates the release first, so this create fails
    [ "$FAKE_GH_CREATE" = fail ] || touch "$FAKE_GH_LOG.created"
    [ "$FAKE_GH_CREATE" = ok ] ;;
esac
GH
chmod +x "$tmp/bin/gh"
echo data > "$tmp/pkg.tar.xz"
: > "$SDK_RELEASE_ASSETS"
upload() {
    PATH=$tmp/bin:$PATH FAKE_GH_LOG=$tmp/gh.log FAKE_GH_CREATE=$1 GITHUB_SHA=0123abc GH_REPO=O/R \
        run upload natron_testing "$tmp/pkg.tar.xz"
}
rm -f "$tmp/gh.log"*
upload ok > /dev/null
check "upload: a missing release is created without --target, then the asset is uploaded" \
    "gh release create natron_testing --prerelease --title natron_testing
gh release upload natron_testing --clobber $tmp/pkg.tar.xz" \
    "$(grep -E '^gh release (create|upload)' "$tmp/gh.log" | sed 's/ --notes .*//' | head -2)"
rm -f "$tmp/gh.log"*
check "upload: a release that can't be created stops the upload, with the command to create it" "Error: cannot create the release natron_testing of O/R: create it by hand, then run this again:
  gh release create natron_testing --prerelease --title natron_testing --notes Kept\\ 30\\ days\\;\\ the\\ 2\\ newest\\ of\\ each\\ platform\\ and\\ architecture\\ are\\ always\\ kept. -R O/R
1
uploads: 0" "$(upload fail 2>&1 > /dev/null; echo $?; echo "uploads: $(grep -c '^gh release upload' "$tmp/gh.log")")"
rm -f "$tmp/gh.log"*
check "upload: a release that another job created meanwhile is used" "0
uploads: 2" "$(upload race > /dev/null 2>&1; echo $?; echo "uploads: $(grep -c '^gh release upload' "$tmp/gh.log")")"

# download: a gh that serves the files of $tmp/rel (an asset in parts, and its .sha256)
mkdir -p "$tmp/dlbin" "$tmp/rel"
cat > "$tmp/dlbin/gh" <<'GH'
#!/bin/bash
# gh release download TAG -D DIR -p PATTERN
[ "$1 $2" = "release download" ] || exit 1
shift 3
while [ $# -gt 0 ]; do case $1 in -D) d=$2; shift 2 ;; -p) p=$2; shift 2 ;; *) shift ;; esac; done
n=0
for f in "$FAKE_GH_DIR"/$p; do [ -e "$f" ] || continue; cp "$f" "$d/"; n=$((n + 1)); done
[ "$n" -gt 0 ]
GH
chmod +x "$tmp/dlbin/gh"
printf 'part one\n' > "$tmp/rel/sdk.tar.zst.partaa"
printf 'part two\n' > "$tmp/rel/sdk.tar.zst.partab"
sum=$(cat "$tmp/rel/sdk.tar.zst.part"* | { sha256sum 2> /dev/null || shasum -a 256; } | cut -d' ' -f1)
echo "$sum  sdk.tar.zst" > "$tmp/rel/sdk.tar.zst.sha256"
download() { PATH=$tmp/dlbin:$PATH FAKE_GH_DIR=$tmp/rel run download "$@"; }
check "download: the parts joined and checked" "0
part one
part two" "$(download macos-sdk sdk.tar.zst "$tmp/dl" > /dev/null 2>&1; echo $?; cat "$tmp/dl/sdk.tar.zst")"
check "download -s: the pinned SHA-256 matches" "0" "$(download -s "$sum" macos-sdk sdk.tar.zst "$tmp/dl" > /dev/null 2>&1; echo $?)"
check "download -s: another SHA-256 fails at once, without the archive" "1
no archive" "$(download -s 0123 macos-sdk sdk.tar.zst "$tmp/dl" > /dev/null 2>&1; echo $?; [ -e "$tmp/dl/sdk.tar.zst" ] || echo no archive)"

# 7. the Linux SDKs pinned by tools/sdk-pins.txt, <key>-<YYYYMMDD>-<run>, next to the older <hash>
# archives (the ERE and the -k of linux_sdk.yml's publish job): the two newest of each arch and the
# recent ones stay, and so does a pinned one
assets <<'EOF'
2026-09-01T00:00:00Z natron-sdk-linux-x86_64-abbfdc6db04b72a3.tar.zst +
2026-09-15T00:00:00Z natron-sdk-linux-x86_64-abbfdc6db04b72a3-20260915-111.tar.zst +
2026-10-01T00:00:00Z natron-sdk-linux-x86_64-abbfdc6db04b72a3-20261001-222.tar.zst +
2026-11-20T00:00:00Z natron-sdk-linux-x86_64-abbfdc6db04b72a3-20261120-333.tar.zst +
2026-09-01T00:00:00Z natron-sdk-linux-aarch64-abbfdc6db04b72a3-20260901-444.tar.zst +
EOF
linux=(-u '[0-9a-f]+(-[0-9]+-[0-9]+)?' linux-sdk natron-sdk-linux-x86_64-)
check "linux pins: the old hash archive and the older dated one deleted" "natron-sdk-linux-x86_64-abbfdc6db04b72a3-20260915-111.tar.zst
natron-sdk-linux-x86_64-abbfdc6db04b72a3-20260915-111.tar.zst.sha256
natron-sdk-linux-x86_64-abbfdc6db04b72a3.tar.zst
natron-sdk-linux-x86_64-abbfdc6db04b72a3.tar.zst.sha256" "$(deleted "${linux[@]}" | LC_ALL=C sort)"
check "linux pins, -k: a pinned SDK kept" "natron-sdk-linux-x86_64-abbfdc6db04b72a3.tar.zst
natron-sdk-linux-x86_64-abbfdc6db04b72a3.tar.zst.sha256" \
    "$(deleted -k natron-sdk-linux-x86_64-abbfdc6db04b72a3-20260915-111 "${linux[@]}" | LC_ALL=C sort)"

[ "$failed" = 0 ] && echo "all passed"
exit "$failed"
