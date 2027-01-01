#!/bin/bash
# Publish one package of a weekly or on-demand run of RB-2.6 (the natron_testing jobs of
# linux_packages.yml, build_installer.yml and macos_dmg_publish.yml, for macos_arm64.yml and
# macos_x86_64.yml), with its Natron-Tests results and its build key. gh reads GH_TOKEN and GH_REPO
# from the environment; GITHUB_REF_NAME, GITHUB_SHA and BUILD_DATE (YYYYMMDD, the key job's date)
# must be set.
#
#   publish_weekly.sh [-m FILE]... [-S DIR] BUILD_NAME PLATFORM FILE...
#
# Every FILE is BUILD_NAME<suffix> (e.g. BUILD_NAME.tar.xz, -tests.txt, -unit_tests_failures.zip,
# -build-key.txt), PLATFORM is <OS>-<arch> (e.g. Linux-x86_64, macOS-arm64). Each FILE replaces
# the stable asset Natron-<branch>-PLATFORM<suffix> of natron_testing (attach_to_prerelease.sh -r),
# and is added to natron-weekly as Natron-<branch>-PLATFORM-<BUILD_DATE>-<commit><suffix>
# (sdk_release.sh upload), whose builds of PLATFORM older than 30 days are then deleted, except
# the two newest (sdk_release.sh prune). See "The natron_testing pre-release" and "The
# natron-weekly pre-release" in Documentation/source/maintainers/github-builds.rst.
#
# -m: the macOS 15 results (BUILD_NAME-macos15<suffix>), for a macOS PLATFORM: they replace
# Natron-<branch>-PLATFORM-macos15<suffix> on natron_testing and go to natron-weekly with the
# others. The macOS 15 results of an earlier run that this run doesn't replace (all of them
# without -m, when that test job got no runner) are deleted from natron_testing, so that all the
# PLATFORM assets there come from this run.
#
# Then LATEST_WEEKLY-PLATFORM.txt, the update feed of the weekly builds that snapshots of PLATFORM read
# (version_feed.sh: the version of Global/Macros.h, BUILD_DATE and GITHUB_SHA), replaces its copy on natron-weekly
# (a stable name: prune only deletes the dated Natron-<branch>-PLATFORM-<date>-<commit> names). natron-weekly stays a
# pre-release, so that releases/latest is the latest stable release.
#
# -S: the package's docs/sources (macOS: Contents/Resources/sources), whose corresponding source
# goes to GitHub first, before anything else is uploaded (tools/license/source-archive.sh
# publish): the files of the folder Natron-<commit> to natron-sources, the upstream files that
# GitHub lacks to the natron-sources-upstream-<N> releases. A failure fails the job, and the
# package is not published. Last, after the package and its feed, the natron-sources folders
# uploaded more than 30 days ago whose commit has no package left on natron-weekly or
# natron_testing, and isn't this run's, are deleted (prune -G -d 30). When those lists can't be
# read, or are empty, the job fails (::error::) and nothing is pruned; a failed prune fails it
# too (tests: SOURCE_ARCHIVE_SH, a stub of source-archive.sh).
#
# The build key (the FILEs -build-key.txt and -build-inputs.txt) goes up last among the build's files on
# natron-weekly (one upload per file), where it marks the build as complete (sdk_release.sh unchanged). On
# natron_testing it goes up with the package, in one gh upload, whose files gh sends in parallel.
set -euo pipefail

usage() { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
m15=() sources=''
while getopts m:S: opt; do
    case $opt in
    m) m15+=("$OPTARG") ;;
    S) sources=$OPTARG; [ -f "$sources/SOURCES-MANIFEST.txt" ] || { echo "Error: -S $sources has no SOURCES-MANIFEST.txt"; exit 2; } ;;
    *) usage ;;
    esac
done
shift $((OPTIND - 1))
[ $# -ge 3 ] || usage
build=$1 platform=$2
shift 2
: "${GITHUB_REF_NAME:?}" "${GITHUB_SHA:?}" "${BUILD_DATE:?}"
dir=$(dirname "$0")
stable=Natron-$GITHUB_REF_NAME-$platform
case $platform in
macOS-*) ;;
*) [ ${#m15[@]} = 0 ] || { echo "Error: -m is for a macOS PLATFORM, not $platform"; exit 2; } ;;
esac

# the corresponding source first: no package without it
sa=${SOURCE_ARCHIVE_SH:-$dir/../../tools/license/source-archive.sh}
[ -z "$sources" ] || "$sa" publish -n "$GITHUB_SERVER_URL/$GITHUB_REPOSITORY" "$sources"

# the build key last
files=() key=()
for f in "$@"; do
    case $f in
    *-build-key.txt | *-build-inputs.txt) key+=("$f") ;;
    *) files+=("$f") ;;
    esac
done

if [ "${platform#macOS-}" != "$platform" ]; then
    # natron_testing: the macOS 15 results before the package
    uploaded=''
    if [ ${#m15[@]} -gt 0 ]; then
        "$dir/attach_to_prerelease.sh" -r "$build-macos15" "$stable-macos15" natron_testing "${m15[@]}"
        for f in "${m15[@]}"; do
            suffix=${f##*/}
            suffix=${suffix#"$build-macos15"}
            [ "$suffix" != -unit_tests_failures.zip ] || suffix=-tests-failures.zip
            uploaded="$uploaded $stable-macos15$suffix"
        done
    fi
    # attach_to_prerelease.sh already deletes a stale failures zip when -m is given
    assets=$(gh release view natron_testing --json assets --jq '.assets[].name')
    for a in "$stable"-macos15-tests.txt "$stable"-macos15-tests-summary.txt \
        "$stable"-macos15-tests-failures.zip "$stable"-macos15-tests-failures.zip.sha256; do
        case " $uploaded " in *" $a "* | *" ${a%.sha256} "*) continue ;; esac
        if grep -q -x -F -- "$a" <<< "$assets"; then
            echo "No $a in this run: deleting that of an earlier run"
            gh release delete-asset natron_testing "$a" -y
        fi
    done
fi
# the package with its key (one gh upload: no order among them)
"$dir/attach_to_prerelease.sh" -r "$build" "$stable" natron_testing "${files[@]}" ${key[@]+"${key[@]}"}

# the page of a new natron-weekly (an existing one keeps its text, maintained by hand: change both)
# (read returns 1 at the end of the text)
IFS= read -r -d '' weekly_notes << 'EOF' || true
Weekly test builds of Natron RB-2.6 (the future 2.6). These are not releases.

## Latest builds

| System | Processor | Download |
|---|---|---|
| **Windows** 10 or later | x86-64 | [Installer](https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Windows-x86_64-Setup.exe) or [portable zip](https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Windows-x86_64.zip) |
| **Windows** 11 | ARM64 | [Installer](https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Windows-arm64-Setup.exe) or [portable zip](https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Windows-arm64.zip) |
| **macOS** 14 or later | Apple Silicon (arm64) | [Disk image](https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-macOS-arm64.dmg) |
| **macOS** 14 or later | Intel (x86-64) | [Disk image](https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-macOS-x86_64.dmg) |
| **Linux** (glibc 2.34 or later) | x86-64 | [Portable archive](https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Linux-x86_64.tar.xz) |
| **Linux** (glibc 2.34 or later) | aarch64 | [Portable archive](https://github.com/NatronGitHub/Natron/releases/download/natron_testing/Natron-RB-2.6-Linux-aarch64.tar.xz) |

These links always give the latest build. On Linux, extract the archive and run `Natron` in the extracted folder; it does not need installing. The full requirements and the test results of these builds are on [natron_testing](https://github.com/NatronGitHub/Natron/releases/tag/natron_testing).

## Older builds

The assets below are the dated packages (`Natron-RB-2.6-<system>-<processor>-<date>-<commit>`) with their Natron-Tests results. They are kept 30 days, and the two newest of each system and processor are always kept. See "The natron-weekly pre-release" in Documentation/source/maintainers/github-builds.rst.

## Source code

`SOURCES.txt` in each package says where its source code is: the assets `Natron-<commit>-*` (the commit in its name) of the [natron-sources](https://github.com/NatronGitHub/Natron/releases/tag/natron-sources) release, with the upstream files on the `natron-sources-upstream-<N>` releases, uploaded with the packages; and the folder `Natron-<commit>` of https://sourceforge.net/projects/natron/files/Third_Party/Sources/.
EOF
"$dir/sdk_release.sh" upload -t "Natron weekly builds" -N "$weekly_notes" \
    -s -unit_tests_failures.zip=-tests-failures.zip -s -macos15-unit_tests_failures.zip=-macos15-tests-failures.zip \
    -b "$build" -a "$stable-$BUILD_DATE-${GITHUB_SHA:0:7}" natron-weekly \
    "${files[@]}" ${m15[@]+"${m15[@]}"} ${key[@]+"${key[@]}"}
# only the dated ids, <YYYYMMDD>-<sha>: the stable names never match
"$dir/sdk_release.sh" prune -u '[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]+' natron-weekly "$stable-"

# the update feed of the weekly builds of PLATFORM: as the pre-release fix, a failed upload fails the job (a weekly
# without its feed would not be offered to the snapshots of PLATFORM)
if [ "$(gh release view natron-weekly --json isPrerelease --jq .isPrerelease)" = false ]; then
    echo "natron-weekly is not a pre-release: marking it as one (releases/latest must be the latest stable release)"
    gh release edit natron-weekly --prerelease
fi
feed=$(mktemp -d "${TMPDIR:-/tmp}/publish_weekly.XXXXXX")
trap 'rm -rf "$feed"' EXIT
"$dir/version_feed.sh" "$dir/../.." Snapshot 0 "$BUILD_DATE" "$GITHUB_SHA" > "$feed/LATEST_WEEKLY-$platform.txt"
# (not --clobber: a failed upload would leave the snapshots without a feed until the next run)
"$dir/sdk_release.sh" replace natron-weekly "$feed/LATEST_WEEKLY-$platform.txt"

[ -n "$sources" ] || exit 0
# published D: the commits (or their 7-character prefixes) that have a package on GitHub, read
# into D; fails on any error (never prune with a short list)
# (called in a condition, where set -e doesn't apply: each command checks its status)
published() {
    local d=$1
    gh release view natron-weekly --json assets --jq '.assets[].name' > "$d/weekly" || return 1
    sed -E -n 's/.*-[0-9]{8}-([0-9a-f]{7})([.-].*)?$/\1/p' "$d/weekly" || return 1
    gh release download natron_testing -p '*-commit.txt' -D "$d/testing" || return 1
    awk 'FNR == 1 { print $NF }' "$d"/testing/* || return 1
}
mkdir "$feed/published"
# its own command, never a process substitution (whose status is lost): a list that can't be read,
# or is empty, fails the job, and nothing is pruned
if ! published "$feed/published" > "$feed/commits" || ! grep -q '[^[:space:]]' "$feed/commits"; then
    echo "::error::cannot list the published commits: natron-sources not pruned"
    exit 1
fi
echo "$GITHUB_SHA" >> "$feed/commits"
# a failed prune fails the job (set -e)
# shellcheck disable=SC2046 # one commit per word
"$sa" prune -G -d 30 $(sort -u "$feed/commits")
