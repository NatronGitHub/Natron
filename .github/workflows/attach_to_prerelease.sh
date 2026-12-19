#!/bin/bash
# Attach files to the GitHub pre-release of TAG, creating the pre-release if it doesn't exist yet
# (gh reads GH_TOKEN and GH_REPO from the environment). Used on pre-release tags by
# linux_packages.yml, macos_arm64.yml, macos_x86_64.yml and build_installer.yml, which run at the
# same time: if another workflow creates the release first, "gh release create" fails and the
# release is used. macos_arm64.yml also uses it for the test results of a DMG given to it.
#
#   attach_to_prerelease.sh TAG FILE...
#   attach_to_prerelease.sh -r BUILD_NAME NAME TAG FILE...
#
# -r: replace the assets of the rolling natron_testing pre-release under stable names (the same
# workflows, on RB-2.6, through publish_weekly.sh; see "The natron_testing pre-release" in
# Documentation/source/maintainers/github-builds.rst). Every FILE is BUILD_NAME<suffix>, where
# BUILD_NAME is the name of one package of this run (e.g.
# Natron-RB-2.6-202611290631-ca09a72-Windows-x86_64), and is uploaded as NAME<suffix> (e.g.
# Natron-RB-2.6-Windows-x86_64-Setup.exe); -unit_tests_failures.zip becomes -tests-failures.zip.
# Each file except the .txt ones also gets a NAME<suffix>.sha256 (sha256sum format). If a FILE is
# a package (not a .txt file or the failures zip), NAME-commit.txt is uploaded too: the Natron
# commit (GITHUB_SHA), BUILD_NAME and the URL of this run, one per line. If no FILE is the
# failures zip, the NAME-tests-failures.zip of an earlier run is deleted, so that all the NAME
# assets come from the same run. An asset is replaced only once its new file is up (sdk_release.sh
# replace, next to this script). A missing release is created, with its tag at the head of the
# default branch (as in sdk_release.sh upload: a tag at GITHUB_SHA can be refused); an existing
# one keeps its title and notes (maintained by hand). The notes of a new release say where the
# source code of its packages is (GPL-3.0 section 6(d): "clear directions next to the object
# code"): the SourceForge folder of the tag's commit (tools/license/source-archive.sh), which gh
# api gives (GITHUB_SHA if it can't: a dispatched run, such as macos_arm64.yml's release tests,
# runs on a branch, whose head GITHUB_SHA is).
set -euo pipefail

usage() { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
SOURCES_URL=https://sourceforge.net/projects/natron/files/Third_Party/Sources
build_name=
if [ "${1:-}" = -r ]; then
    [ $# -ge 5 ] || usage
    build_name=$2
    name=$3
    shift 3
fi
[ $# -ge 2 ] || usage
tag=$1
shift

if [ -z "$build_name" ]; then
    if ! gh release view "$tag" > /dev/null 2>&1; then
        commit=$(gh api "repos/{owner}/{repo}/commits/$tag" --jq .sha 2> /dev/null || true)
        case $commit in
        *[!0-9a-f]*|"")
            commit=${GITHUB_SHA:?}
            echo "::warning::cannot resolve the commit of $tag: the release notes point to the source folder of GITHUB_SHA ($commit)" ;;
        esac
        gh release create "$tag" --verify-tag --prerelease --title "$tag" \
            --notes "Natron $tag (pre-release). Source code: SOURCES.txt in each package, and $SOURCES_URL/Natron-$commit/" ||
            gh release view "$tag" > /dev/null
    fi
    gh release upload "$tag" --clobber "$@"
    exit 0
fi

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
files=()
failures=false
package=false
for f in "$@"; do
    base=$(basename "$f")
    case $base in
    "$build_name"?*) ;;
    *) echo "Error: $f is not named $build_name<suffix>"; exit 1 ;;
    esac
    suffix=${base#"$build_name"}
    if [ "$suffix" = -unit_tests_failures.zip ]; then
        suffix=-tests-failures.zip
        failures=true
    fi
    cp "$f" "$out/$name$suffix"
    files+=("$out/$name$suffix")
    case $suffix in
    *.txt) ;;
    *)
        (cd "$out" && sha256sum "$name$suffix" > "$name$suffix.sha256")
        files+=("$out/$name$suffix.sha256")
        [ "$suffix" = -tests-failures.zip ] || package=true ;;
    esac
done
if [ "$package" = true ]; then
    printf '%s\n' "$GITHUB_SHA" "$build_name" "$GITHUB_SERVER_URL/$GITHUB_REPOSITORY/actions/runs/$GITHUB_RUN_ID" > "$out/$name-commit.txt"
    files+=("$out/$name-commit.txt")
fi
ls -l "${files[@]}"
# (without --target: see sdk_release.sh upload, #2370)
title="Natron $GITHUB_REF_NAME builds for testing"
notes="Rolling builds of Natron $GITHUB_REF_NAME and their Natron-Tests results, not releases, replaced by the weekly and on-demand package runs. See \"The natron_testing pre-release\" in Documentation/source/maintainers/github-builds.rst. Source code: SOURCES.txt in each package, and the folder Natron-<commit> (the commit of its -commit.txt) of $SOURCES_URL/, uploaded on the day of each weekly or on-demand run."
repo=${GH_REPO:-${GITHUB_REPOSITORY:-OWNER/REPO}}
if ! gh release view "$tag" > /dev/null 2>&1 &&
    ! gh release create "$tag" --prerelease --title "$title" --notes "$notes" &&
    ! gh release view "$tag" > /dev/null 2>&1; then # (unless another job created it meanwhile)
    echo "Error: cannot create the release $tag of $repo: create it by hand, then run this again:" >&2
    printf '  gh release create %q --prerelease --title %q --notes %q -R %q\n' "$tag" "$title" "$notes" "$repo" >&2
    exit 1
fi
# (not --clobber: a failed upload would leave the stable name missing until the next run)
"$(dirname "$0")/sdk_release.sh" replace "$tag" "${files[@]}"
if [ "$failures" = false ]; then
    assets=$(gh release view "$tag" --json assets --jq '.assets[].name')
    for asset in "$name-tests-failures.zip" "$name-tests-failures.zip.sha256"; do
        if grep -q -x -F -- "$asset" <<< "$assets"; then
            echo "No failures zip in this run: deleting $asset of an earlier run"
            gh release delete-asset "$tag" "$asset" -y
        fi
    done
fi
