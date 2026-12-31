#!/bin/bash
# Unit test of sdk_release.sh without GitHub: the retention rule (prune -n and find on made-up
# asset lists), the build keys (key, unchanged), the replacement of assets (replace, upload), and
# the tags that keep the source commits of the SDKs (keep, keep-all). Run it after changing sdk_release.sh:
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
# 5b. the two newest SDKs of each architecture are never deleted, however old: the ids and the ERE of
# macos_sdk_build.yml and linux_sdk.yml's prune jobs, three years later, nothing pinned
SDK_ERE='[0-9a-f]+(-[0-9]+-[0-9]+)?'
assets <<'EOF'
2026-09-01T00:00:00Z natron-sdk-macos-arm64-0123456789abcdef-20260901-11.tar.zst +
2026-10-01T00:00:00Z natron-sdk-macos-arm64-0123456789abcdef-20261001-12.tar.zst +
2026-11-01T00:00:00Z natron-sdk-macos-arm64-fedcba9876543210-20261101-13.tar.zst +
2026-08-01T00:00:00Z natron-sdk-macos-x86_64-0123456789abcdef-20260801-10.tar.zst +
2026-09-01T00:00:00Z natron-sdk-linux-aarch64-0123456789abcdef-20260901-21.tar.zst +
EOF
years=$((SDK_RELEASE_NOW + 3 * 365 * 86400))
check "latest SDK: the newest of each architecture kept years later (one of the 2 newest)" \
"natron-sdk-macos-arm64-0123456789abcdef-20260901-11.tar.zst
natron-sdk-macos-arm64-0123456789abcdef-20260901-11.tar.zst.sha256" \
    "$(SDK_RELEASE_NOW=$years deleted -u "$SDK_ERE" macos-sdk natron-sdk-macos-arm64- natron-sdk-macos-x86_64-)"
check "latest SDK: with -K 1 too, only the newest of each architecture stays" \
"natron-sdk-macos-arm64-0123456789abcdef-20260901-11.tar.zst
natron-sdk-macos-arm64-0123456789abcdef-20260901-11.tar.zst.sha256
natron-sdk-macos-arm64-0123456789abcdef-20261001-12.tar.zst
natron-sdk-macos-arm64-0123456789abcdef-20261001-12.tar.zst.sha256" \
    "$(SDK_RELEASE_NOW=$years deleted -K 1 -u "$SDK_ERE" macos-sdk natron-sdk-macos-arm64- natron-sdk-macos-x86_64-)"
check "latest SDK: a Linux architecture's only archive kept years later" "" \
    "$(SDK_RELEASE_NOW=$years deleted -u "$SDK_ERE" linux-sdk natron-sdk-linux-aarch64- natron-sdk-linux-x86_64-)"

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
# 6c. prune -S: the archives without their SOURCES.txt, whatever their age and however few (the
# newest included), except -k; an archive with its SOURCES.txt stays, however old
assets <<'EOF2'
2026-09-01T00:00:00Z natron-sdk-linux-x86_64-1111.tar.zst +
2026-09-01T00:00:10Z natron-sdk-linux-x86_64-1111.SOURCES.txt +
2026-11-29T00:00:00Z natron-sdk-linux-x86_64-2222.tar.zst +
2026-11-29T00:00:00Z natron-sdk-linux-aarch64-2222.tar.zst +
2026-09-20T00:00:00Z natron_package_repo-20260920-1.zip +
2026-09-21T00:00:00Z natron_package_repo-20260921-1.zip +
2026-09-21T00:00:10Z natron_package_repo-20260921-1.SOURCES.txt +
2026-09-22T00:00:00Z natron_package_repo-clangarm64-20260922-1.zip +
EOF2
check "prune -S: every archive without its SOURCES.txt, the newest included" "natron-sdk-linux-aarch64-2222.tar.zst
natron-sdk-linux-aarch64-2222.tar.zst.sha256
natron-sdk-linux-x86_64-2222.tar.zst
natron-sdk-linux-x86_64-2222.tar.zst.sha256" "$(deleted -S -x -k none linux-sdk natron-sdk-linux-x86_64- natron-sdk-linux-aarch64-)"
check "prune -S: -k keeps one" "natron-sdk-linux-aarch64-2222.tar.zst
natron-sdk-linux-aarch64-2222.tar.zst.sha256" \
    "$(deleted -S -x -k natron-sdk-linux-x86_64-2222 linux-sdk natron-sdk-linux-x86_64- natron-sdk-linux-aarch64-)"
check "prune -S: the zips, by their version ERE" "natron_package_repo-20260920-1.zip
natron_package_repo-20260920-1.zip.sha256
natron_package_repo-clangarm64-20260922-1.zip
natron_package_repo-clangarm64-20260922-1.zip.sha256" \
    "$(deleted -S -x -k none -u "$VERSION" windows-mingw-package-repo natron_package_repo- natron_package_repo-clangarm64-)"
# (prune -n -S -x: deleted() passes -n, so the dry runs below call prune itself, with a gh that fails)
mkdir -p "$tmp/nogh"; printf '#!/bin/sh\necho "gh $*" >> "%s"\nexit 1\n' "$tmp/gh-calls" > "$tmp/nogh/gh"; chmod +x "$tmp/nogh/gh"
: > "$tmp/gh-calls"
check "prune -S without -x deletes nothing" "would delete asset natron-sdk-linux-x86_64-2222.tar.zst.sha256
0" "$(awk '/would delete/ { print; exit }' <<< "$(PATH="$tmp/nogh:$PATH" run prune -S linux-sdk natron-sdk-linux-x86_64-)"; grep -c . "$tmp/gh-calls")"
# (head on the whole output, not on a pipe: prune writes more lines after the first, which would
# then get a SIGPIPE, a misleading "Broken pipe" in the log)
check "prune -S without -x says it lists, not deletes" "linux-sdk: listing (dry run) the archives without a SOURCES.txt, of: natron-sdk-linux-x86_64-" \
    "$(head -n 1 <<< "$(PATH="$tmp/nogh:$PATH" run prune -S linux-sdk natron-sdk-linux-x86_64-)")"
s=0; PATH="$tmp/nogh:$PATH" run prune -S -x linux-sdk natron-sdk-linux-x86_64- > /dev/null 2>&1 || s=$?
check "prune -S -x without -k refuses, nothing deleted" "2 0" "$s $(grep -c . "$tmp/gh-calls")"
s=0; PATH="$tmp/nogh:$PATH" run prune -x linux-sdk natron-sdk-linux-x86_64- > /dev/null 2>&1 || s=$?
check "prune -x without -S refuses" "2 0" "$s $(grep -c . "$tmp/gh-calls")"
check "prune -S -x deletes with gh" "gh release delete-asset linux-sdk natron-sdk-linux-x86_64-2222.tar.zst.sha256 -y" \
    "$(PATH="$tmp/nogh:$PATH" run prune -S -x -k other linux-sdk natron-sdk-linux-x86_64- > /dev/null 2>&1; head -1 "$tmp/gh-calls")"
check "prune -S: the plan says why each archive stays" "keep 2026-09-21T00:00:10Z natron_package_repo-20260921-1 (has its SOURCES.txt)" \
    "$(run prune -n -S -u "$VERSION" windows-mingw-package-repo natron_package_repo- | grep '^keep')"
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

# 13. replace (and upload, which uses it): an asset is replaced only once its new file is up. A
# fake gh that keeps the assets of one release in $FAKE_REL ("<id> <name> <first line>" lines),
# logs its calls in $FAKE_REL.log ("upload|delete NAME", "rename OLD NEW"), and fails the upload
# of a file named FAKE_FAIL_UPLOAD (as gh does with --clobber: after deleting the old asset),
# the deletion of the assets that match the pattern FAKE_FAIL_DELETE (the first one only, if the
# file FAKE_FAIL_DELETE_ONCE exists: it is removed; the asset is deleted all the same with
# FAKE_DELETE_THEN_FAIL=1), the renaming of the assets
# FAKE_FAIL_RENAME (names separated by spaces), and a renaming to a name that the release has
# (HTTP 422)
mkdir -p "$tmp/rbin" "$tmp/new"
cat > "$tmp/rbin/gh" <<'GH'
#!/bin/bash
del() { awk -v n="$1" '$2 != n' "$FAKE_REL" > "$FAKE_REL.tmp"; mv "$FAKE_REL.tmp" "$FAKE_REL"; }
has() { awk -v n="$1" '$2 == n { f = 1 } END { exit !f }' "$FAKE_REL"; }
case "$1 $2" in
"release view") cat "$FAKE_REL" ;;
"release delete-asset")
    # shellcheck disable=SC2254 # (a pattern, unquoted on purpose)
    case $4 in
    ${FAKE_FAIL_DELETE:-//})
        [ -z "${FAKE_DELETE_THEN_FAIL:-}" ] || { echo "delete $4" >> "$FAKE_REL.log"; del "$4"; exit 1; }
        [ -n "${FAKE_FAIL_DELETE_ONCE:-}" ] || exit 1
        [ ! -e "$FAKE_FAIL_DELETE_ONCE" ] || { rm "$FAKE_FAIL_DELETE_ONCE"; exit 1; } ;;
    esac
    echo "delete $4" >> "$FAKE_REL.log"; del "$4" ;;
"release upload")
    shift 3
    for f in "$@"; do
        [ "$f" != --clobber ] || continue
        n=$(basename "$f")
        del "$n"
        [ "$n" != "${FAKE_FAIL_UPLOAD:-}" ] || exit 1
        echo "upload $n" >> "$FAKE_REL.log"
        # a new id, never given before (above the last one given and every id in the release)
        id=$(awk -v c="$(cat "$FAKE_REL.id" 2> /dev/null || echo 100)" '$1 > c { c = $1 } END { print c + 1 }' "$FAKE_REL")
        echo "$id" > "$FAKE_REL.id"
        echo "$id $n $(head -1 "$f")" >> "$FAKE_REL"
    done ;;
"api -X")
    # api -X PATCH repos/{owner}/{repo}/releases/assets/ID -f name=NEW
    id=${4##*/} new=${6#name=}
    old=$(awk -v i="$id" '$1 == i { print $2 }' "$FAKE_REL")
    case " ${FAKE_FAIL_RENAME:-} " in *" $old "*) exit 1 ;; esac
    { [ -n "$old" ] && ! has "$new"; } || exit 1
    echo "rename $old $new" >> "$FAKE_REL.log"
    awk -v i="$id" -v n="$new" '$1 == i { $2 = n } { print }' "$FAKE_REL" > "$FAKE_REL.tmp"; mv "$FAKE_REL.tmp" "$FAKE_REL" ;;
*) exit 2 ;;
esac
GH
chmod +x "$tmp/rbin/gh"
mkdir -p "$tmp/rtmp"
rel() { PATH=$tmp/rbin:$PATH RUNNER_TEMP=$tmp/rtmp SDK_RELEASE_ASSETS='' FAKE_REL=$tmp/rel.txt GITHUB_RUN_ID=7 SDK_RELEASE_RETRY_SECONDS=0 run "$@"; }
# the "<name> <first line>" of the assets, sorted
state() { awk '{ print $2, $3 }' "$tmp/rel.txt" | LC_ALL=C sort; }
echo new > "$tmp/new/pkg.tar.xz"
echo newsum > "$tmp/new/pkg.tar.xz.sha256"
echo new > "$tmp/new/other.txt"
old() { printf '%s\n' "1 pkg.tar.xz old" "2 pkg.tar.xz.sha256 oldsum" "3 kept.txt old" > "$tmp/rel.txt"; : > "$tmp/rel.txt.log"; }
: > "$tmp/rel.txt"; : > "$tmp/rel.txt.log"
rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null
check "replace: new names uploaded as they are, the .sha256 last" "upload pkg.tar.xz
upload pkg.tar.xz.sha256" "$(cat "$tmp/rel.txt.log")"
old
rel replace natron_testing "$tmp/new/pkg.tar.xz.sha256" "$tmp/new/pkg.tar.xz" "$tmp/new/other.txt" > /dev/null
check "replace: the new assets, the others kept, nothing left over" "kept.txt old
other.txt new
pkg.tar.xz new
pkg.tar.xz.sha256 newsum" "$(state)"
check "replace: uploaded under temporary names, the old ones set aside (.sha256 first), the new ones renamed (.sha256 last)" "upload uploading-7-pkg.tar.xz
upload other.txt
upload uploading-7-pkg.tar.xz.sha256
rename pkg.tar.xz.sha256 replaced-7-pkg.tar.xz.sha256
rename pkg.tar.xz replaced-7-pkg.tar.xz
rename uploading-7-pkg.tar.xz pkg.tar.xz
rename uploading-7-pkg.tar.xz.sha256 pkg.tar.xz.sha256
delete replaced-7-pkg.tar.xz.sha256
delete replaced-7-pkg.tar.xz" "$(cat "$tmp/rel.txt.log")"
# (GitHub answers a deletion with an HTTP 500 now and then)
old
touch "$tmp/once"
check "replace: a deletion that fails once is tried again" "0
kept.txt old
pkg.tar.xz new
pkg.tar.xz.sha256 newsum" "$(FAKE_FAIL_DELETE='replaced-7-*' FAKE_FAIL_DELETE_ONCE=$tmp/once rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1; echo $?; state)"
old
check "replace: a deletion done but answered with an error is not a failure: no warning" "0
kept.txt old
pkg.tar.xz new
pkg.tar.xz.sha256 newsum
0" "$(FAKE_FAIL_DELETE='replaced-7-*' FAKE_DELETE_THEN_FAIL=1 rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2> "$tmp/err"; echo $?; state; grep -c '^::warning::' "$tmp/err")"
old
check "replace: old assets that can't be deleted: a warning each, and the new ones in place" "0
kept.txt old
pkg.tar.xz new
pkg.tar.xz.sha256 newsum
replaced-7-pkg.tar.xz old
replaced-7-pkg.tar.xz.sha256 oldsum
2" "$(FAKE_FAIL_DELETE='replaced-7-*' rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2> "$tmp/err"; echo $?; state; grep -c '^::warning::could not delete replaced-7-' "$tmp/err")"
old
check "replace: a failed upload fails, and leaves the old assets" "1
kept.txt old
pkg.tar.xz old
pkg.tar.xz.sha256 oldsum" "$(FAKE_FAIL_UPLOAD=uploading-7-pkg.tar.xz rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1; echo $?; state)"
old
check "upload: a failed upload fails, and leaves the old archive and its .sha256" "1
kept.txt old
pkg.tar.xz old
pkg.tar.xz.sha256 oldsum" "$(FAKE_FAIL_UPLOAD=uploading-7-pkg.tar.xz rel upload natron_testing "$tmp/new/pkg.tar.xz" > /dev/null 2>&1; echo $?; state)"
check "replace: a failed upload leaves no staged copy behind" "" "$(ls -A "$tmp/rtmp")"
old
rel upload natron_testing "$tmp/new/pkg.tar.xz" > /dev/null
check "upload: the archive replaced, with its .sha256" "kept.txt old
pkg.tar.xz new
pkg.tar.xz.sha256 $(cd "$tmp/new" && { sha256sum pkg.tar.xz 2> /dev/null || shasum -a 256 pkg.tar.xz; } | cut -d' ' -f1)" "$(state)"
old
check "replace: a failed rename into place fails, and puts the old assets back" "1
kept.txt old
pkg.tar.xz old
pkg.tar.xz.sha256 oldsum
uploading-7-pkg.tar.xz new
uploading-7-pkg.tar.xz.sha256 newsum" "$(FAKE_FAIL_RENAME=uploading-7-pkg.tar.xz rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1; echo $?; state)"
old
check "replace: a failed rename of the .sha256 into place puts the archive back too" "1
kept.txt old
pkg.tar.xz old
pkg.tar.xz.sha256 oldsum
uploading-7-pkg.tar.xz new
uploading-7-pkg.tar.xz.sha256 newsum" "$(FAKE_FAIL_RENAME=uploading-7-pkg.tar.xz.sha256 rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1; echo $?; state)"
old
check "replace: a failed setting aside changes nothing" "1
kept.txt old
pkg.tar.xz old
pkg.tar.xz.sha256 oldsum
uploading-7-pkg.tar.xz new
uploading-7-pkg.tar.xz.sha256 newsum" "$(FAKE_FAIL_RENAME=pkg.tar.xz rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1; echo $?; state)"
old
check "replace: an old asset that can't be put back is named in the error" "1
kept.txt old
pkg.tar.xz old
replaced-7-pkg.tar.xz.sha256 oldsum
uploading-7-pkg.tar.xz new
uploading-7-pkg.tar.xz.sha256 newsum
could not put back: pkg.tar.xz.sha256 (now replaced-7-pkg.tar.xz.sha256)" "$(FAKE_FAIL_RENAME='uploading-7-pkg.tar.xz replaced-7-pkg.tar.xz.sha256' rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2> "$tmp/err"; echo $?; state; grep -o 'could not put back:[^;]*' "$tmp/err")"
PATH=$tmp/rbin:$PATH SDK_RELEASE_ASSETS="" FAKE_REL=$tmp/rel.txt GITHUB_RUN_ID=8 SDK_RELEASE_RETRY_SECONDS=0 run replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1
check "replace: the next run fixes it, nothing left over" "kept.txt old
pkg.tar.xz new
pkg.tar.xz.sha256 newsum" "$(state)"
# an archive in parts: a failed rename of its second part puts the first one back too
echo new > "$tmp/new/a.partaa"; echo new > "$tmp/new/a.partab"; echo newsum > "$tmp/new/a.sha256"
printf '%s\n' "1 a.partaa old" "2 a.partab old" "3 a.sha256 oldsum" > "$tmp/rel.txt"
check "replace: a failed rename of a part puts every part back" "1
a.partaa old
a.partab old
a.sha256 oldsum
uploading-7-a.partaa new
uploading-7-a.partab new
uploading-7-a.sha256 newsum" "$(FAKE_FAIL_RENAME=uploading-7-a.partab rel replace natron_testing "$tmp/new/a.partaa" "$tmp/new/a.partab" "$tmp/new/a.sha256" > /dev/null 2>&1; echo $?; state)"
rel replace natron_testing "$tmp/new/a.partaa" "$tmp/new/a.partab" "$tmp/new/a.sha256" > /dev/null 2>&1
check "replace: the parts replaced by the next run, nothing left over" "a.partaa new
a.partab new
a.sha256 newsum" "$(state)"
old
FAKE_FAIL_RENAME=uploading-7-pkg.tar.xz rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1 || true
# a failed deletion of what run 7 left fails, and leaves no staged copy behind
check "replace: a failed deletion of an earlier replace's leftover leaves no staged copy behind" "1" \
    "$(FAKE_FAIL_DELETE='uploading-7-*' rel replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1; echo $?; ls -A "$tmp/rtmp")"
# (another run, 8, cleans up what run 7 left)
check "replace: what an earlier replace left is deleted first" "0
kept.txt old
pkg.tar.xz new
pkg.tar.xz.sha256 newsum" "$(PATH=$tmp/rbin:$PATH SDK_RELEASE_ASSETS='' FAKE_REL=$tmp/rel.txt GITHUB_RUN_ID=8 SDK_RELEASE_RETRY_SECONDS=0 \
    run replace natron_testing "$tmp/new/pkg.tar.xz" "$tmp/new/pkg.tar.xz.sha256" > /dev/null 2>&1; echo $?; state)"

# keep: the tag sdk/<name> at the source commit of an SDK, with a fake gh that keeps the git
# objects in $FAKE_REFS ("refs/tags/<name> <type> <sha>" lines for the refs, "tags/<sha> <type>
# <sha>" for annotated tags) and logs the creations; for a missing object it prints, as gh does,
# the error's JSON body on stdout and fails; FAKE_REFUSE: GitHub refuses them (as HTTP 403
# for GITHUB_TOKEN at a commit whose workflows differ from the default branch's)
mkdir -p "$tmp/kbin"
cat > "$tmp/kbin/gh" <<'GH'
#!/bin/bash
[ "$1" = api ] || exit 1
case $2 in
-X) # api -X POST repos/{owner}/{repo}/git/refs -f ref=REF -f sha=SHA
    echo "create $6 $8" >> "$FAKE_REFS.log"
    [ -z "${FAKE_REFUSE:-}" ] || { echo "HTTP 403: Resource not accessible by integration" >&2; exit 1; }
    echo "${6#ref=} commit ${8#sha=}" >> "$FAKE_REFS" ;;
*) # api repos/{owner}/{repo}/git/ref/REF or .../git/tags/SHA, --jq '"\(.object.type) \(.object.sha)"'
    o=${2#repos/\{owner\}/\{repo\}/git/}
    case $o in ref/*) o=refs/${o#ref/} ;; esac
    awk -v o="$o" '$1 == o { print $2, $3; f = 1 } END { exit !f }' "$FAKE_REFS" ||
        { echo '{"message":"Not Found","documentation_url":"https://docs.github.com/rest/git/refs#get-a-reference","status":"404"}'; echo "gh: Not Found (HTTP 404)" >&2; exit 1; } ;;
esac
GH
chmod +x "$tmp/kbin/gh"
c1=823bde1b93e8b0aaf2c116e7d7759a71f184f06c c2=2d6fb5d3e46a0cd788d438ddbfa3e36e032037af
t1=1111111111111111111111111111111111111111
: > "$tmp/refs"; rm -f "$tmp/refs.log"
keep() { PATH=$tmp/kbin:$PATH FAKE_REFS=$tmp/refs GH_REPO=O/R run keep "$@"; }
creations() { echo "creations: $(wc -l < "$tmp/refs.log" | tr -d ' ')"; }
check "keep: a new tag" "the tag sdk/natron-sdk-linux-x86_64-k-20261224-1 is at $c1
0
refs/tags/sdk/natron-sdk-linux-x86_64-k-20261224-1 commit $c1" \
    "$(keep natron-sdk-linux-x86_64-k-20261224-1 "$c1" 2>&1; echo $?; cat "$tmp/refs")"
check "keep: the same tag again, nothing made" "0
creations: 1" "$(keep natron-sdk-linux-x86_64-k-20261224-1 "$c1" > /dev/null 2>&1; echo $?; creations)"
check "keep: the tag at another commit fails" "Error: the tag sdk/natron-sdk-linux-x86_64-k-20261224-1 is at $c1, not $c2
1" "$(keep natron-sdk-linux-x86_64-k-20261224-1 "$c2" 2>&1 > /dev/null; echo $?)"
# (an annotated tag, which a git that signs tags makes: the commit it points to)
printf 'refs/tags/sdk/annotated tag %s\ntags/%s commit %s\n' "$t1" "$t1" "$c2" >> "$tmp/refs"
check "keep: an annotated tag at the commit is peeled, nothing made" "the tag sdk/annotated is at $c2
0
creations: 1" "$(keep annotated "$c2" 2>&1; echo $?; creations)"
check "keep: a refused tag fails, with the commands that make it by hand" "Error: cannot make the tag sdk/natron_package_repo-20261224-1 at $c2 in O/R, which keeps the source of natron_package_repo-20261224-1 reachable: make it by hand from a clone (with an account that may push workflow files), then run this again:
  git fetch origin $c2 && git push origin $c2:refs/tags/sdk/natron_package_repo-20261224-1
1" "$(FAKE_REFUSE=1 keep natron_package_repo-20261224-1 "$c2" 2> "$tmp/keep.err" > /dev/null; s=$?; grep -v '^HTTP' "$tmp/keep.err"; echo $s)"
check "keep: not a full sha fails" "1
creations: 2" "$(keep x 823bde1b > /dev/null 2>&1; echo $?; creations)"
check "keep: an empty commit fails" "Error: keep x: '' is not a full commit sha
1" "$(keep x '' 2>&1 > /dev/null; echo $?)"
for bad in 'a b' 'a/b' '../x' 'x;y' '-x' '.x' ''; do
    check "keep: the name '$bad' is refused, nothing made" "1
creations: 2" "$(keep "$bad" "$c1" > /dev/null 2>&1; echo $?; creations)"
done

# keep-all: the tags of every <name>.SOURCES.txt of a release (SDK_RELEASE_ASSETS and
# SDK_RELEASE_FILES instead of the release): one already there, one new, one whose first line
# names no commit (an error, after the others)
mkdir -p "$tmp/kfiles"
printf "Natron's linux-sdk-x86_64 build SDK, commit %s:\n\nmore\n" "$c1" > "$tmp/kfiles/natron-sdk-linux-x86_64-k-20261224-1.SOURCES.txt"
printf "Natron's linux-sdk-aarch64 build SDK, commit %s:\n" "$c2" > "$tmp/kfiles/natron-sdk-linux-aarch64-k-20261224-1.SOURCES.txt"
printf 'not the directions\n' > "$tmp/kfiles/natron-sdk-linux-aarch64-old.SOURCES.txt"
assets <<'EOF2'
2026-12-24T18:17:24Z natron-sdk-linux-x86_64-k-20261224-1.tar.zst +
2026-12-24T18:17:51Z natron-sdk-linux-x86_64-k-20261224-1.SOURCES.txt +
2026-12-24T18:17:29Z natron-sdk-linux-aarch64-k-20261224-1.tar.zst +
2026-12-24T18:17:44Z natron-sdk-linux-aarch64-k-20261224-1.SOURCES.txt +
2026-12-04T13:26:03Z natron-sdk-linux-aarch64-old.SOURCES.txt
EOF2
check "keep-all: every SOURCES.txt of the release, an error for the one without a commit" "the tag sdk/natron-sdk-linux-x86_64-k-20261224-1 is at $c1
the tag sdk/natron-sdk-linux-aarch64-k-20261224-1 is at $c2
Error: linux-sdk: natron-sdk-linux-aarch64-old.SOURCES.txt names no commit on its first line (\"..., commit <sha>:\"): not the directions
1
creations: 3" "$(PATH=$tmp/kbin:$PATH FAKE_REFS=$tmp/refs GH_REPO=O/R SDK_RELEASE_FILES=$tmp/kfiles run keep-all linux-sdk 2>&1; echo $?; creations)"
rm "$tmp/kfiles/natron-sdk-linux-aarch64-old.SOURCES.txt"
grep -v old.SOURCES "$SDK_RELEASE_ASSETS" > "$tmp/assets2" && mv "$tmp/assets2" "$SDK_RELEASE_ASSETS"
check "keep-all: again, nothing made" "0
creations: 3" "$(PATH=$tmp/kbin:$PATH FAKE_REFS=$tmp/refs GH_REPO=O/R SDK_RELEASE_FILES=$tmp/kfiles run keep-all linux-sdk > /dev/null 2>&1; echo $?; creations)"

[ "$failed" = 0 ] && echo "all passed"
exit "$failed"
